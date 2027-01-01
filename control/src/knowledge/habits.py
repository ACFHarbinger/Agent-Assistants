"""Stdlib Today-habit persist through the knowledge worker.

Control never imports pycozo. ``src.knowledge.store`` is the only RPC path.
"""

from __future__ import annotations

from collections.abc import Callable
from pathlib import Path
from typing import Any

from src.knowledge import store
from src.shared.errors import JobError

UNAVAILABLE = frozenset({502, 503, 504})


def _unavailable(exc: JobError) -> bool:
    return exc.status in UNAVAILABLE


def _call(work: Callable[[], Any]) -> Any:
    try:
        return work()
    except OSError as exc:
        raise JobError(f"knowledge worker is not running: {exc}", 503) from exc


def seed(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    return _call(lambda: store.habits_seed(db=db))


def load_logs(*, db: str | Path | None = None) -> dict[str, dict[str, str]]:
    return _call(lambda: store.habits_load(db=db))


def checkin(
    habit_id: str, now: float, done: bool, *, db: str | Path | None = None
) -> dict[str, Any]:
    return _call(lambda: store.habits_checkin(habit_id, now, done, db=db))


def restore_logs(
    logs: dict[str, dict[str, str]], *, db: str | Path | None = None
) -> dict[str, dict[str, str]]:
    return _call(lambda: store.habits_restore(logs, db=db))


def reset_logs(*, db: str | Path | None = None) -> dict[str, int]:
    return _call(lambda: store.habits_reset(db=db))


def try_seed(*, db: str | Path | None = None) -> bool:
    """True when the worker can seed the four habit rows."""
    try:
        seed(db=db)
    except JobError as exc:
        if _unavailable(exc):
            return False
        raise
    return True
