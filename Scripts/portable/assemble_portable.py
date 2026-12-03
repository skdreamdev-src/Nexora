"""Assembles the portable Nexora.exe (run by Scripts/build_portable.ps1).

1. Stages everything the game needs into %TEMP%/NexoraPortableStage (a short path: inside this
   repository some files would pass Windows' 260-character path limit):
     Game/       the Shipping package (Packaged/Release/Windows)
     Python/     a Python 3.12 runtime (no tests, IDLE or Tk), isolated by python312._pth
     Voice/      the voice service: src/, its packages, config, persona files, Kokoro + Whisper models
     Tracking/   the webcam tracker: src/, its packages, config, pose model
     README.txt, THIRD_PARTY_NOTICES.txt
2. Checks every staged file for private strings (the gitignored .claude/redact.local.txt list and
   this PC's absolute folder paths) and fails on any. Only counts are printed.
3. Zips the stage and writes launcher + ZIP + footer to Packaged/Portable/Nexora.exe.
   Footer (64 bytes): b"NEXORA-PORTABLE1", int64 ZIP offset, int64 ZIP length, 32-byte version.
"""
from __future__ import annotations

import argparse
import email.parser
import hashlib
import os
import re
import shutil
import struct
import sys
import time
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
MAGIC = b"NEXORA-PORTABLE1"

# Already compressed: stored as they are (deflating them again only costs time).
STORED = {".pak", ".ucas", ".utoc", ".zip", ".png", ".jpg", ".jpeg", ".gz", ".bz2", ".xz", ".whl", ".mp4", ".task"}

# Development-only packages in the helpers' virtual environments (tests, pip) and the editable
# installs of the two Nexora packages (their .pth / dist-info hold this PC's absolute paths; the
# packages are staged from src/ instead).
SITE_SKIP = ["pip", "pip-*", "pytest", "pytest-*", "_pytest", "pluggy", "pluggy-*", "iniconfig", "iniconfig-*",
             "py.py", "__editable__*", "nexora_voice*", "nexora_tracking*", "__pycache__", "*.pyc"]
PY_LIB_SKIP = ["site-packages", "test", "idlelib", "tkinter", "turtledemo", "ensurepip", "lib2to3", "turtle.py",
               "__pycache__", "*.pyc"]
PY_DLL_SKIP = ["_tkinter.pyd", "tcl86t.dll", "tk86t.dll", "_test*.pyd", "_ctypes_test.pyd", "xxlimited*.pyd"]
MAX_REL_PATH = 170  # keeps %LOCALAPPDATA%\Nexora\App\<version>\<path> under Windows' 260-character limit


def log(msg: str) -> None:
    print(msg, flush=True)


def _skip(name: str, patterns: list[str]) -> bool:
    import fnmatch
    return any(fnmatch.fnmatch(name.lower(), p.lower()) for p in patterns)


def copy_tree(src: Path, dst: Path, skip: list[str] | None = None, top_only_skip: list[str] | None = None) -> None:
    """Copies src into dst. `skip` applies at every level, `top_only_skip` only to src's own entries."""
    skip = skip or []
    for root, dirs, files in os.walk(src):
        rel = Path(root).relative_to(src)
        top = rel == Path(".")
        dirs[:] = [d for d in dirs if not _skip(d, skip) and not (top and top_only_skip and _skip(d, top_only_skip))]
        for f in files:
            if _skip(f, skip) or (top and top_only_skip and _skip(f, top_only_skip)):
                continue
            out = dst / rel / f
            out.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(Path(root) / f, out)  # follows symlinks (the Hugging Face cache uses them)


def remove_tree(path: Path) -> None:
    """rmtree that waits out short locks (an antivirus scanning freshly copied DLLs)."""
    for attempt in range(30):
        try:
            shutil.rmtree(path)
            return
        except FileNotFoundError:
            return
        except PermissionError:
            if attempt == 29:
                raise
            time.sleep(2)


def base_python(venv: Path) -> Path:
    for line in (venv / "pyvenv.cfg").read_text(encoding="utf-8").splitlines():
        key, _, value = line.partition("=")
        if key.strip() == "home":
            return Path(value.strip())
    raise SystemExit(f"no 'home' in {venv / 'pyvenv.cfg'}")


def whisper_snapshot() -> Path:
    hub = Path(os.environ.get("HF_HOME", Path.home() / ".cache" / "huggingface")) / "hub"
    for snap in sorted((hub / "models--Systran--faster-whisper-base.en" / "snapshots").glob("*")):
        if (snap / "model.bin").exists():
            return snap
    raise SystemExit("Whisper base.en is not in the Hugging Face cache: run the voice service once (it downloads it)")


# ---------------------------------------------------------------------------- staging

def stage(out: Path, release: Path) -> None:
    if out.exists():
        remove_tree(out)
    out.mkdir(parents=True)

    log("Stage: game (Shipping)")
    copy_tree(release, out / "Game", top_only_skip=["Manifest_*.txt"])

    voice_venv = REPO / "VoiceService" / ".venv"
    track_venv = REPO / "MotionTracking" / ".venv"
    py = base_python(voice_venv)
    if base_python(track_venv) != py:
        raise SystemExit("the voice service and the tracker use different Python installations")
    version = next((l.split("=", 1)[1].strip() for l in (voice_venv / "pyvenv.cfg").read_text().splitlines()
                    if l.split("=", 1)[0].strip() in ("version", "version_info")), "?")
    log(f"Stage: Python {version}")
    pdst = out / "Python"
    pdst.mkdir()
    for f in ["python.exe", "pythonw.exe", "python3.dll", "python312.dll", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt"]:
        shutil.copy2(py / f, pdst / f)
    copy_tree(py / "DLLs", pdst / "DLLs", skip=PY_DLL_SKIP + ["__pycache__"])
    copy_tree(py / "Lib", pdst / "Lib", skip=["__pycache__", "*.pyc"], top_only_skip=PY_LIB_SKIP)
    # A ._pth file makes this runtime ignore the registry, PYTHONPATH/PYTHONHOME and any other
    # Python installed on the PC: the search path is exactly these folders.
    (pdst / "python312._pth").write_text("Lib\nDLLs\nimport site\n", encoding="ascii")

    log("Stage: voice service")
    v = out / "Voice"
    copy_tree(REPO / "VoiceService" / "src" / "nexora_voice", v / "src" / "nexora_voice", skip=["__pycache__", "*.pyc"])
    copy_tree(voice_venv / "Lib" / "site-packages", v / "site-packages", skip=["__pycache__", "*.pyc"], top_only_skip=SITE_SKIP)
    (v / "config").mkdir(parents=True)
    shutil.copy2(REPO / "VoiceService" / "config" / "default.toml", v / "config" / "default.toml")
    shutil.copy2(HERE / "portable_voice.toml", v / "config" / "portable.toml")
    (v / "data" / "Personas").mkdir(parents=True)
    for persona in (REPO / "UnrealProject" / "Data" / "Personas").glob("*.json"):
        shutil.copy2(persona, v / "data" / "Personas" / persona.name)
    kokoro = Path(os.path.expandvars("%LOCALAPPDATA%")) / "NexoraTools" / "voice" / "kokoro"
    (v / "models" / "kokoro").mkdir(parents=True)
    for f in ["kokoro-v1.0.onnx", "voices-v1.0.bin"]:
        if not (kokoro / f).exists():
            raise SystemExit(f"Kokoro file missing: {f} (VoiceService/README.md explains the download)")
        shutil.copy2(kokoro / f, v / "models" / "kokoro" / f)
    copy_tree(whisper_snapshot(), v / "models" / "whisper-base.en")
    shutil.copy2(HERE / "run_voice.py", v / "run_voice.py")

    log("Stage: webcam tracker")
    t = out / "Tracking"
    copy_tree(REPO / "MotionTracking" / "src" / "nexora_tracking", t / "src" / "nexora_tracking", skip=["__pycache__", "*.pyc"])
    copy_tree(track_venv / "Lib" / "site-packages", t / "site-packages", skip=["__pycache__", "*.pyc"], top_only_skip=SITE_SKIP)
    (t / "config").mkdir(parents=True)
    shutil.copy2(REPO / "MotionTracking" / "config" / "default.toml", t / "config" / "default.toml")
    copy_tree(REPO / "MotionTracking" / "models", t / "models", skip=["__pycache__"])
    shutil.copy2(HERE / "run_tracker.py", t / "run_tracker.py")

    shutil.copy2(HERE / "README.txt", out / "README.txt")
    (out / "THIRD_PARTY_NOTICES.txt").write_text(notices(out, version), encoding="utf-8")


# ---------------------------------------------------------------------------- notices

# Packages whose wheel carries no licence information.
KNOWN_LICENCES = {
    "espeakng_loader": "no licence file in the wheel; project: https://github.com/thewh1teagle/espeakng-loader;"
                       " the espeak-ng it bundles is GPL-3.0-or-later (see above)",
}


def _dist_licence(dist_info: Path) -> str:
    try:
        meta = email.parser.HeaderParser().parsestr((dist_info / "METADATA").read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return "see the package"
    expr = meta.get("License-Expression")
    if expr:
        return expr.strip()
    lic = (meta.get("License") or "").strip()
    if lic and "\n" not in lic and len(lic) <= 60:
        return lic
    classifiers = [c.split("::")[-1].strip() for c in meta.get_all("Classifier") or [] if c.startswith("License ::")]
    if classifiers:
        return ", ".join(classifiers)
    if lic:
        return lic.splitlines()[0].strip()[:60]
    for f in sorted(dist_info.rglob("*")):
        if f.is_file() and re.match(r"(?i)(licen[cs]e|copying)", f.name):
            first = f.read_text(encoding="utf-8", errors="replace").strip().splitlines()[:1]
            if first and re.search(r"(?i)\b(MIT|BSD|Apache|GPL|LGPL|ISC|MPL)\b", first[0]):
                return first[0].strip()[:60]
    return KNOWN_LICENCES.get(dist_info.name.split("-")[0].lower(), "see the licence files in the package")


def _packages(site: Path) -> list[tuple[str, str, str, str]]:
    rows = []
    for d in sorted(site.glob("*.dist-info")):
        name, _, ver = d.name[: -len(".dist-info")].partition("-")
        files = [p.relative_to(site.parent.parent).as_posix() for p in d.rglob("*")
                 if p.is_file() and re.match(r"(?i)(licen[cs]e|copying|notice|authors)", p.name)]
        rows.append((name, ver, _dist_licence(d), ", ".join(files) or f"{d.relative_to(site.parent.parent).as_posix()}/METADATA"))
    return rows


def notices(out: Path, py_version: str) -> str:
    lines = [
        "NEXORA - THIRD-PARTY SOFTWARE AND MODELS",
        "=" * 40,
        "",
        "This portable build of Nexora contains the components below. Each keeps its own licence;",
        "the full licence texts are in the files named in the right-hand column (paths are relative",
        "to the folder the game unpacks itself to: %LOCALAPPDATA%\\Nexora\\App\\<version>).",
        "",
        "Engine and runtime",
        "------------------",
        "Unreal Engine 5.8 (Epic Games)        Unreal Engine EULA          Game/NOTICES.txt, https://www.unrealengine.com/eula",
        "Microsoft Visual C++ runtime           redistributable (VC++ EULA) Game/Nexora/Binaries/Win64",
        f"Python {py_version} (PSF)               PSF License 2.0            Python/LICENSE.txt",
        "",
        "Models",
        "------",
        "Kokoro-82M v1.0 text-to-speech (hexgrad)      Apache-2.0  https://huggingface.co/hexgrad/Kokoro-82M",
        "  ONNX export and voices (kokoro-onnx)        MIT         https://github.com/thewh1teagle/kokoro-onnx",
        "Whisper base.en (OpenAI), CTranslate2 export  MIT         https://huggingface.co/Systran/faster-whisper-base.en",
        "MediaPipe Pose Landmarker (full, lite)        Apache-2.0  https://ai.google.dev/edge/mediapipe/solutions/vision/pose_landmarker",
        "",
        "GPL and LGPL components and their source code",
        "---------------------------------------------",
        "The voice service turns text into phonemes with espeak-ng and phonemizer, both licensed under",
        "the GNU General Public License version 3 (Voice/site-packages/phonemizer-3.6.0.dist-info/LICENSE).",
        "They run as part of the separate voice-service program (Voice/), not inside the game. Their",
        "complete corresponding source code is available here:",
        "  espeak-ng 1.52.0 (Voice/site-packages/espeakng_loader/espeak-ng.dll and espeak-ng-data):",
        "    https://github.com/espeak-ng/espeak-ng/releases/tag/1.52.0",
        "    built and packaged by espeakng-loader 0.2.4: https://github.com/thewh1teagle/espeakng-loader",
        "  phonemizer 3.6.0: https://github.com/bootphon/phonemizer/releases/tag/v3.6.0",
        "    (also https://pypi.org/project/phonemizer/3.6.0/#files)",
        "The speech recogniser's audio library PyAV 19.0.2 (BSD-3-Clause) bundles FFmpeg (it reports",
        "LGPL-3.0-or-later) with the x264 and x265 encoders (GPL-2.0-or-later) and other codec",
        "libraries, in Voice/site-packages/av.libs. Source code:",
        "    FFmpeg build used by PyAV: https://github.com/PyAV-Org/pyav-ffmpeg",
        "    FFmpeg: https://ffmpeg.org/download.html   x264: https://code.videolan.org/videolan/x264",
        "    x265: https://bitbucket.org/multicoreware/x265_git",
        "The webcam tracker's OpenCV (Apache-2.0) bundles FFmpeg (LGPL) as",
        "Tracking/site-packages/cv2/opencv_videoio_ffmpeg510_64.dll; licences in",
        "Tracking/site-packages/opencv_contrib_python-5.1.0.95.dist-info/LICENSE-3RD-PARTY.txt; source:",
        "    https://github.com/opencv/opencv_3rdparty/tree/ffmpeg/master and https://ffmpeg.org",
        "On request, the Nexora maintainers will also provide a copy of that source code.",
        "",
    ]
    for title, site in (("Voice service packages (Voice/site-packages)", out / "Voice" / "site-packages"),
                        ("Webcam tracker packages (Tracking/site-packages)", out / "Tracking" / "site-packages")):
        lines += [title, "-" * len(title)]
        for name, ver, lic, files in _packages(site):
            lines.append(f"{name} {ver}: {lic}")
            lines.append(f"    {files}")
        lines.append("")
    lines += ["Nexora's own sounds, voice lines and art are listed in the project's CREDITS.md and",
              "ASSET_MANIFEST.csv.", ""]
    return "\n".join(lines)


# ---------------------------------------------------------------------------- checks

def private_patterns() -> list[bytes]:
    """The private strings to look for, lower-cased, as UTF-8 and UTF-16LE bytes. Never printed."""
    words: list[str] = []
    redact = REPO / ".claude" / "redact.local.txt"
    if redact.exists():
        for line in redact.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if line and not line.startswith("#"):
                words.append(line)
    # This PC's folders: the repository and the user profile (absolute paths in binaries).
    for p in (str(REPO), str(Path.home())):
        words += [p, p.replace("\\", "/")]
    out: list[bytes] = []
    for w in words:
        w = w.lower()
        out += [w.encode("utf-8"), w.encode("utf-16-le")]
    return [p for p in dict.fromkeys(out) if len(p) >= 4]


def sanitize_build_paths(stage_dir: Path) -> None:
    """Blanks this PC's build folder in the game's binaries (source-file names compiled into the
    code, the debug-symbol path), in the staged copy only: same length, so nothing else moves."""
    root = str(REPO)
    total = 0
    for p in (stage_dir / "Game").rglob("*"):
        if p.suffix.lower() not in (".exe", ".dll"):
            continue
        data = bytearray(p.read_bytes())
        low = bytes(data).lower()
        n = 0
        for form in {root, root.replace("\\", "/")}:
            for enc in ("utf-8", "utf-16-le"):
                pat = form.lower().encode(enc)
                filler = ("N:" + "_" * (len(form) - 2)).encode(enc)
                if len(filler) != len(pat):
                    raise SystemExit("the repository path has non-ASCII characters: cannot blank it")
                i = low.find(pat)
                while i >= 0:
                    data[i:i + len(pat)] = filler
                    n += 1
                    i = low.find(pat, i + len(pat))
        if n:
            p.write_bytes(bytes(data))
            log(f"  build folder blanked in {p.relative_to(stage_dir).as_posix()}: {n}x")
            total += n
    log(f"Build paths blanked: {total}")


def published_files(stage_dir: Path) -> set[Path]:
    """Third-party files proven byte-identical to what their publisher distributes: package files
    whose SHA-256 matches their wheel's RECORD, and Whisper files whose git blob id matches the
    Hugging Face repository listing in the local cache. Nothing from this PC can be in them."""
    import base64
    verified: set[Path] = set()
    for site in (stage_dir / "Voice" / "site-packages", stage_dir / "Tracking" / "site-packages"):
        for record in site.glob("*.dist-info/RECORD"):
            for line in record.read_text(encoding="utf-8", errors="replace").splitlines():
                parts = line.rsplit(",", 2)
                if len(parts) != 3 or not parts[1].startswith("sha256="):
                    continue
                f = (site / parts[0]).resolve()
                if f.is_file():
                    digest = base64.urlsafe_b64encode(hashlib.sha256(f.read_bytes()).digest()).rstrip(b"=").decode()
                    if digest == parts[1][len("sha256="):]:
                        verified.add(f)
    snap = whisper_snapshot()
    tree = snap.parent.parent / "trees" / f"{snap.name}.json"
    if tree.exists():
        import json
        listing = json.loads(tree.read_text(encoding="utf-8")).get("files", {})
        for f in (stage_dir / "Voice" / "models" / "whisper-base.en").iterdir():
            b = f.read_bytes()
            if listing.get(f.name, {}).get("blob_id") == hashlib.sha1(b"blob %d\0" % len(b) + b).hexdigest():
                verified.add(f.resolve())
    return verified


def privacy_scan(stage_dir: Path) -> int:
    pats = private_patterns()
    published = published_files(stage_dir)
    hits = 0
    files = 0
    exempt = 0
    for p in stage_dir.rglob("*"):
        if not p.is_file():
            continue
        files += 1
        rel = p.relative_to(stage_dir).as_posix()
        name_low = rel.lower().encode("utf-8")
        data = p.read_bytes().lower()
        n = sum(data.count(pat) for pat in pats) + sum(name_low.count(pat) for pat in pats)
        if n and p.resolve() in published:
            exempt += 1  # a coincidence inside a published third-party file (e.g. a word in a vocabulary)
            continue
        if n:
            hits += n
            log(f"  private string found: {rel} ({n}x)")
    log(f"Privacy check: {files} files ({len(published)} verified as published third-party files), {hits} matches"
        f" ({exempt} published file(s) with a coincidental match not counted)")
    return hits


def path_lengths(stage_dir: Path) -> int:
    longest = max((len(p.relative_to(stage_dir).as_posix()) for p in stage_dir.rglob("*")), default=0)
    log(f"Longest path inside the bundle: {longest} characters (limit {MAX_REL_PATH})")
    return longest


# ---------------------------------------------------------------------------- packing

def pack(stage_dir: Path, launcher: Path, out_exe: Path) -> tuple[str, int]:
    out_exe.parent.mkdir(parents=True, exist_ok=True)
    tmp_zip = out_exe.with_suffix(".payload.zip")
    files = sorted(p for p in stage_dir.rglob("*") if p.is_file())
    t0 = time.time()
    with zipfile.ZipFile(tmp_zip, "w", allowZip64=True, strict_timestamps=False) as z:
        for i, p in enumerate(files):
            arc = p.relative_to(stage_dir).as_posix()
            if p.suffix.lower() in STORED:
                z.write(p, arc, compress_type=zipfile.ZIP_STORED)
            else:
                z.write(p, arc, compress_type=zipfile.ZIP_DEFLATED, compresslevel=6)
            if i % 5000 == 0:
                log(f"  zip: {i}/{len(files)} files")
    log(f"Zipped {len(files)} files in {time.time() - t0:.0f} s")

    sha = hashlib.sha256()
    with open(tmp_zip, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 22), b""):
            sha.update(chunk)
    version = time.strftime("%Y%m%d-%H%M") + "-" + sha.hexdigest()[:8]

    launcher_bytes = launcher.read_bytes()
    zip_len = tmp_zip.stat().st_size
    with open(out_exe, "wb") as out, open(tmp_zip, "rb") as z:
        out.write(launcher_bytes)
        shutil.copyfileobj(z, out, 1 << 22)
        out.write(MAGIC + struct.pack("<qq", len(launcher_bytes), zip_len) + version.encode("ascii").ljust(32, b"\0"))
    tmp_zip.unlink()
    return version, len(files)


def relink(exe: Path, launcher: Path) -> str:
    """Replaces only the launcher of an existing portable exe (same payload, same version)."""
    with open(exe, "rb") as f:
        f.seek(-64, os.SEEK_END)
        foot = f.read(64)
        if foot[:16] != MAGIC:
            raise SystemExit(f"{exe} is not a portable Nexora build")
        offset, length = struct.unpack("<qq", foot[16:32])
        launcher_bytes = launcher.read_bytes()
        tmp = exe.with_suffix(".relink.tmp")
        with open(tmp, "wb") as out:
            out.write(launcher_bytes)
            f.seek(offset)
            left = length
            while left:
                chunk = f.read(min(1 << 22, left))
                out.write(chunk)
                left -= len(chunk)
            out.write(MAGIC + struct.pack("<qq", len(launcher_bytes), length) + foot[32:])
    os.replace(tmp, exe)
    return foot[32:].rstrip(b"\0").decode("ascii")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--launcher", type=Path, required=True)
    ap.add_argument("--release", type=Path, default=REPO / "Packaged" / "Release" / "Windows")
    ap.add_argument("--stage", type=Path, default=Path(os.environ.get("TEMP", REPO / "Packaged")) / "NexoraPortableStage")
    ap.add_argument("--out", type=Path, default=REPO / "Packaged" / "Portable" / "Nexora.exe")
    ap.add_argument("--skip-stage", action="store_true", help="re-pack an existing stage")
    ap.add_argument("--keep-stage", action="store_true", help="keep the staged files (about 2 GB) after packing")
    ap.add_argument("--relink", action="store_true", help="only replace the launcher in the existing --out exe")
    args = ap.parse_args()

    if args.relink:
        version = relink(args.out, args.launcher)
        log(f"PORTABLE_BUILD relinked version={version} exe_mb={args.out.stat().st_size / 1e6:.0f} path={args.out}")
        return 0
    if not (args.release / "Nexora.exe").exists():
        raise SystemExit(f"no Shipping package in {args.release}: run Scripts\\package_game.ps1 -Release")
    if not args.skip_stage:
        stage(args.stage, args.release)
    size = sum(p.stat().st_size for p in args.stage.rglob("*") if p.is_file())
    log(f"Stage: {size / 1e9:.2f} GB")
    if path_lengths(args.stage) > MAX_REL_PATH:
        log("FAIL: a path is too long for Windows")
        return 1
    sanitize_build_paths(args.stage)
    if privacy_scan(args.stage):
        log("FAIL: private strings in the bundle")
        return 1
    version, count = pack(args.stage, args.launcher, args.out)
    shutil.copy2(args.stage / "THIRD_PARTY_NOTICES.txt", args.out.parent / "THIRD_PARTY_NOTICES.txt")
    shutil.copy2(args.stage / "README.txt", args.out.parent / "README.txt")
    if not args.keep_stage:
        remove_tree(args.stage)
    log(f"PORTABLE_BUILD version={version} files={count} unpacked_gb={size / 1e9:.2f} "
        f"exe_mb={args.out.stat().st_size / 1e6:.0f} path={args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
