"""Persona files (``UnrealProject/Data/Personas/<id>.json``): who the opponent is, how he
talks, and his scripted line library. The game reads the same file, so the scripted lines,
the recorded voice and the model prompt all come from one source."""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

_ID = re.compile(r"^[A-Za-z0-9_]{1,64}$")


class PersonaError(ValueError):
    pass


@dataclass(frozen=True, slots=True)
class Line:
    id: str
    trigger: str
    text: str
    mood: tuple[str, ...] = ()
    when: str = ""


@dataclass(frozen=True, slots=True)
class Persona:
    id: str
    name: str
    nickname: str
    bio: str
    speech_style: str
    rules: tuple[str, ...]
    taboo: tuple[str, ...]
    voice: dict
    lines: tuple[Line, ...] = field(default_factory=tuple)

    @property
    def kokoro_voice(self) -> str:
        return str(self.voice.get("kokoro", ""))

    @property
    def gender(self) -> str:
        return str(self.voice.get("sapi_gender", "male"))


def load_persona(persona_dir: Path, persona_id: str) -> Persona:
    if not _ID.match(persona_id):
        raise PersonaError(f"invalid persona id {persona_id!r}")
    path = persona_dir / f"{persona_id}.json"
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except OSError as e:
        raise PersonaError(f"cannot read {path}: {e}") from e
    except json.JSONDecodeError as e:
        raise PersonaError(f"{path}: {e}") from e
    try:
        lines = []
        seen: set[str] = set()
        for raw in data.get("lines", []):
            line = Line(id=str(raw["id"]), trigger=str(raw["trigger"]), text=str(raw["text"]),
                        mood=tuple(raw.get("mood", ())), when=str(raw.get("when", "")))
            if not _ID.match(line.id) or line.id in seen:
                raise PersonaError(f"bad or duplicate line id {line.id!r}")
            if not 1 <= len(line.text) <= 200:
                raise PersonaError(f"line {line.id}: text length")
            seen.add(line.id)
            lines.append(line)
        return Persona(
            id=str(data["id"]), name=str(data["name"]), nickname=str(data.get("nickname", "")),
            bio=str(data["bio"]), speech_style=str(data["speech_style"]),
            rules=tuple(str(r) for r in data.get("rules", [])), taboo=tuple(str(t).lower() for t in data.get("taboo", [])),
            voice=dict(data.get("voice", {})), lines=tuple(lines),
        )
    except (KeyError, TypeError) as e:
        raise PersonaError(f"{path}: missing or malformed field: {e}") from e
