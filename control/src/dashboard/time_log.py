"""Daily hands-on time log. Cross enters the minutes; nothing is inferred.

An unrecorded day stays empty. Agents do not invent or auto-fill this log.
"""

from __future__ import annotations

import json
import re
import threading
from datetime import date as date_cls
from pathlib import Path

from src.shared.errors import JobError
from src.shared.paths import data_root

_LOCK = threading.Lock()
_DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
_MAX_MINUTES = 24 * 60
_NOTE_MAX = 500
_SCHEMA = "rp-time-log@1"
_DISCLAIMER = (
    "Cross enters these minutes. Agents do not invent or auto-fill this log. "
    "An unrecorded day stays empty."
)


def _path() -> Path:
    return data_root() / "dashboard" / "time_log.json"


def _require_date(value: object) -> str:
    if not isinstance(value, str) or not _DATE.fullmatch(value):
        raise JobError("date must be YYYY-MM-DD")
    try:
        date_cls.fromisoformat(value)
    except ValueError as exc:
        raise JobError("date must be a real calendar day") from exc
    return value


def _require_minutes(value: object, field: str) -> int:
    if isinstance(value, bool) or not isinstance(value, int):
        raise JobError(f"{field} must be an integer")
    if value < 0 or value > _MAX_MINUTES:
        raise JobError(f"{field} must be between 0 and {_MAX_MINUTES}")
    return value


def _require_note(value: object) -> str:
    if value is None:
        return ""
    if not isinstance(value, str):
        raise JobError("note must be text")
    note = value.strip()
    if len(note) > _NOTE_MAX:
        raise JobError(f"note is too long (max {_NOTE_MAX})")
    return note


def _empty_store() -> dict:
    return {"schema": _SCHEMA, "days": {}}


def _load() -> dict:
    path = _path()
    if not path.is_file():
        return _empty_store()
    try:
        raw = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise JobError("time log could not be read") from exc
    if not isinstance(raw, dict):
        raise JobError("time log is not an object")
    days = raw.get("days")
    if days is None:
        days = {}
    if not isinstance(days, dict):
        raise JobError("time log days must be an object")
    cleaned: dict[str, dict] = {}
    for key, row in days.items():
        if not isinstance(key, str) or not isinstance(row, dict):
            continue
        if not _DATE.fullmatch(key):
            continue
        hand = row.get("hand_minutes")
        delegated = row.get("delegated_minutes")
        if isinstance(hand, bool) or not isinstance(hand, int):
            continue
        if isinstance(delegated, bool) or not isinstance(delegated, int):
            continue
        cleaned[key] = {
            "date": key,
            "hand_minutes": hand,
            "delegated_minutes": delegated,
            "note": row.get("note") if isinstance(row.get("note"), str) else "",
        }
    return {"schema": _SCHEMA, "days": cleaned}


def _save(store: dict) -> None:
    path = _path()
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".json.tmp")
    payload = {"schema": _SCHEMA, "days": store["days"]}
    temporary.write_text(json.dumps(payload, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    temporary.replace(path)


def _day_payload(day: str, row: dict | None) -> dict:
    if row is None:
        return {"date": day, "recorded": False}
    return {
        "date": day,
        "recorded": True,
        "hand_minutes": row["hand_minutes"],
        "delegated_minutes": row["delegated_minutes"],
        "note": row.get("note") or "",
    }


def _totals(days: dict[str, dict]) -> dict:
    hand = sum(row["hand_minutes"] for row in days.values())
    delegated = sum(row["delegated_minutes"] for row in days.values())
    return {
        "recorded_days": len(days),
        "hand_minutes": hand,
        "delegated_minutes": delegated,
    }


def list_week(now: float) -> dict:
    """Sunday-start habit week of recorded minutes. Empty days stay unrecorded."""
    from src.dashboard.today.day import habit_week_days

    week = habit_week_days(now)
    with _LOCK:
        store = _load()
    recorded: dict[str, dict] = {}
    days = []
    for day in week:
        iso = day.isoformat()
        row = store["days"].get(iso)
        days.append(_day_payload(iso, row))
        if row is not None:
            recorded[iso] = row
    return {
        "start": week[0].isoformat(),
        "end": week[-1].isoformat(),
        "days": days,
        "totals": _totals(recorded),
    }


def list_log(query: dict | None = None) -> dict:
    query = query or {}
    wanted = (query.get("date") or [None])[0]
    with _LOCK:
        store = _load()
    days = store["days"]
    if wanted:
        day = _require_date(wanted)
        return {
            "schema": _SCHEMA,
            "disclaimer": _DISCLAIMER,
            "day": _day_payload(day, days.get(day)),
            "days": [_day_payload(key, days[key]) for key in sorted(days)],
            "totals": _totals(days),
        }
    return {
        "schema": _SCHEMA,
        "disclaimer": _DISCLAIMER,
        "days": [_day_payload(key, days[key]) for key in sorted(days)],
        "totals": _totals(days),
    }


def save_day(body: dict) -> dict:
    if not isinstance(body, dict):
        raise JobError("body must be an object")
    day = _require_date(body.get("date"))
    if "hand_minutes" not in body or "delegated_minutes" not in body:
        raise JobError("hand_minutes and delegated_minutes are required")
    hand = _require_minutes(body.get("hand_minutes"), "hand_minutes")
    delegated = _require_minutes(body.get("delegated_minutes"), "delegated_minutes")
    note = _require_note(body.get("note"))
    row = {
        "date": day,
        "hand_minutes": hand,
        "delegated_minutes": delegated,
        "note": note,
    }
    with _LOCK:
        store = _load()
        store["days"][day] = row
        _save(store)
        days = store["days"]
    return {
        "schema": _SCHEMA,
        "disclaimer": _DISCLAIMER,
        "day": _day_payload(day, row),
        "days": [_day_payload(key, days[key]) for key in sorted(days)],
        "totals": _totals(days),
    }


def clear_day(query: dict | None = None) -> dict:
    query = query or {}
    day = _require_date((query.get("date") or [None])[0])
    with _LOCK:
        store = _load()
        store["days"].pop(day, None)
        if store["days"]:
            _save(store)
        else:
            path = _path()
            if path.is_file():
                path.unlink()
        days = store["days"]
    return {
        "schema": _SCHEMA,
        "disclaimer": _DISCLAIMER,
        "day": _day_payload(day, None),
        "days": [_day_payload(key, days[key]) for key in sorted(days)],
        "totals": _totals(days),
    }
