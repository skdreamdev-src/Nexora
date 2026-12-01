#!/usr/bin/env python3
"""Nexora auto-sync: export redacted Claude Code session transcripts, commit, push to GitHub.

Triggered by
  * a Claude Code ``Stop`` hook after every turn  (``--reason hook``)
  * a daily Windows scheduled task                 (``--reason daily``)
  * manually                                       (``--reason manual``, the default)

Safety properties
  * Pushes ONLY with the token of ``github_owner`` from Scripts/sync_config.json
    (``gh auth token --user <owner>``) and verifies the token's login first; never
    uses whichever gh account happens to be active.
  * The token is passed to git through an environment-backed credential helper; it
    never appears on a command line, in a file, or in logs.
  * Session transcripts are redacted before they enter the repo: e-mail addresses,
    common secret/token formats, literals listed in .claude/redact.local.txt
    (gitignored), embedded images/binary blobs and thinking signatures.
  * Before committing, all staged additions are scanned for secret patterns and
    redaction literals; on a hit nothing is committed or pushed.
  * Only one sync runs at a time (lock file); failures are logged to .sync/sync.log
    and never raise into Claude Code.

Standard library only. Run with:  python -I Scripts/nexora_sync.py [--reason R] [--no-push]
"""

from __future__ import annotations

import argparse
import datetime as _dt
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CONFIG_PATH = REPO_ROOT / "Scripts" / "sync_config.json"
REDACT_PATH = REPO_ROOT / ".claude" / "redact.local.txt"
STATE_DIR = REPO_ROOT / ".sync"
LOG_PATH = STATE_DIR / "sync.log"
LOCK_PATH = STATE_DIR / "sync.lock"
LOCK_STALE_SECONDS = 15 * 60
LOG_MAX_BYTES = 1_000_000

SECRET_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    ("github-token", re.compile(r"\bgh[pousr]_[A-Za-z0-9]{30,}\b")),
    ("github-pat", re.compile(r"\bgithub_pat_[A-Za-z0-9_]{40,}\b")),
    ("anthropic-key", re.compile(r"\bsk-ant-[A-Za-z0-9_\-]{20,}")),
    ("openai-key", re.compile(r"\bsk-(?:proj-|svcacct-)?[A-Za-z0-9_\-]{32,}")),
    ("aws-access-key", re.compile(r"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b")),
    ("google-api-key", re.compile(r"\bAIza[0-9A-Za-z_\-]{35}\b")),
    ("slack-token", re.compile(r"\bxox[abprs]-[A-Za-z0-9-]{10,}")),
    ("hf-token", re.compile(r"\bhf_[A-Za-z0-9]{30,}\b")),
    ("private-key", re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----[\s\S]*?-----END [A-Z ]*PRIVATE KEY-----")),
    ("bearer-token", re.compile(r"(?i)\bauthorization:\s*(?:bearer|token|basic)\s+[A-Za-z0-9._~+/=\-]{20,}")),
]
EMAIL_RE = re.compile(r"[A-Za-z0-9._%+\-]+@[A-Za-z0-9.\-]+\.[A-Za-z]{2,}")
EMAIL_ALLOW_SUFFIXES = ("@anthropic.com", "@users.noreply.github.com", "@example.com", "@example.org")
EMAIL_ALLOW_EXACT = {"git@github.com"}
BASE64ISH_RE = re.compile(r"[A-Za-z0-9+/=_\-]+")
SYSTEM_REMINDER_RE = re.compile(r"<system-reminder>[\s\S]*?</system-reminder>")


# --------------------------------------------------------------------------- utils

def now_iso() -> str:
    return _dt.datetime.now().astimezone().isoformat(timespec="seconds")


def log(msg: str) -> None:
    STATE_DIR.mkdir(exist_ok=True)
    try:
        if LOG_PATH.exists() and LOG_PATH.stat().st_size > LOG_MAX_BYTES:
            LOG_PATH.replace(LOG_PATH.with_suffix(".log.1"))
        with LOG_PATH.open("a", encoding="utf-8") as fh:
            fh.write(f"[{now_iso()}] {msg}\n")
    except OSError:
        pass


def load_config() -> dict:
    return json.loads(CONFIG_PATH.read_text(encoding="utf-8"))


def load_redaction_literals() -> list[str]:
    if not REDACT_PATH.exists():
        return []
    out = []
    for line in REDACT_PATH.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            out.append(line)
    # longest first so a longer literal is not partially pre-empted by a shorter one
    return sorted(set(out), key=len, reverse=True)


def which(name: str, fallbacks: list[str]) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    for fb in fallbacks:
        if Path(fb).exists():
            return fb
    return None


GIT = which("git", [r"C:\Program Files\Git\cmd\git.exe"]) or "git"
GH = which("gh", [r"C:\Program Files\GitHub CLI\gh.exe"])


def run(args: list[str], *, env: dict | None = None, input_text: str | None = None,
        check: bool = False, timeout: int = 600) -> subprocess.CompletedProcess:
    proc = subprocess.run(
        args, cwd=REPO_ROOT, env=env, input=input_text, capture_output=True,
        text=True, encoding="utf-8", errors="replace", timeout=timeout,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    if check and proc.returncode != 0:
        raise RuntimeError(f"{args[0]} {' '.join(args[1:3])} failed ({proc.returncode}): {proc.stderr.strip()[:500]}")
    return proc


def git(*args: str, env: dict | None = None, check: bool = True, input_text: str | None = None,
        timeout: int = 600) -> subprocess.CompletedProcess:
    return run([GIT, *args], env=env, check=check, input_text=input_text, timeout=timeout)


# ----------------------------------------------------------------------- redaction

class Redactor:
    def __init__(self, literals: list[str]):
        self.literal_res = [re.compile(re.escape(lit), re.IGNORECASE) for lit in literals]

    def text(self, s: str) -> str:
        for rx in self.literal_res:
            s = rx.sub("[redacted]", s)
        for _name, rx in SECRET_PATTERNS:
            s = rx.sub("[redacted-secret]", s)

        def _email(m: re.Match[str]) -> str:
            e = m.group(0)
            low = e.lower()
            if low in EMAIL_ALLOW_EXACT or low.endswith(EMAIL_ALLOW_SUFFIXES):
                return e
            return "[redacted-email]"

        return EMAIL_RE.sub(_email, s)

    def obj(self, o):
        if isinstance(o, dict):
            src = o.get("source")
            if isinstance(src, dict) and src.get("type") == "base64":
                kept = {k: v for k, v in o.items() if k != "source"}
                kept["source"] = {"type": "removed", "note": "binary data removed from public export"}
                return self.obj(kept)
            out = {}
            for k, v in o.items():
                if k == "signature" and isinstance(v, str):
                    out[k] = "[removed]"
                else:
                    out[k] = self.obj(v)
            return out
        if isinstance(o, list):
            return [self.obj(x) for x in o]
        if isinstance(o, str):
            if len(o) > 4000 and BASE64ISH_RE.fullmatch(o[:2000]):
                return f"[binary data removed: {len(o)} chars]"
            return self.text(o)
        return o


# ------------------------------------------------------------------ session export

def claude_project_dir() -> Path | None:
    projects = Path.home() / ".claude" / "projects"
    if not projects.is_dir():
        return None
    slug = re.sub(r"[^A-Za-z0-9]", "-", str(REPO_ROOT))
    for child in projects.iterdir():
        if child.is_dir() and child.name.lower() == slug.lower():
            return child
    return None


def _blocks(content) -> list[dict]:
    if isinstance(content, str):
        return [{"type": "text", "text": content}]
    if isinstance(content, list):
        return [b for b in content if isinstance(b, dict)]
    return []


def _result_text(block: dict) -> str:
    c = block.get("content")
    if isinstance(c, str):
        return c
    parts = []
    for b in _blocks(c):
        if b.get("type") == "text":
            parts.append(b.get("text", ""))
        elif b.get("type") == "image":
            parts.append("[image]")
    return "\n".join(parts)


def render_markdown(session_id: str, entries: list[dict]) -> str:
    out = [
        f"# Claude Code session `{session_id}`",
        "",
        "> Exported automatically by `Scripts/nexora_sync.py`. E-mail addresses, secrets and",
        "> listed private strings are redacted; images and binary data are removed.",
        "> The raw (redacted) transcript is in the `.jsonl` file next to this one.",
        "",
    ]
    for e in entries:
        etype = e.get("type")
        if etype not in ("user", "assistant") or e.get("isMeta"):
            continue
        ts = (e.get("timestamp") or "")[:19].replace("T", " ")
        for b in _blocks((e.get("message") or {}).get("content")):
            bt = b.get("type")
            if bt == "text":
                text = SYSTEM_REMINDER_RE.sub("", b.get("text", "")).strip()
                if not text:
                    continue
                who = "User" if etype == "user" else "Claude"
                out += [f"### {who}" + (f" — {ts}" if ts else ""), "", text, ""]
            elif bt == "tool_use":
                inp = b.get("input") or {}
                hint = ""
                for key in ("description", "file_path", "pattern", "skill", "prompt", "command"):
                    if isinstance(inp.get(key), str) and inp[key].strip():
                        hint = inp[key].strip().splitlines()[0][:160]
                        break
                out.append(f"- **{b.get('name', 'tool')}** — {hint}" if hint else f"- **{b.get('name', 'tool')}**")
            elif bt == "tool_result":
                text = _result_text(b).strip()
                if not text:
                    continue
                if len(text) > 1500:
                    text = text[:1500] + f"\n… ({len(text) - 1500} more chars)"
                out += ["", "<details><summary>tool result</summary>", "", "````", text, "````", "", "</details>", ""]
    return "\n".join(out).rstrip() + "\n"


def _write_if_changed(path: Path, data: str) -> bool:
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_text(encoding="utf-8", errors="replace") == data:
        return False
    path.write_text(data, encoding="utf-8", newline="\n")
    return True


def export_sessions(cfg: dict, redactor: Redactor) -> int:
    src_root = claude_project_dir()
    if src_root is None:
        log("session export: Claude project directory not found; skipped")
        return 0
    dest_root = REPO_ROOT / cfg.get("session_export_dir", "ClaudeSessions")
    changed = 0
    for src in sorted(src_root.rglob("*.jsonl")):
        rel = src.relative_to(src_root)
        if rel.parts and rel.parts[0] == "memory":
            continue
        entries, lines = [], []
        with src.open("r", encoding="utf-8", errors="replace") as fh:
            for raw in fh:
                raw = raw.strip()
                if not raw:
                    continue
                try:
                    obj = redactor.obj(json.loads(raw))
                except json.JSONDecodeError:
                    obj = {"type": "unparseable-line", "text": redactor.text(raw[:2000])}
                entries.append(obj)
                lines.append(json.dumps(obj, ensure_ascii=False, separators=(",", ":")))
        changed += _write_if_changed(dest_root / rel, "\n".join(lines) + "\n")
        if len(rel.parts) == 1:  # top-level session (not a subagent transcript)
            changed += _write_if_changed((dest_root / rel).with_suffix(".md"), render_markdown(src.stem, entries))
    log(f"session export: {changed} file(s) updated in {dest_root.name}/")
    return changed


# ------------------------------------------------------------------- secret scan

def scan_staged(redactor_literals: list[str]) -> list[str]:
    """Return 'file: pattern' findings in staged additions (never the secret itself)."""
    diff = git("diff", "--cached", "-U0", "--no-color", "--no-ext-diff", "--text", check=False).stdout
    literal_res = [(lit, re.compile(re.escape(lit), re.IGNORECASE)) for lit in redactor_literals]
    findings, current = [], "?"
    for line in diff.splitlines():
        if line.startswith("+++ "):
            current = line[6:] if line.startswith("+++ b/") else line[4:]
            continue
        if not line.startswith("+") or line.startswith("+++"):
            continue
        body = line[1:]
        # JSON lines (session exports) are scanned as decoded strings as well, like the
        # redactor sees them: in raw JSON a newline escape before a Python decorator
        # (backslash, "n", "@", "pytest" ...) looks like an address with local part "n",
        # and \uXXXX escapes could hide a real one.
        decoded = _decoded_json_text(body)
        texts = [body] if decoded is None else [body, decoded]
        for text in texts:
            for name, rx in SECRET_PATTERNS:
                if rx.search(text):
                    findings.append(f"{current}: {name}")
            for lit, rx in literal_res:
                if rx.search(text):
                    findings.append(f"{current}: redaction-list literal #{redactor_literals.index(lit) + 1}")
        for m in EMAIL_RE.finditer(body if decoded is None else decoded):
            e = m.group(0).lower()
            if not (e in EMAIL_ALLOW_EXACT or e.endswith(EMAIL_ALLOW_SUFFIXES)):
                findings.append(f"{current}: email address")
    return sorted(set(findings))


def _decoded_json_text(line: str) -> str | None:
    """All keys and string values of a JSON line, one per line; None if not JSON."""
    s = line.strip()
    if not (s.startswith("{") or s.startswith("[")):
        return None
    try:
        obj = json.loads(s)
    except ValueError:
        return None
    out: list[str] = []
    stack = [obj]
    while stack:
        o = stack.pop()
        if isinstance(o, str):
            out.append(o)
        elif isinstance(o, dict):
            out.extend(k for k in o if isinstance(k, str))
            stack.extend(o.values())
        elif isinstance(o, list):
            stack.extend(o)
    return "\n".join(out)


# ---------------------------------------------------------------------- git / gh

def ensure_repo(cfg: dict) -> None:
    if not (REPO_ROOT / ".git").exists():
        git("init", "-q")
    head = git("symbolic-ref", "-q", "HEAD", check=False).stdout.strip()
    has_commits = git("rev-parse", "-q", "--verify", "HEAD", check=False).returncode == 0
    if not has_commits and head != f"refs/heads/{cfg['branch']}":
        git("symbolic-ref", "HEAD", f"refs/heads/{cfg['branch']}")
    git("config", "user.name", cfg["author_name"])
    git("config", "user.email", cfg["author_email"])
    url = f"https://github.com/{cfg['github_owner']}/{cfg['repo_name']}.git"
    remotes = git("remote", check=False).stdout.split()
    if "origin" not in remotes:
        git("remote", "add", "origin", url)
    elif git("remote", "get-url", "origin").stdout.strip() != url:
        git("remote", "set-url", "origin", url)


def commit_if_needed(cfg: dict, reason: str, literals: list[str]) -> str:
    git("add", "-A")
    if git("diff", "--cached", "--quiet", check=False).returncode == 0:
        return "nothing-to-commit"
    findings = scan_staged(literals)
    if findings:
        git("reset", "-q")
        raise RuntimeError("secret scan blocked the commit: " + "; ".join(findings[:20]))
    files = git("diff", "--cached", "--name-only").stdout.split("\n")
    stamp = _dt.datetime.now().strftime("%Y-%m-%d %H:%M")
    msg = (f"Auto-sync ({reason}) {stamp}: {len([f for f in files if f])} file(s)\n\n"
           f"{cfg['co_author_trailer']}\n")
    git("commit", "-q", "-F", "-", input_text=msg)
    return "committed"


def owner_token(cfg: dict) -> str | None:
    if not GH:
        log("gh CLI not found; cannot push")
        return None
    owner = cfg["github_owner"]
    proc = run([GH, "auth", "token", "--hostname", "github.com", "--user", owner])
    tok = proc.stdout.strip()
    if proc.returncode == 0 and tok:
        return tok
    # gh labels each stored login with the username it had when it was stored, so a
    # renamed account is listed under its old name. Find the token whose *current*
    # GitHub login is the owner. Labels are never logged (they may be private).
    for label in _gh_account_labels():
        p = run([GH, "auth", "token", "--hostname", "github.com", "--user", label])
        candidate = p.stdout.strip()
        if p.returncode != 0 or not candidate:
            continue
        who = run([GH, "api", "user", "--jq", ".login"], env=gh_env(candidate), timeout=60)
        if who.returncode == 0 and who.stdout.strip().lower() == owner.lower():
            log(f"using the stored gh login whose token authenticates as '{owner}' (stored under another label)")
            return candidate
    log(f"gh has no login for '{owner}' - run: gh auth login --hostname github.com --web "
        f"(signed in to GitHub as {owner}); commits are kept locally until then")
    return None


def _gh_account_labels() -> list[str]:
    """Account labels stored for github.com in gh's hosts.yml (tokens stay in the keyring)."""
    if os.environ.get("GH_CONFIG_DIR"):
        base = Path(os.environ["GH_CONFIG_DIR"])
    elif os.name == "nt":
        base = Path(os.environ.get("APPDATA", "")) / "GitHub CLI"
    else:
        base = Path.home() / ".config" / "gh"
    try:
        lines = (base / "hosts.yml").read_text(encoding="utf-8").splitlines()
    except OSError:
        return []
    labels: list[str] = []
    in_host = in_users = False
    host_indent = user_indent = None
    for line in lines:
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        indent = len(line) - len(line.lstrip(" "))
        key = line.strip()
        if indent == 0:
            in_host, in_users = key.rstrip(":").strip() == "github.com", False
            host_indent = None
            continue
        if not in_host:
            continue
        if host_indent is None or indent <= host_indent:
            host_indent = indent
            in_users, user_indent = key == "users:", None
        elif in_users:
            if user_indent is None:
                user_indent = indent
            if indent == user_indent and key.endswith(":"):
                labels.append(key[:-1].strip())
    return labels


def gh_env(token: str) -> dict:
    env = dict(os.environ)
    env["GH_TOKEN"] = token
    env["GH_PROMPT_DISABLED"] = "1"
    env.pop("GITHUB_TOKEN", None)
    return env


def ensure_remote_repo(cfg: dict, token: str) -> None:
    env = gh_env(token)
    login = run([GH, "api", "user", "--jq", ".login"], env=env).stdout.strip()
    if login.lower() != cfg["github_owner"].lower():
        raise RuntimeError(f"token belongs to '{login}', expected '{cfg['github_owner']}' — refusing to push")
    full = f"{cfg['github_owner']}/{cfg['repo_name']}"
    if run([GH, "api", f"repos/{full}", "--jq", ".full_name"], env=env).returncode == 0:
        return
    vis = "--public" if cfg.get("visibility", "public") == "public" else "--private"
    run([GH, "repo", "create", full, vis, "--description", cfg.get("description", "")], env=env, check=True)
    log(f"created GitHub repository {full} ({cfg.get('visibility')})")


def push(cfg: dict, token: str) -> None:
    env = dict(os.environ)
    env.update({
        "NEXORA_GH_TOKEN": token,
        "GIT_TERMINAL_PROMPT": "0",
        "GCM_INTERACTIVE": "never",
        "GIT_CONFIG_COUNT": "2",
        "GIT_CONFIG_KEY_0": "credential.helper",
        "GIT_CONFIG_VALUE_0": "",
        "GIT_CONFIG_KEY_1": "credential.helper",
        "GIT_CONFIG_VALUE_1": ('!f() { test "$1" = get || exit 0; echo username=x-access-token; '
                               'echo "password=$NEXORA_GH_TOKEN"; }; f'),
    })
    proc = git("push", "-u", "origin", cfg["branch"], env=env, check=False, timeout=1800)
    if proc.returncode != 0:
        err = proc.stderr.replace(token, "[token]")
        raise RuntimeError(f"git push failed: {err.strip()[-800:]}")


# --------------------------------------------------------------------------- main

def acquire_lock() -> bool:
    STATE_DIR.mkdir(exist_ok=True)
    try:
        fd = os.open(LOCK_PATH, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        os.write(fd, str(os.getpid()).encode())
        os.close(fd)
        return True
    except FileExistsError:
        try:
            if time.time() - LOCK_PATH.stat().st_mtime > LOCK_STALE_SECONDS:
                LOCK_PATH.unlink(missing_ok=True)
                return acquire_lock()
        except OSError:
            pass
        return False


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--reason", default="manual", help="hook | daily | manual (used in commit message)")
    ap.add_argument("--no-push", action="store_true", help="export + commit only")
    ap.add_argument("--export-only", action="store_true", help="only refresh ClaudeSessions/")
    args = ap.parse_args()

    # pythonw (Task Scheduler) has no stdin/stderr: sys.stdin / sys.stderr are None there.
    if sys.stdin is not None and not sys.stdin.isatty():
        try:  # drain hook payload so Claude Code never blocks writing to us
            sys.stdin.read()
        except (OSError, ValueError):
            pass

    if not acquire_lock():
        log(f"[{args.reason}] another sync is running; skipped")
        return 0
    try:
        cfg = load_config()
        literals = load_redaction_literals()
        export_sessions(cfg, Redactor(literals))
        if args.export_only:
            return 0
        ensure_repo(cfg)
        state = commit_if_needed(cfg, args.reason, literals)
        log(f"[{args.reason}] {state}")
        if args.no_push:
            return 0
        token = owner_token(cfg)
        if not token:
            return 0
        ensure_remote_repo(cfg, token)
        ahead = git("rev-list", "--count", f"origin/{cfg['branch']}..HEAD", check=False)
        if ahead.returncode == 0 and ahead.stdout.strip() == "0":
            log(f"[{args.reason}] remote already up to date")
            return 0
        push(cfg, token)
        log(f"[{args.reason}] pushed to {cfg['github_owner']}/{cfg['repo_name']}")
        return 0
    except Exception as exc:  # never raise into Claude Code / Task Scheduler
        log(f"[{args.reason}] ERROR: {exc}")
        if sys.stderr is not None:
            print(f"nexora_sync: {exc}", file=sys.stderr)
        return 1
    finally:
        LOCK_PATH.unlink(missing_ok=True)


if __name__ == "__main__":
    sys.exit(main())
