"""Four binary daily habits on the Agent-Assistants store."""

from __future__ import annotations

import threading
from typing import Any

from src.agents import paths
from src.dashboard.today.day import TIMEZONE, habit_day_iso
from src.shared.errors import JobError

HABITS: tuple[tuple[str, str], ...] = (
    ("sleep", "Sleep"),
    ("walk", "Walk"),
    ("outside", "Time outside"),
    ("exercise", "Exercise"),
)
HABIT_IDS = frozenset(hid for hid, _ in HABITS)

_LOCK = threading.Lock()
# data_root -> habit_id -> day ISO -> outcome ("done" | "skipped")
_LOGS: dict[str, dict[str, dict[str, str]]] = {}


def reset_habits() -> None:
    with _LOCK:
        _LOGS.clear()


def _home() -> str:
    return str(paths.data_root())


def _logs() -> dict[str, dict[str, str]]:
    home = _home()
    with _LOCK:
        store = _LOGS.get(home)
        if store is None:
            store = {hid: {} for hid, _ in HABITS}
            _LOGS[home] = store
        return store


def list_today(now: float) -> list[dict[str, Any]]:
    day = habit_day_iso(now)
    logs = _logs()
    rows = []
    for hid, title in HABITS:
        outcome = logs.get(hid, {}).get(day)
        rows.append(
            {
                "id": hid,
                "title": title,
                "measure": "binary",
                "period": "day",
                "tz": TIMEZONE,
                "day": day,
                "done": outcome == "done",
                "outcome": outcome,
            }
        )
    return rows


def checkin(habit_id: str, now: float, done: bool) -> dict[str, Any]:
    if habit_id not in HABIT_IDS:
        raise JobError(f"not found: {habit_id}", 404)
    day = habit_day_iso(now)
    logs = _logs()
    with _LOCK:
        bucket = logs.setdefault(habit_id, {})
        if done:
            bucket[day] = "done"
        else:
            bucket.pop(day, None)
    for row in list_today(now):
        if row["id"] == habit_id:
            return row
    raise JobError(f"not found: {habit_id}", 404)
