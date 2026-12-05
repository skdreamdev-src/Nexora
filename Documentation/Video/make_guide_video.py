"""Builds the guide video (Documentation/Video/Nexora_Guide.mp4) from guide_script.json.

    MotionTracking\\.venv\\Scripts\\python Documentation\\Video\\make_guide_video.py [--preview N]

Needs: ffmpeg on PATH; the narration (render_narration.py); the footage (capture_footage.ps1); the
camera recordings (capture_moves.ps1 and prepare_moves.py); the release page pictures (Work/stills);
the packaged game's smoke-test screenshots (Scripts/package_game.ps1) and the voice smoke
screenshot (Scripts/run_voice_smoke_test.ps1); the built game audio (AudioAssets/build_audio.py).

Layout: the picture (game footage, screenshots or drawn slides) fills a 1120 x 630 area; the
narration's captions sit in a band below it, so they never hide the game's own HUD.
Sound: the narration; under footage, the game's sounds rebuilt from its cue log (every sound the
game started, with its frame number) at the game's default mix; under slides, the menu music.
--preview N writes one PNG per segment at line N (layout check) instead of the video.
"""
from __future__ import annotations

import argparse
import json
import math
import re
import subprocess
import sys
import wave
from functools import lru_cache
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
WORK = HERE / "Work"
OUT = HERE / "Nexora_Guide.mp4"
W, H, FPS, AR = 1280, 720, 30, 48000
CX, CY, CW, CH = 80, 6, 1120, 630          # picture area
SCALE = CW / 1280.0                        # game frames are 1280 x 720
BAND_Y = CY + CH                           # caption band
BG = (11, 14, 20)
ACCENT = (0, 216, 255)
WARM = (255, 200, 60)
TEXT = (235, 240, 245)
DIM = (150, 160, 175)
FONTS = Path("C:/Program Files/Epic Games/UE_5.8/Engine/Content/Slate/Fonts")
EMOJI = Path("C:/Windows/Fonts/seguiemj.ttf")
ICONS = {"pc": "\U0001F4BB", "webcam": "\U0001F4F7", "mic": "\U0001F3A4", "keyboard": "\u2328", "speech": "\U0001F4AC",
         "mood": "\U0001F620", "sound": "\U0001F50A", "book": "\U0001F4D6", "person": "\U0001F9CD",
         "gamepad": "\U0001F3AE", "light": "\U0001F4A1", "swap": "\U0001F504", "disk": "\U0001F4BE", "step": "\U0001F463",
         "hands": "\U0001F64C", "lock": "\U0001F512", "switch": "\U0001F39B"}
# The game's default mix (UNexoraUserSettings defaults, master 0.9).
MIX = {"music": 0.9 * 0.6, "ambience": 0.9 * 0.8, "voice": 0.9 * 1.0, "effects": 0.9 * 0.9, "ui": 0.9 * 0.7}


# ----------------------------------------------------------------------------- helpers

@lru_cache(None)
def font(weight: str, size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONTS / f"Roboto-{weight}.ttf"), size)


@lru_cache(None)
def emoji_font(size: int) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(EMOJI), size)


def ease(x: float) -> float:
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


def wrap(text: str, f: ImageFont.FreeTypeFont, width: int) -> list[str]:
    lines, cur = [], ""
    for word in text.split():
        trial = f"{cur} {word}".strip()
        if f.getlength(trial) <= width or not cur:
            cur = trial
        else:
            lines.append(cur)
            cur = word
    if cur:
        lines.append(cur)
    return lines


def source_path(ref: str) -> Path:
    kind, name = ref.split(":", 1)
    base = {"smoke": ROOT / "Packaged/Windows/Nexora/Saved/Smoke", "smoke-editor": ROOT / "UnrealProject/Saved/Smoke",
            "media": ROOT / "Documentation/Media", "work": WORK / "stills"}[kind]
    return base / name


def decode_audio(path: Path) -> np.ndarray:
    """Any audio file -> float32 stereo at 48 kHz, through ffmpeg."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "f32le", "-ac", "2", "-ar", str(AR), "-"],
                         check=True, capture_output=True).stdout
    return np.frombuffer(raw, "<f4").reshape(-1, 2).copy()


@lru_cache(None)
def game_sound(name: str) -> np.ndarray:
    hits = list((ROOT / "AudioAssets/Build").rglob(f"{name}.wav"))
    if not hits:
        raise FileNotFoundError(f"built game sound {name}.wav (run AudioAssets/build_audio.py)")
    return decode_audio(hits[0])


def add(dst: np.ndarray, src: np.ndarray, at: int, gain=1.0) -> None:
    if at >= len(dst) or at + len(src) <= 0:
        return
    s0 = max(0, -at)
    a = max(0, at)
    n = min(len(src) - s0, len(dst) - a)
    dst[a:a + n] += src[s0:s0 + n] * gain


def looped(src: np.ndarray, n: int, start: int = 0) -> np.ndarray:
    idx = (np.arange(n) + start) % len(src)
    return src[idx]


# ----------------------------------------------------------------------------- footage clips

class Clip:
    """Frames captured by capture_footage.ps1 plus the game's cue log."""

    def __init__(self, name: str):
        self.name = name
        d = WORK / name
        # MovieFrame00000.png ... in order; the engine names one frame without a number
        # (MovieFrame.png): place it by its write time (in practice it is the last frame).
        files = list((d / "frames").glob("*.png"))
        numbered = sorted((f for f in files if re.search(r"\d+\.png$", f.name)), key=lambda f: int(re.search(r"(\d+)\.png$", f.name).group(1)))
        self.frames = numbered
        for f in (f for f in files if f not in numbered):
            if numbered and f.stat().st_mtime_ns >= numbered[-1].stat().st_mtime_ns:
                self.frames = self.frames + [f]
            else:
                self.frames = [f] + self.frames
        if not self.frames:
            raise FileNotFoundError(f"no frames for clip {name}: run Documentation/Video/capture_footage.ps1")
        log = (d / "game.log").read_text(encoding="utf-8", errors="replace").splitlines()
        self.cues = []  # (frame, kind, name, pitch, db)
        self.music = []  # (frame, calm, fight, duck)
        # Every log line's full frame number: the prefix holds it modulo 1000; cue lines hold it
        # in full and re-anchor the count.
        full, entries = None, []
        for line in log:
            m = re.match(r"\[[^\]]+\]\[\s*(\d+)\]", line)
            c = re.search(r"NEXORA_CUE frame=(\d+)", line)
            if c:
                full = int(c.group(1))
            elif m and full is not None:
                full += (int(m.group(1)) - full % 1000) % 1000
            if full is not None:
                entries.append((full, line))
        for fr, line in entries:
            m = re.search(r"NEXORA_CUE frame=(\d+) (.*)", line)
            if not m:
                continue
            rest = m.group(2)
            if rest.startswith("sound="):
                p = dict(kv.split("=") for kv in rest.split())
                self.cues.append((fr, "sound", p["sound"], float(p["pitch"]), float(p["db"])))
            elif rest.startswith("voice="):
                p = dict(kv.split("=") for kv in rest.split())
                self.cues.append((fr, "voice", p["voice"], 1.0, 0.0))
            elif rest.startswith("music"):
                p = dict(kv.split("=") for kv in rest.split()[1:])
                self.music.append((fr, float(p["calm"]), float(p["fight"]), int(p["duck"])))
        # Frame number -> dump index. Every drawn frame is dumped, except frames that saved a
        # named test screenshot instead. The run ends at its result line.
        self.named = [fr for fr, line in entries if "screenshot requested" in line or "captured opponent state" in line
                      or ("NEXORA_GAME_SMOKE" in line and " screenshot " in line)]
        last = [fr for fr, line in entries if "result=" in line]
        last_frame = last[-1] if last else entries[-1][0]
        self.first = last_frame - (len(self.frames) - 1) - len(self.named)
        sync = json.loads((HERE / "sync.json").read_text()) if (HERE / "sync.json").exists() else {}
        self.first += int(sync.get(name, 0))  # manual correction in frames, if a visual check needs one
        self.offset = self.first
        self.seconds = len(self.frames) / FPS
        print(f"clip {name}: {len(self.frames)} frames, {len(self.cues)} cues, frame offset {self.offset}")

    def index_of(self, frame: int) -> int:
        return frame - self.first - sum(1 for n in self.named if n < frame)

    def anchor(self, a: dict) -> float:
        cue = a["cue"]
        nth = int(a.get("nth", 1))
        if cue == "first":
            hits = self.cues
        elif cue == "voice":
            hits = [c for c in self.cues if c[1] == "voice"]
        else:
            hits = [c for c in self.cues if c[1] == "sound" and c[2].startswith(cue)]
        if len(hits) < nth:
            raise ValueError(f"clip {self.name}: cue {cue} #{nth} not found ({len(hits)} found)")
        return max(0.0, self.index_of(hits[nth - 1][0]) / FPS + float(a.get("offset", 0.0)))

    @lru_cache(maxsize=64)
    def frame(self, i: int) -> Image.Image:
        i = min(max(i, 0), len(self.frames) - 1)
        return Image.open(self.frames[i]).convert("RGB")

    def at(self, t: float) -> Image.Image:
        return self.frame(int(round(t * FPS)))

    def soundtrack(self) -> np.ndarray:
        n = int((self.seconds + 2) * AR)
        out = np.zeros((n, 2), np.float32)
        # Music layers and ducking, from the logged levels (linear between log points).
        if self.music:
            t = np.array([self.index_of(m[0]) / FPS for m in self.music])
            calm = np.array([m[1] for m in self.music])
            fight = np.array([m[2] for m in self.music])
            duck = np.array([0.5 if m[3] else 1.0 for m in self.music])
            ts = np.arange(n) / AR
            for name, levels in (("MUS_Training", calm), ("MUS_Fight", fight)):
                env = np.interp(ts, t, levels) * np.interp(ts, t, duck)
                out += looped(game_sound(name), n) * env[:, None] * MIX["music"]
        amb = game_sound("AMB_Gym")
        out += looped(amb, n) * 0.8 * MIX["ambience"]
        for fr, kind, name, pitch, dbv in self.cues:
            at = int(self.index_of(fr) / FPS * AR)
            if kind == "voice":
                path = ROOT / "AudioAssets/Voice/Opponent01" / f"{name}.wav"
                if path.exists():
                    add(out, decode_audio(path), at, MIX["voice"])
                continue
            snd = game_sound(name)
            if abs(pitch - 1.0) > 0.002:  # pitch = playback rate
                src = np.arange(0, len(snd) - 1, pitch)
                snd = np.stack([np.interp(src, np.arange(len(snd)), snd[:, c]) for c in range(2)], 1).astype(np.float32)
            gain = 10 ** (dbv / 20) * (MIX["ui"] if name.startswith("UI_") else MIX["effects"])
            add(out, snd, at, gain)
        return out


class Recording:
    """The camera picture and the game, recorded at the same moments (capture_moves.ps1).

    film.json (prepare_moves.py) holds for every recorded frame which moment of the test film the
    camera window showed, so that a segment can ask for a movement by its time in the film.
    """

    def __init__(self, name: str):
        d = WORK / name
        self.game = sorted((d / "game").glob("*.jpg"))
        self.cam = sorted((d / "cam").glob("*.jpg"))
        self.film = json.loads((d / "film.json").read_text())
        n = min(len(self.game), len(self.cam), len(self.film))
        if n == 0:
            raise FileNotFoundError(f"no recording {name}: run Documentation/Video/capture_moves.ps1")
        self.game, self.cam, self.film = self.game[:n], self.cam[:n], self.film[:n]
        print(f"recording {name}: {n} frames ({n / FPS:.1f} s)")

    def start(self, film_t: float) -> float:
        """Recording time at which the film reaches film_t (the first time it is played from there)."""
        for i in range(1, len(self.film)):
            if self.film[i - 1] < film_t <= self.film[i] and self.film[i] - self.film[i - 1] < 0.5:
                return i / FPS
        raise ValueError(f"film time {film_t} not in the recording")

    @lru_cache(maxsize=32)
    def pair(self, i: int):
        i = min(max(i, 0), len(self.game) - 1)
        return Image.open(self.cam[i]).convert("RGB"), Image.open(self.game[i]).convert("RGB")


# ----------------------------------------------------------------------------- drawing

def draw_box(ov: ImageDraw.ImageDraw, box, k: float, pulse: float, transform) -> None:
    x0, y0 = transform(box[0], box[1])
    x1, y1 = transform(box[0] + box[2], box[1] + box[3])
    a = int(255 * k)
    glow = int(90 * k * (0.6 + 0.4 * pulse))
    for g in (9, 6):
        ov.rounded_rectangle((x0 - g, y0 - g, x1 + g, y1 + g), radius=10 + g, outline=(*WARM, glow // (g // 3)), width=3)
    ov.rounded_rectangle((x0 - 3, y0 - 3, x1 + 3, y1 + 3), radius=10, outline=(*WARM, a), width=4)


def caption_image(text: str) -> Image.Image:
    f, lh = font("Medium", 29), 36
    lines = wrap(text, f, 1120)
    if len(lines) > 2:  # three lines need a smaller size to fit the band
        f, lh = font("Medium", 24), 27
        lines = wrap(text, f, 1150)[:3]
    im = Image.new("RGBA", (W, H - BAND_Y), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    y = (im.height - lh * len(lines)) // 2 - 2
    for ln in lines:
        d.text(((W - f.getlength(ln)) / 2, y), ln, font=f, fill=TEXT)
        y += lh
    return im


def background() -> Image.Image:
    im = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(im)
    d.rectangle((CX - 2, CY - 2, CX + CW + 1, CY + CH + 1), outline=(30, 38, 52), width=2)
    return im


def slide_canvas() -> Image.Image:
    g = np.linspace(0, 1, CH)[:, None]
    top, bot = np.array([16, 22, 32]), np.array([10, 12, 18])
    arr = (top * (1 - g) + bot * g)[:, None, :].repeat(CW, 1).astype(np.uint8)
    im = Image.fromarray(arr, "RGB")
    d = ImageDraw.Draw(im)
    for x in range(0, CW, 56):
        d.line((x, 0, x, CH), fill=(22, 29, 41))
    for y in range(0, CH, 56):
        d.line((0, y, CW, y), fill=(22, 29, 41))
    return im


def heading(d: ImageDraw.ImageDraw, text: str) -> None:
    d.text((60, 42), text.upper(), font=font("Bold", 46), fill=ACCENT)
    d.rectangle((60, 104, 160, 108), fill=WARM)


def emoji(im: Image.Image, key: str, x: int, y: int, size: int) -> None:
    d = ImageDraw.Draw(im)
    d.text((x, y), ICONS[key], font=emoji_font(size), embedded_color=True)


class Renderer:
    def __init__(self, script: dict, narration: dict):
        self.script = script
        self.narr = narration
        self.clips: dict[str, Clip] = {}
        self.recordings: dict[str, Recording] = {}
        self.bg = background()
        self.caps: dict[str, Image.Image] = {}

    def clip(self, name: str) -> Clip:
        if name not in self.clips:
            self.clips[name] = Clip(name)
        return self.clips[name]

    def recording(self, name: str) -> Recording:
        if name not in self.recordings:
            self.recordings[name] = Recording(name)
        return self.recordings[name]

    # --- picture sources -----------------------------------------------------------------
    def game_frame(self, img: Image.Image, zoom=1.0, center=(640, 360), crop=None):
        """Scales a 1280x720 game image into the picture area; returns (image, transform)."""
        if crop:
            x, y, w, h = crop
            img = img.crop((x, y, x + w, y + h)).resize((1280, 720), Image.LANCZOS)
            sx, sy = 1280 / w, 720 / h
            pre = lambda px, py: ((px - x) * sx, (py - y) * sy)  # noqa: E731
        else:
            pre = lambda px, py: (px, py)  # noqa: E731
        cx, cy = pre(*center) if not crop else (640, 360)
        vw, vh = 1280 / zoom, 720 / zoom
        x0 = min(max(cx - vw / 2, 0), 1280 - vw)
        y0 = min(max(cy - vh / 2, 0), 720 - vh)
        out = img.resize((CW, CH), Image.BILINEAR, box=(x0, y0, x0 + vw, y0 + vh))

        def transform(px, py):
            qx, qy = pre(px, py)
            return (qx - x0) * CW / vw, (qy - y0) * CH / vh

        return out, transform

    # --- visual types ----------------------------------------------------------------------
    def picture(self, seg: dict, st: dict, t: float, line_i: int, line_t: float) -> tuple[Image.Image, object]:
        v = seg["visual"]
        kind = v["type"]
        if kind == "footage":
            c = self.clip(v["clip"])
            ft = st["clip_time"](t)
            return self.game_frame(c.at(ft))
        if kind == "still":
            if "img" not in st:
                st["img"] = Image.open(source_path(v["src"])).convert("RGB")
            z0, z1 = v.get("zoom", [1.0, 1.0])
            z = z0 + (z1 - z0) * ease(t / max(st["dur"], 0.01))
            return self.game_frame(st["img"], z, tuple(v.get("center", [640, 360])), v.get("crop"))
        if kind == "split":
            return self.split(seg, st, t, line_i, line_t), None
        if kind == "live":  # the game window of a recording, full size
            rec = self.recording(v["recording"])
            crop = st["lines"][line_i][3].get("crop", v.get("crop")) if line_i >= 0 else v.get("crop")
            return self.game_frame(rec.pair(int(round(st["rec_time"](t) * FPS)))[1], crop=crop)
        if kind == "title":
            return self.title(seg, st, t), None
        if kind == "credits":
            return self.credits(v, st), None
        builder = {"slide": self.slide, "space": self.space, "exe": self.exe, "place": self.place, "keys": self.keys}[kind]
        return builder(seg, st, t, line_i, line_t), None

    def title(self, seg, st, t):
        v = seg["visual"]
        if "base" not in st:
            b = v["bg"]
            if "clip" in b:
                c = self.clip(b["clip"])
                img = c.at(c.anchor(b["anchor"]))
            else:
                img = Image.open(source_path(b["still"])).convert("RGB")
            img = img.resize((CW, CH), Image.LANCZOS).filter(ImageFilter.GaussianBlur(7))
            st["base"] = Image.blend(img, Image.new("RGB", (CW, CH), (5, 7, 12)), 0.55)
        im = st["base"].copy()
        d = ImageDraw.Draw(im)
        k = ease(t / 0.8)
        ft = font("Bold", 120 if len(v["title"]) < 9 else 96)
        tw = ft.getlength(v["title"])
        col = tuple(int(c * k + 10 * (1 - k)) for c in ACCENT)
        d.text(((CW - tw) / 2, 200 - 12 * (1 - k)), v["title"], font=ft, fill=col)
        fs = font("Regular", 36)
        k2 = ease((t - 0.4) / 0.8)
        sw = fs.getlength(v["subtitle"])
        d.text(((CW - sw) / 2, 350), v["subtitle"], font=fs, fill=tuple(int(c * k2 + 10 * (1 - k2)) for c in TEXT))
        d.rectangle((CW / 2 - 60 * k2, 420, CW / 2 + 60 * k2, 424), fill=WARM)
        return im

    def credits(self, v, st):
        if "im" not in st:
            im = slide_canvas()
            d = ImageDraw.Draw(im)
            d.text((60, 200), "CREDITS", font=font("Bold", 40), fill=ACCENT)
            y = 270
            for ln in v["text"]:
                for part in wrap(ln, font("Regular", 26), CW - 120):
                    d.text((60, y), part, font=font("Regular", 26), fill=TEXT)
                    y += 36
                y += 14
            st["im"] = im
        return st["im"]

    def slide(self, seg, st, t, line_i, line_t):
        v = seg["visual"]
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        heading(d, v["heading"])
        items = v["items"]
        gap = 14
        ih = min(104, (CH - 150 - gap * len(items)) // len(items))
        for n, it in enumerate(items):
            start = st["line_starts"][it["line"]] if it["line"] < len(st["line_starts"]) else 0
            k = ease((t - start + 0.15) / 0.45)
            if k <= 0:
                continue
            y = 140 + n * (ih + gap) + int(24 * (1 - k))
            current = line_i == it["line"]
            fill = (24, 34, 50, int(235 * k)) if current else (20, 26, 38, int(215 * k))
            d.rounded_rectangle((60, y, CW - 60, y + ih), radius=14, fill=fill,
                                outline=(*ACCENT, int(255 * k)) if current else (40, 52, 70, int(255 * k)), width=3 if current else 2)
            es = int(ih * 0.56)
            emoji(im, it["icon"], 84, y + (ih - es) // 2 - 4, es)
            d = ImageDraw.Draw(im, "RGBA")
            tx = 84 + es + 30
            big = font("Bold", 34 if ih >= 90 else 26)
            small = font("Regular", 25 if ih >= 90 else 20)
            col = tuple(int(c * k) for c in TEXT)
            if it.get("note"):
                d.text((tx, y + ih * (0.16 if ih >= 90 else 0.11)), it["text"], font=big, fill=col)
                d.text((tx, y + ih * (0.56 if ih >= 90 else 0.53)), it["note"], font=small, fill=tuple(int(c * k) for c in DIM))
            else:
                d.text((tx, y + (ih - big.size) / 2 - 4), it["text"], font=big, fill=col)
        return im

    def space(self, seg, st, t, line_i, line_t):
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        heading(d, seg.get("chapter", "Make some space"))
        # Top-down view: 2 x 2 m dashed square, the player in the middle, arm's reach circle.
        cx, cy, s = 330, 380, 380
        x0, y0 = cx - s // 2, cy - s // 2
        for i in range(0, s, 22):
            for (a, b, c2, e) in ((x0 + i, y0, x0 + i + 12, y0), (x0 + i, y0 + s, x0 + i + 12, y0 + s),
                                  (x0, y0 + i, x0, y0 + i + 12), (x0 + s, y0 + i, x0 + s, y0 + i + 12)):
                d.line((a, b, c2, e), fill=WARM, width=4)
        d.text((cx - 22, y0 - 44), "2 m", font=font("Bold", 30), fill=WARM)
        d.text((x0 + s + 14, cy - 18), "2 m", font=font("Bold", 30), fill=WARM)
        k1 = ease((t - st["line_starts"][1] + 0.1) / 0.5) if len(st["line_starts"]) > 1 else 0
        r = 120
        d.ellipse((cx - r, cy - r, cx + r, cy + r), outline=(*ACCENT, int(200 * k1)), width=3, fill=(0, 216, 255, int(28 * k1)))
        emoji(im, "person", cx - 48, cy - 56, 96)
        d = ImageDraw.Draw(im, "RGBA")
        notes = [(0, "About 2 \u00d7 2 metres of free space"), (1, "Nothing within arm's reach: walls, furniture, screens, people, pets"),
                 (1, "You punch into the air; you never hit anything"), (2, "Warm up first, stop if anything hurts, take breaks")]
        y = 200
        for li, txt in notes:
            start = st["line_starts"][li] if li < len(st["line_starts"]) else 0
            k = ease((t - start + 0.1) / 0.45)
            if k <= 0:
                continue
            for part in wrap(txt, font("Medium", 28), 470):
                d.text((600, y), part, font=font("Medium", 28), fill=tuple(int(c * k) for c in TEXT))
                y += 38
            y += 26
        return im

    def split(self, seg, st, t, line_i, line_t):
        """Camera picture (left) and game (right) at the same moment."""
        v = seg["visual"]
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        i = int(round(st["rec_time"](t) * FPS))
        cam, game = self.recording(v["recording"]).pair(i)
        h, lw, rw, x0, gap = 398, 365, 707, 17, 14
        y0 = 118
        k = cam.width / 640.0
        ImageDraw.Draw(cam).rectangle((0, 0, int(170 * k), int(34 * k)), fill=cam.getpixel((int(200 * k), int(18 * k))))  # the window's status text
        cam = cam.crop((int(100 * k), 0, int(540 * k), cam.height)).resize((lw, h), Image.BILINEAR)
        game = game.resize((rw, h), Image.BILINEAR)
        im.paste(cam, (x0, y0))
        im.paste(game, (x0 + lw + gap, y0))
        d.rectangle((x0 - 1, y0 - 1, x0 + lw, y0 + h), outline=(*WARM, 255), width=2)
        d.rectangle((x0 + lw + gap - 1, y0 - 1, x0 + lw + gap + rw, y0 + h), outline=(*ACCENT, 255), width=2)
        label = v.get("label", "")
        lt = t
        if line_i >= 0 and st["lines"][line_i][3].get("label"):
            label, lt = st["lines"][line_i][3]["label"], line_t
        if label:
            a2 = ease(lt / 0.3)
            f = font("Bold", 46)
            d.text(((CW - f.getlength(label)) / 2, 30), label, font=f, fill=tuple(int(c * a2 + 16 * (1 - a2)) for c in WARM))
        f = font("Medium", 25)
        for text, x, w, col in (("What the camera sees", x0, lw, WARM), ("What you see in the game", x0 + lw + gap, rw, ACCENT)):
            d.text((x + (w - f.getlength(text)) / 2, y0 + h + 14), text, font=f, fill=col)
        f = font("Regular", 18)
        note = "Recorded live, both pictures at the same moment. The player on the left is computer-made."
        d.text(((CW - f.getlength(note)) / 2, CH - 46), note, font=f, fill=DIM)
        return im

    def pointer(self, d, mx, my, line_t):
        ph = (line_t % 1.6) / 1.6
        for rr in (ph * 26, ((ph + 0.5) % 1) * 26):
            d.ellipse((mx - rr, my - rr, mx + rr, my + rr), outline=(0, 120, 200, int(220 * (1 - rr / 26))), width=3)
        pts = [(mx, my), (mx, my + 26), (mx + 7, my + 20), (mx + 12, my + 31), (mx + 17, my + 29), (mx + 12, my + 18), (mx + 21, my + 18)]
        d.polygon(pts, fill=(255, 255, 255), outline=(0, 0, 0))

    def exe(self, seg, st, t, line_i, line_t):
        """Starting Nexora.exe: the downloads folder, the Windows warning (drawn), the unpacking window."""
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        heading(d, "Start the game")
        steps = seg["visual"]["steps"]  # line index -> what to show
        step = steps[max(0, min(line_i, len(steps) - 1))]
        if step in ("old", "file"):
            wx, wy, ww, wh = 150, 150, 820, 330
            d.rounded_rectangle((wx, wy, wx + ww, wy + wh), radius=10, fill=(236, 238, 242), outline=(90, 96, 110), width=2)
            d.rounded_rectangle((wx, wy, wx + ww, wy + 48), radius=10, fill=(214, 218, 226))
            d.rectangle((wx, wy + 34, wx + ww, wy + 48), fill=(214, 218, 226))
            d.text((wx + 18, wy + 10), "\U0001F4C1", font=emoji_font(24), embedded_color=True)
            d.text((wx + 56, wy + 11), "Downloads", font=font("Medium", 23), fill=(30, 34, 42))
            if "icon" not in st:
                st["icon"] = Image.open(ROOT / "Scripts/portable/Nexora.ico").convert("RGBA").resize((88, 88), Image.LANCZOS)
            rows = [("Nexora.exe", "the new version, about 1 GB", False)]
            if step == "old":
                rows.append(("Nexora.exe", "an older version: close it, then delete it", True))
            for n, (name, note, old) in enumerate(rows):
                k = ease(line_t / 0.4) if old else 1.0
                y = wy + 72 + n * 122
                if step == "file":
                    d.rectangle((wx + 10, y - 8, wx + ww - 10, y + 96), fill=(0, 150, 200, 80), outline=(0, 120, 180, 255))
                icon = st["icon"] if not old else Image.blend(st["icon"], Image.new("RGBA", st["icon"].size, (236, 238, 242, 0)), 0.45)
                im.paste(icon, (wx + 28, y), icon)
                d = ImageDraw.Draw(im, "RGBA")
                col = (25, 28, 36) if not old else (150, 60, 60)
                d.text((wx + 140, y + 12), name, font=font("Bold", 32), fill=(*col, int(255 * k)))
                d.text((wx + 140, y + 54), note, font=font("Regular", 23), fill=(*((90, 96, 110) if not old else (150, 60, 60)), int(255 * k)))
                if old:
                    d.line((wx + 138, y + 34, wx + 320, y + 34), fill=(190, 40, 40, int(255 * k)), width=4)
            if step == "file":
                self.pointer(d, wx + 250, wy + 150, line_t)
                f = font("Bold", 32)
                d.text(((CW - f.getlength("double-click")) / 2, wy + wh + 30), "double-click", font=f, fill=WARM)
            return im
        if step == "warning":
            # A drawing of the Windows dialog, in its two stages.
            wx, wy, ww, wh = 260, 130, 600, 420
            second = line_t > 2.6
            d.rectangle((wx, wy, wx + ww, wy + wh), fill=(0, 103, 184))
            d.text((wx + 40, wy + 40), "Windows protected your PC", font=font("Bold", 34), fill=(255, 255, 255))
            y = wy + 110
            for part in wrap("Microsoft Defender SmartScreen prevented an unrecognized app from starting.", font("Regular", 23), ww - 80):
                d.text((wx + 40, y), part, font=font("Regular", 23), fill=(255, 255, 255))
                y += 32
            if not second:
                f = font("Medium", 25)
                d.text((wx + 40, y + 8), "More info", font=f, fill=(255, 255, 255))
                d.line((wx + 40, y + 40, wx + 40 + f.getlength("More info"), y + 40), fill=(255, 255, 255), width=2)
                draw_box(d, (wx + 30, y, f.getlength("More info") + 20, 46), 1.0, 0.5 + 0.5 * math.sin(t * 5), lambda a, b: (a, b))
                self.pointer(d, wx + 110, y + 30, line_t)
            else:
                d.text((wx + 40, y + 8), "App:  Nexora.exe", font=font("Regular", 23), fill=(255, 255, 255))
                d.text((wx + 40, y + 42), "Publisher:  Unknown publisher", font=font("Regular", 23), fill=(255, 255, 255))
                f = font("Medium", 24)
                for label, bx in (("Run anyway", wx + ww - 400), ("Don't run", wx + ww - 205)):
                    d.rectangle((bx, wy + wh - 80, bx + 170, wy + wh - 28), fill=(0, 103, 184), outline=(255, 255, 255), width=2)
                    d.text((bx + (170 - f.getlength(label)) / 2, wy + wh - 70), label, font=f, fill=(255, 255, 255))
                draw_box(d, (wx + ww - 400, wy + wh - 80, 170, 52), 1.0, 0.5 + 0.5 * math.sin(t * 5), lambda a, b: (a, b))
                self.pointer(d, wx + ww - 330, wy + wh - 50, line_t)
            f = font("Regular", 18)
            d.text(((CW - f.getlength("A drawing: the real window may look a little different")) / 2, CH - 46),
                   "A drawing: the real window may look a little different", font=f, fill=DIM)
            return im
        # "unpack": the real first-start window; then the game comes up.
        if step == "unpack":
            if "unpack" not in st:
                w = Image.open(source_path("media:evidence/portable-first-start.png")).convert("RGB")
                st["unpack"] = w.resize((w.width * 8 // 5, w.height * 8 // 5), Image.LANCZOS)
            u = st["unpack"]
            ux, uy = (CW - u.width) // 2, 230
            k = ease(line_t / 0.4)
            im.paste(Image.blend(Image.new("RGB", u.size, (14, 18, 26)), u, k), (ux, uy))
            d.rectangle((ux - 2, uy - 2, ux + u.width + 1, uy + u.height + 1), outline=(*ACCENT, int(255 * k)), width=2)
        else:
            k = ease(line_t / 0.6)
            g = st.setdefault("hub", Image.open(source_path("smoke:NexoraUi_Hub.png")).convert("RGB").resize((800, 450), Image.LANCZOS))
            gx, gy = (CW - 800) // 2, int(135 + 30 * (1 - k))
            im.paste(g, (gx, gy), Image.new("L", g.size, int(255 * k)))
            d = ImageDraw.Draw(im, "RGBA")
            d.rectangle((gx - 2, gy - 2, gx + 801, gy + 451), outline=(*WARM, int(255 * k)), width=2)
        return im

    def place(self, seg, st, t, line_i, line_t):
        """Where to sit or stand: side view with the distance, and what must be in the picture."""
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        heading(d, "Your camera")

        def shown(line):
            return ease((t - st["line_starts"][line] + 0.1) / 0.45) if line < len(st["line_starts"]) else 0.0

        # Side view: a screen with a webcam, the player, the distance.
        fy = 520
        d.line((60, fy, 560, fy), fill=(70, 82, 100), width=3)
        d.rectangle((90, 400, 104, 486), fill=(60, 70, 88))
        d.rectangle((70, 486, 170, 494), fill=(60, 70, 88))
        for x in (78, 158):
            d.line((x, 494, x, fy), fill=(60, 70, 88), width=5)
        d.rectangle((96, 318, 108, 408), fill=(40, 46, 58), outline=(120, 130, 150), width=2)
        d.ellipse((92, 300, 112, 320), fill=(0, 170, 210), outline=(230, 240, 250), width=2)
        k = shown(1)
        if k > 0:
            px = 420
            col = (*TEXT, int(255 * k))
            d.ellipse((px - 22, 290, px + 22, 334), outline=col, width=5)
            d.line((px, 334, px, 430), fill=col, width=6)
            d.line((px, 430, px - 14, fy), fill=col, width=6)
            d.line((px, 430, px + 14, fy), fill=col, width=6)
            d.line((px, 356, px - 46, 392), fill=col, width=6)
            d.line((px - 46, 392, px - 78, 350), fill=col, width=6)
            d.polygon([(112, 310), (px + 10, 270), (px + 10, 470)], fill=(0, 216, 255, int(30 * k)))
            d.line((112, 556, px, 556), fill=(*WARM, int(255 * k)), width=3)
            for x, s2 in ((112, 1), (px, -1)):
                d.line((x, 556, x + 12 * s2, 549), fill=(*WARM, int(255 * k)), width=3)
                d.line((x, 556, x + 12 * s2, 563), fill=(*WARM, int(255 * k)), width=3)
            f = font("Bold", 26)
            d.text((112 + (px - 112 - f.getlength("0.7 - 2.5 m")) / 2, 566), "0.7 - 2.5 m", font=f, fill=(*WARM, int(255 * k)))
        k = shown(3)
        if k > 0:
            emoji(im, "light", 56, 196, 60)
            d = ImageDraw.Draw(im, "RGBA")
            for ang in range(-10, 60, 14):
                x, y = math.cos(math.radians(ang)), math.sin(math.radians(ang))
                d.line((126 + 10 * x, 232 + 10 * y, 126 + 80 * x, 232 + 80 * y), fill=(*WARM, int(170 * k)), width=3)
        # What the camera must see.
        k = shown(2)
        if k > 0:
            x0, y0, w, h = 640, 150, 400, 300
            d.rectangle((x0, y0, x0 + w, y0 + h), fill=(26, 34, 48, int(255 * k)), outline=(*ACCENT, int(255 * k)), width=3)
            cx = x0 + w // 2
            col = (*TEXT, int(255 * k))
            d.ellipse((cx - 30, y0 + 40, cx + 30, y0 + 106), outline=col, width=5)
            d.line((cx - 74, y0 + 140, cx + 74, y0 + 140), fill=col, width=6)
            d.line((cx - 74, y0 + 140, cx - 46, y0 + 298), fill=col, width=5)
            d.line((cx + 74, y0 + 140, cx + 46, y0 + 298), fill=col, width=5)
            for s2, c2 in ((-1, (90, 190, 255)), (1, (255, 160, 70))):
                d.line((cx + s2 * 74, y0 + 140, cx + s2 * 122, y0 + 232), fill=(*c2, int(255 * k)), width=8)
                d.line((cx + s2 * 122, y0 + 232, cx + s2 * 96, y0 + 150), fill=(*c2, int(255 * k)), width=8)
                d.ellipse((cx + s2 * 96 - 16, y0 + 122, cx + s2 * 96 + 16, y0 + 154), fill=(*c2, int(255 * k)))
            f = font("Medium", 25)
            txt = "Head, shoulders and hands in the picture"
            d.text((x0 + (w - f.getlength(txt)) / 2, y0 + h + 12), txt, font=f, fill=(*TEXT, int(255 * k)))
        k = shown(4)
        if k > 0:
            emoji(im, "lock", 640, 520, 40)
            d = ImageDraw.Draw(im, "RGBA")
            d.text((700, 526), "Pictures stay on your PC", font=font("Medium", 27), fill=(*TEXT, int(255 * k)))
        return im

    def keys(self, seg, st, t, line_i, line_t):
        v = seg["visual"]
        im = slide_canvas()
        d = ImageDraw.Draw(im, "RGBA")
        heading(d, "Controls")
        step = None
        for s in v["steps"]:
            if line_i >= s["line"]:
                step = s
        lit = set(step["keys"]) if step else set()
        rows = [("Esc", 0, 0)] + [(k, 1, i) for i, k in enumerate("QWERTYUIOP")] + [(k, 2, i) for i, k in enumerate("ASDFGHJKL")] + \
               [(k, 3, i) for i, k in enumerate("ZXCVBNM")]
        ks, gap = 70, 10
        x0, y0 = (CW - (10 * ks + 9 * gap)) // 2, 225
        offsets = {0: 0, 1: 0, 2: 22, 3: 52}
        fade = 0.35 if step and not step["keys"] else 1.0
        def key(label, x, y, w):
            on = label in lit
            k = ease(line_t / 0.3) if on else 0
            fill = tuple(int(a * (1 - k) + b * k) for a, b in zip((38, 44, 58), (0, 170, 210)))
            d.rounded_rectangle((x, y, x + w, y + ks), radius=10, fill=(*fill, int(255 * fade)),
                                outline=(*(WARM if on else (70, 80, 98)), int(255 * fade)), width=3 if on else 2)
            f = font("Bold", 30 if len(label) == 1 else 22)
            d.text((x + (w - f.getlength(label)) / 2, y + (ks - f.size) / 2 - 3), label, font=f,
                   fill=tuple(int(c * fade) for c in ((255, 255, 255) if on else (200, 208, 220))))
        if not (step and not step["keys"]):  # the webcam / gamepad steps show an icon instead
            for label, r, i in rows:
                if r == 0:
                    key(label, x0 - 6, y0 - ks - gap - 6, 84)
                    continue
                key(label, x0 + offsets[r] + i * (ks + gap), y0 + (r - 1) * (ks + gap), ks)
            key("Space", x0 + 150, y0 + 3 * (ks + gap), 420)
        if step:
            k = ease(line_t / 0.35)
            f = font("Bold", 34)
            lines = wrap(step["label"], f, CW - 160)
            y = 555 if step["keys"] else 330
            for ln in lines:
                d.text(((CW - f.getlength(ln)) / 2, y), ln, font=f, fill=tuple(int(c * k) for c in (WARM if step["keys"] else TEXT)))
                y += 46
            if not step["keys"]:
                emoji(im, "webcam" if "Webcam" in step["label"] else "gamepad", CW // 2 - 50, 170, 100)
        return im

    # --- timeline ------------------------------------------------------------------------------
    def plan(self) -> list[dict]:
        plan, t, chapter = [], 0.0, None
        for seg in self.script["segments"]:
            v = seg["visual"]
            new_chapter = seg.get("chapter") and seg.get("chapter") != chapter
            chapter = seg.get("chapter") or chapter
            lead = 1.6 if new_chapter else (0.9 if v["type"] == "title" else 0.5)
            st = {"seg": seg, "start": t, "lines": [], "line_starts": [], "banner": seg["chapter"] if new_chapter else None}
            lt = lead
            for n, line in enumerate(seg["lines"]):
                key = f"{seg['id']}_{n}"
                dur = self.narr[key]["seconds"]
                st["lines"].append((lt, lt + dur, key, line))
                st["line_starts"].append(lt)
                lt += dur + 0.55
            dur = (lt - 0.55 + (1.4 if v["type"] == "title" else 0.8)) if seg["lines"] else float(v.get("seconds", 4.0))
            st["dur"] = dur
            if v["type"] == "footage":
                c = self.clip(v["clip"])
                pieces = [(0.0, c.anchor(v["anchor"]))]
                for (ls, _, _, line) in st["lines"]:
                    if "anchor" in line:
                        pieces.append((ls - 0.15, c.anchor(line["anchor"])))
                st["pieces"] = pieces

                def clip_time(tt, pieces=pieces):
                    base = pieces[0]
                    for p in pieces:
                        if tt >= p[0]:
                            base = p
                    return base[1] + (tt - base[0])

                st["clip_time"] = clip_time
            if v["type"] in ("split", "live"):
                rec = self.recording(v["recording"])
                pieces = [(0.0, rec.start(v["film"]) if "film" in v else float(v.get("at", 0.0)))]
                for (ls, _, _, line) in st["lines"]:
                    if "film" in line:
                        pieces.append((ls - 0.15, rec.start(line["film"]), line.get("hold")))
                    elif "at" in line:
                        pieces.append((ls - 0.15, float(line["at"])))

                def rec_time(tt, pieces=pieces):
                    base = pieces[0]
                    for p in pieces:
                        if tt >= p[0]:
                            base = p
                    dt = tt - base[0]
                    if len(base) > 2 and base[2]:  # hold this position while it is explained
                        dt = min(dt, float(base[2]))
                    return base[1] + dt

                st["rec_time"] = rec_time
            plan.append(st)
            t += dur
        return plan

    def frame(self, st: dict, t: float, prev: Image.Image | None) -> Image.Image:
        seg = st["seg"]
        line_i, line_t = -1, 0.0
        for n, (ls, le, _, _) in enumerate(st["lines"]):
            if t >= ls - 0.05:
                line_i, line_t = n, t - ls
        pic, transform = self.picture(seg, st, t, line_i, line_t)
        if transform is not None and line_i >= 0:
            line = st["lines"][line_i][3]
            boxes = line.get("boxes") or ([line["box"]] if isinstance(line.get("box"), list) else [])
            if boxes:
                ov = Image.new("RGBA", pic.size, (0, 0, 0, 0))
                od = ImageDraw.Draw(ov)
                k = ease(line_t / 0.35)
                pulse = 0.5 + 0.5 * math.sin(t * 5)
                for b in boxes:
                    draw_box(od, b, k, pulse, transform)
                pic = Image.alpha_composite(pic.convert("RGBA"), ov).convert("RGB")
        if st["banner"] and t < 1.9:
            k = ease(t / 0.3) * (1 - ease((t - 1.45) / 0.4))
            ov = Image.new("RGBA", pic.size, (0, 0, 0, 0))
            od = ImageDraw.Draw(ov)
            f = font("Bold", 44)
            tw = f.getlength(st["banner"])
            od.rectangle((0, CH // 2 - 50, CW, CH // 2 + 50), fill=(8, 10, 16, int(215 * k)))
            od.rectangle((CW / 2 - tw / 2, CH // 2 + 34, CW / 2 + tw / 2, CH // 2 + 38), fill=(*WARM, int(255 * k)))
            od.text(((CW - tw) / 2, CH // 2 - 30), st["banner"], font=f, fill=(*ACCENT, int(255 * k)))
            pic = Image.alpha_composite(pic.convert("RGBA"), ov).convert("RGB")
        im = self.bg.copy()
        im.paste(pic, (CX, CY))
        if line_i >= 0:
            ls, le, key, line = st["lines"][line_i]
            if t <= le + 0.45:
                cap = self.caps.get(key) or self.caps.setdefault(key, caption_image(line["text"]))
                im.paste(cap, (0, BAND_Y), cap)
        if prev is not None and t < 0.35:
            im = Image.blend(prev, im, ease(t / 0.35))
        return im

    # --- sound ----------------------------------------------------------------------------------
    def sound(self, plan: list[dict], total: float) -> np.ndarray:
        n = int(total * AR) + AR
        speech = np.zeros((n, 2), np.float32)
        game = np.zeros((n, 2), np.float32)
        music_env = np.zeros(n, np.float32)
        speaking = np.zeros(n, np.float32)
        tracks = {}
        for st in plan:
            s0 = int(st["start"] * AR)
            s1 = int((st["start"] + st["dur"]) * AR)
            for ls, le, key, _ in st["lines"]:
                a = decode_audio(WORK / "narration" / f"{key}.wav")
                add(speech, a, s0 + int(ls * AR))
                speaking[s0 + int(ls * AR): s0 + int(le * AR)] = 1
            v = st["seg"]["visual"]
            if v["type"] == "footage":
                c = self.clip(v["clip"])
                if c.name not in tracks:
                    tracks[c.name] = c.soundtrack()
                src = tracks[c.name]
                pieces = st["pieces"] + [(st["dur"], None)]
                for (p0, ct), (p1, _) in zip(pieces[:-1], pieces[1:]):
                    a0, a1 = s0 + int(max(p0, 0) * AR), s0 + int(p1 * AR)
                    c0 = int((ct + max(0, -p0)) * AR)
                    piece = src[c0:c0 + (a1 - a0)].copy()
                    f = min(len(piece) // 2, int(0.03 * AR))
                    if f:
                        ramp = np.linspace(0, 1, f)[:, None]
                        piece[:f] *= ramp
                        piece[-f:] *= ramp[::-1]
                    add(game, piece, a0, float(v.get("game_audio", 1.0)))
            else:
                level = 0.30 if v["type"] in ("title", "credits") else 0.16
                music_env[s0:s1] = level
        # Smooth envelopes (no clicks): 0.4 s for the music bed, 0.15 s for ducking.
        def smooth(x, sec):
            k = int(sec * AR)
            ker = np.ones(k, np.float32) / k
            return np.convolve(x, ker, mode="same")
        music_env = smooth(music_env, 0.4)
        duck = 1.0 - 0.62 * np.clip(smooth(speaking, 0.15), 0, 1)
        bed = looped(game_sound("MUS_Training"), n) * music_env[:, None]
        mix = speech + (game * 0.55 + bed) * duck[:, None]
        peak = float(np.max(np.abs(mix))) or 1.0
        # Soft-limit to -1.5 dBFS: AAC encoding overshoots the sample peak by up to about 1 dB.
        mix = np.tanh(mix / max(peak, 1.0) * 1.1) / math.tanh(1.1) * 0.84
        return mix.astype(np.float32)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview", type=int, default=None, help="write one PNG per segment at this line index")
    ap.add_argument("--audio-only", action="store_true", help="rebuild only the sound and remux it with the existing picture")
    args = ap.parse_args()
    script = json.loads((HERE / "guide_script.json").read_text(encoding="utf-8"))
    narration = json.loads((WORK / "narration" / "index.json").read_text(encoding="utf-8"))
    r = Renderer(script, narration)
    plan = r.plan()
    total = sum(st["dur"] for st in plan)
    print(f"segments={len(plan)} duration={total:.1f} s")

    if args.preview is not None:
        out = WORK / "preview"
        out.mkdir(parents=True, exist_ok=True)
        for st in plan:
            li = min(args.preview, max(0, len(st["lines"]) - 1))
            t = st["lines"][li][0] + 1.2 if st["lines"] else 1.0
            r.frame(st, t, None).save(out / f"{st['seg']['id']}.png")
        print(f"previews in {out}")
        return 0

    audio = r.sound(plan, total)
    wav = WORK / "guide_audio.wav"
    with wave.open(str(wav), "wb") as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(AR)
        f.writeframes((np.clip(audio, -1, 1) * 32767).astype("<i2").tobytes())

    # Captions as a sidecar subtitle file too.
    def ts(x):
        h, m, s = int(x // 3600), int(x % 3600 // 60), x % 60
        return f"{h:02d}:{m:02d}:{s:06.3f}".replace(".", ",")
    srt, k = [], 1
    for st in plan:
        for ls, le, _, line in st["lines"]:
            srt.append(f"{k}\n{ts(st['start'] + ls)} --> {ts(st['start'] + le + 0.3)}\n{line['text']}\n")
            k += 1
    OUT.with_suffix(".srt").write_text("\n".join(srt), encoding="utf-8")

    if args.audio_only:
        tmp = OUT.with_name(OUT.stem + ".remux.mp4")
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", str(OUT), "-i", str(wav), "-map", "0:v", "-map", "1:a", "-c:v", "copy",
                        "-c:a", "aac", "-b:a", "160k", "-movflags", "+faststart", "-shortest", str(tmp)], check=True)
        tmp.replace(OUT)
        print(f"VIDEO {OUT} (sound rebuilt) size_mb={OUT.stat().st_size / 1e6:.1f}")
        return 0

    cmd = ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-",
           "-i", str(wav), "-c:v", "libx264", "-preset", "medium", "-crf", "21", "-pix_fmt", "yuv420p", "-tune", "animation",
           "-c:a", "aac", "-b:a", "160k", "-movflags", "+faststart", "-shortest", str(OUT)]
    enc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    prev_last = None
    frames = 0
    for st in plan:
        nf = int(round(st["dur"] * FPS))
        last = None
        for i in range(nf):
            im = r.frame(st, i / FPS, prev_last)
            enc.stdin.write(im.tobytes())
            last = im
            frames += 1
        prev_last = last
        print(f"  {st['seg']['id']}: {nf} frames ({st['dur']:.1f} s)", flush=True)
    enc.stdin.close()
    if enc.wait() != 0:
        print("ffmpeg failed")
        return 1
    print(f"VIDEO {OUT} frames={frames} seconds={frames / FPS:.1f} size_mb={OUT.stat().st_size / 1e6:.1f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
