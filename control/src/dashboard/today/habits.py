"""Four binary daily habits on the Agent-Assistants store."""

from __future__ import annotations

import json
import os
import threading
from pathlib import Path
from typing import Any

from src.agents import paths
from src.dashboard.today.day import TIMEZONE, habit_day_iso, habit_week_days
from src.knowledge import habits as knowledge_habits
from src.shared.errors import JobError

HABITS: tuple[tuple[str, str], ...] = (
    ("sleep", "Sleep"),
    ("walk", "Walk"),
    ("outside", "Time outside"),
    ("exercise", "Exercise"),
)
HABIT_IDS = frozenset(hid for hid, _ in HABITS)
_OUTCOMES = frozenset({"done", "skipped"})
_STORE_NAME = "habit_logs.json"
_UNAVAILABLE = frozenset({502, 503, 504})

_LOCK = threading.Lock()
# data_root -> habit_id -> day ISO -> outcome ("done" | "skipped")
_LOGS: dict[str, dict[str, dict[str, str]]] = {}
# data_root -> True when the knowledge worker accepted a habit seed
_COZO: dict[str, bool] = {}


def store_path() -> Path:
    return paths.data_root() / "today" / _STORE_NAME


def reset_habits() -> None:
    """Drop the in-memory cache, JSON file, and Cozo logs for the current data root."""
    with _LOCK:
        _LOGS.clear()
        _COZO.clear()
        path = store_path()
        path.unlink(missing_ok=True)
    try:
        knowledge_habits.reset_logs()
    except JobError as exc:
        if exc.status not in _UNAVAILABLE:
            raise


def drop_habit_cache() -> None:
    """Forget in-memory logs so the next read reloads from disk (simulated restart)."""
    with _LOCK:
        _LOGS.clear()
        _COZO.clear()


def _home() -> str:
    return str(paths.data_root())


def _empty() -> dict[str, dict[str, str]]:
    return {hid: {} for hid, _ in HABITS}


def _normalize(data: object) -> dict[str, dict[str, str]]:
    store = _empty()
    if not isinstance(data, dict):
        return store
    for hid, _ in HABITS:
        bucket = data.get(hid)
        if not isinstance(bucket, dict):
            continue
        for day, outcome in bucket.items():
            if isinstance(day, str) and outcome in _OUTCOMES:
                store[hid][day] = outcome
    return store


def _disk_snapshot() -> dict[str, dict[str, str]] | None:
    """Return the JSON fallback map, or None when the file is missing or unreadable."""
    path = store_path()
    if not path.is_file():
        return None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(data, dict):
        return None
    return _normalize(data)


def _load_from_disk() -> dict[str, dict[str, str]]:
    snapshot = _disk_snapshot()
    return _empty() if snapshot is None else snapshot


def _save_to_disk(store: dict[str, dict[str, str]]) -> None:
    path = store_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    payload = {hid: dict(sorted(store.get(hid, {}).items())) for hid, _ in HABITS}
    temporary = path.with_suffix(".tmp")
    fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        os.fchmod(fd, 0o600)
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            json.dump(payload, stream, indent=2, sort_keys=True)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def _cozo_ready(home: str) -> bool:
    cached = _COZO.get(home)
    if cached is not None:
        return cached
    ready = knowledge_habits.try_seed()
    _COZO[home] = ready
    return ready


def _load_from_cozo() -> dict[str, dict[str, str]] | None:
    home = _home()
    try:
        if not _cozo_ready(home):
            return None
        loaded = _normalize(knowledge_habits.load_logs())
        disk = _disk_snapshot()
        if disk is not None:
            loaded = _normalize(knowledge_habits.restore_logs(disk))
        _save_to_disk(loaded)
        return loaded
    except JobError as exc:
        if exc.status in _UNAVAILABLE:
            _COZO[home] = False
            return None
        raise


def _logs() -> dict[str, dict[str, str]]:
    home = _home()
    with _LOCK:
        store = _LOGS.get(home)
        if store is None:
            store = _load_from_cozo()
            if store is None:
                store = _load_from_disk()
            _LOGS[home] = store
        return store


def list_today(now: float) -> list[dict[str, Any]]:
    day = habit_day_iso(now)
    logs = _logs()
    rows = []
    for hid, title in HABITS:
        outcome = logs.get(hid, {}).get(day)
        shown = outcome if outcome == "done" else None
        rows.append(
            {
                "id": hid,
                "title": title,
                "measure": "binary",
                "period": "day",
                "tz": TIMEZONE,
                "day": day,
                "done": shown == "done",
                "outcome": shown,
            }
        )
    return rows


def list_week(now: float) -> dict[str, Any]:
    """Seven habit-days of the current Sunday-start week.

    A day lists only habits that have a stored log. Empty days stay empty.
    """
    logs = _logs()
    days = []
    week = habit_week_days(now)
    for day in week:
        iso = day.isoformat()
        logged = []
        for hid, title in HABITS:
            outcome = logs.get(hid, {}).get(iso)
            if outcome != "done":
                continue
            logged.append(
                {
                    "id": hid,
                    "title": title,
                    "day": iso,
                    "done": True,
                    "outcome": "done",
                }
            )
        days.append({"day": iso, "habits": logged})
    return {
        "start": week[0].isoformat(),
        "end": week[-1].isoformat(),
        "days": days,
    }


def checkin(habit_id: str, now: float, done: bool) -> dict[str, Any]:
    if habit_id not in HABIT_IDS:
        raise JobError(f"not found: {habit_id}", 404)
    day = habit_day_iso(now)
    logs = _logs()
    home = _home()
    with _LOCK:
        bucket = logs.setdefault(habit_id, {})
        if done:
            bucket[day] = "done"
        else:
            bucket[day] = "skipped"
        if _COZO.get(home):
            try:
                knowledge_habits.checkin(habit_id, now, done)
            except JobError as exc:
                if exc.status not in _UNAVAILABLE:
                    raise
                _COZO[home] = False
        _save_to_disk(logs)
    for row in list_today(now):
        if row["id"] == habit_id:
            return row
    raise JobError(f"not found: {habit_id}", 404)
