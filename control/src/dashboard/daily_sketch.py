"""Daily sketch (#655 / HITL-DASH).

One timed prompt per day. Cross draws and saves his own PNG. The gallery
lists only drawings he saved. Agents may show the prompt and the timer.
They must not draw, autocomplete, or fill the gallery.

Store: ``$ROGUE_PLAY_DATA/dashboard/daily_sketch/``.
"""

from __future__ import annotations

import json
import re
import threading
from datetime import UTC, date as date_cls, datetime
from pathlib import Path

from src.shared.errors import JobError
from src.shared.paths import data_root
from src.shared.request import Request

_LOCK = threading.Lock()
_DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
_PNG = b"\x89PNG\r\n\x1a\n"
_SCHEMA = "rp-daily-sketch@1"
TIMER_SECONDS = 600
NOTICE = (
    "One timed prompt per day. Cross draws and saves his own sketch. "
    "Agents may show the prompt and the timer. They never draw, autocomplete, "
    "or fill the gallery. An empty day stays empty."
)
PROMPTS = (
    "a cup on a wooden table",
    "a hand holding a pencil",
    "a window with a plant on the sill",
    "a pair of boots by a door",
    "a bicycle leaning on a wall",
    "a bowl of fruit",
    "a cat sitting on a chair",
    "a street lamp at dusk",
    "a key and a lock",
    "a folded coat on a hook",
    "a teapot and two cups",
    "a bird on a fence post",
    "a stack of books",
    "a lantern on a step",
    "a hat on a peg",
    "a bridge over a stream",
)
_FORBIDDEN_KEYS = frozenset({
    "generate",
    "autocomplete",
    "autofill",
    "fill",
    "agent_png",
    "agent_draw",
    "suggested_png",
})
_FORBIDDEN_QUERY = frozenset({
    "generate",
    "autocomplete",
    "autofill",
    "fill",
    "agent_png",
    "agent_draw",
})


def _now() -> str:
    return datetime.now(UTC).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def _today() -> str:
    return datetime.now(UTC).date().isoformat()


def _folder() -> Path:
    return data_root() / "dashboard" / "daily_sketch"


def _index_path() -> Path:
    return _folder() / "index.json"


def _png_path(day: str) -> Path:
    return _folder() / f"{day}.png"


def _require_date(raw: object) -> str:
    if not isinstance(raw, str) or not _DATE.fullmatch(raw):
        raise JobError("date must be YYYY-MM-DD")
    try:
        date_cls.fromisoformat(raw)
    except ValueError as exc:
        raise JobError("date must be a real calendar day") from exc
    return raw


def prompt_for(day: str) -> str:
    """Deterministic prompt for a calendar day. Not a generated drawing."""
    chosen = _require_date(day)
    ordinal = date_cls.fromisoformat(chosen).toordinal()
    return PROMPTS[ordinal % len(PROMPTS)]


def _empty_index() -> dict:
    return {"schema": _SCHEMA, "days": {}}


def _load_index() -> dict:
    path = _index_path()
    if not path.is_file():
        return _empty_index()
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise JobError(f"daily sketch index is unreadable: {exc}", 500) from exc
    if not isinstance(value, dict):
        raise JobError("daily sketch index must be an object", 500)
    days = value.get("days") if isinstance(value.get("days"), dict) else {}
    cleaned: dict[str, dict] = {}
    for key, row in days.items():
        if not isinstance(key, str) or not _DATE.fullmatch(key) or not isinstance(row, dict):
            continue
        png = _png_path(key)
        if not png.is_file():
            continue
        cleaned[key] = {
            "date": key,
            "prompt": row.get("prompt") if isinstance(row.get("prompt"), str) else prompt_for(key),
            "saved_at": row.get("saved_at") if isinstance(row.get("saved_at"), str) else "",
            "drawn_by": "cross",
            "bytes": png.stat().st_size,
        }
    return {"schema": _SCHEMA, "days": cleaned}


def _save_index(store: dict) -> None:
    folder = _folder()
    folder.mkdir(parents=True, exist_ok=True)
    path = _index_path()
    temporary = path.with_suffix(".json.tmp")
    payload = {"schema": _SCHEMA, "days": store["days"]}
    temporary.write_text(json.dumps(payload, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    temporary.replace(path)


def _refuse_query(query: dict[str, list[str]] | None) -> None:
    query = query or {}
    hits = sorted(key for key in query if key in _FORBIDDEN_QUERY)
    if hits:
        raise JobError("agents never generate or fill a sketch; refused " + ", ".join(hits))


def _refuse_body(body: dict | None) -> None:
    body = body or {}
    hits = sorted(key for key in body if key in _FORBIDDEN_KEYS)
    if hits:
        raise JobError("agents never generate or fill a sketch; refused " + ", ".join(hits))


def _gallery(store: dict) -> list[dict]:
    rows = []
    for day in sorted(store["days"]):
        row = store["days"][day]
        rows.append({
            "date": day,
            "prompt": row["prompt"],
            "saved_at": row["saved_at"],
            "drawn_by": "cross",
            "bytes": row["bytes"],
        })
    return rows


def _day_payload(day: str, store: dict) -> dict:
    row = store["days"].get(day)
    payload = {
        "date": day,
        "prompt": prompt_for(day),
        "timer_seconds": TIMER_SECONDS,
        "saved": row is not None,
    }
    if row is None:
        return payload
    payload["saved_at"] = row["saved_at"]
    payload["drawn_by"] = "cross"
    payload["bytes"] = row["bytes"]
    return payload


def snapshot(query: dict | None = None) -> dict:
    query = query or {}
    _refuse_query(query)
    wanted = (query.get("date") or [_today()])[0]
    day = _require_date(wanted)
    with _LOCK:
        store = _load_index()
    return {
        "schema": _SCHEMA,
        "notice": NOTICE,
        "today": _today(),
        "timer_seconds": TIMER_SECONDS,
        "day": _day_payload(day, store),
        "gallery": _gallery(store),
        "generated": False,
        "filled_by_agent": False,
    }


def save_png(raw: bytes, query: dict | None = None) -> dict:
    query = query or {}
    _refuse_query(query)
    if not isinstance(raw, (bytes, bytearray)) or not raw.startswith(_PNG):
        raise JobError("save needs a PNG that Cross drew")
    if len(raw) < 16:
        raise JobError("save needs a PNG that Cross drew")
    wanted = (query.get("date") or [_today()])[0]
    day = _require_date(wanted)
    drawn_by = (query.get("drawn_by") or ["cross"])[0]
    if drawn_by != "cross":
        raise JobError("only Cross may save a daily sketch")
    folder = _folder()
    folder.mkdir(parents=True, exist_ok=True)
    png = _png_path(day)
    temporary = png.with_suffix(".png.tmp")
    temporary.write_bytes(bytes(raw))
    temporary.replace(png)
    with _LOCK:
        store = _load_index()
        store["days"][day] = {
            "date": day,
            "prompt": prompt_for(day),
            "saved_at": _now(),
            "drawn_by": "cross",
            "bytes": png.stat().st_size,
        }
        _save_index(store)
    return snapshot({"date": [day]})


def image_bytes(query: dict | None = None) -> tuple[bytes, str]:
    query = query or {}
    _refuse_query(query)
    wanted = (query.get("date") or [_today()])[0]
    day = _require_date(wanted)
    with _LOCK:
        store = _load_index()
        if day not in store["days"]:
            raise JobError("no drawing saved for that day", 404)
        path = _png_path(day)
        if not path.is_file():
            raise JobError("no drawing saved for that day", 404)
        data = path.read_bytes()
    if not data.startswith(_PNG):
        raise JobError("saved drawing is not a PNG", 500)
    return data, "image/png"


def refuse_generate(body: dict | None = None, query: dict | None = None) -> dict:
    _refuse_body(body)
    _refuse_query(query)
    raise JobError("agents never generate, autocomplete, or fill a daily sketch")


def get_today(request: Request) -> dict:
    return snapshot(request.query)


def get_image(request: Request) -> tuple[bytes, str]:
    return image_bytes(request.query)


def post_image(request: Request) -> dict:
    return save_png(request.raw, request.query)


def post_generate(request: Request) -> dict:
    return refuse_generate(request.body, request.query)
