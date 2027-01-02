"""Stdlib XP award-log helpers. Cozo writes stay in the knowledge worker."""

from __future__ import annotations

from typing import Any

from src.knowledge import store

DEFAULT_DAILY_CAP_XP = 200
XP_PER_HABIT = 10
XP_PER_TASK = 25


def summary(
    *,
    now: float | None = None,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp("summary", {"now": now, "utc_offset_secs": utc_offset_secs}, db=db)


def awards(
    *,
    now: float | None = None,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> list[dict[str, Any]]:
    return store.xp("awards", {"now": now, "utc_offset_secs": utc_offset_secs}, db=db)


def backfill(
    *,
    now: float | None = None,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp("backfill", {"now": now, "utc_offset_secs": utc_offset_secs}, db=db)


def sweep_cozo(
    *,
    now: float | None = None,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp("sweep", {"now": now, "utc_offset_secs": utc_offset_secs}, db=db)


def record(
    source: str,
    kind: str,
    *,
    node_id: str | None = None,
    base_xp: int,
    occurred_at: float,
    day: int | None = None,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp(
        "record",
        {
            "source": source,
            "kind": kind,
            "node_id": node_id,
            "base_xp": base_xp,
            "occurred_at": occurred_at,
            "day": day,
            "utc_offset_secs": utc_offset_secs,
        },
        db=db,
    )


def award_habit(
    habit_id: str,
    at: float,
    *,
    uuid_node: bool = True,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp(
        "habit",
        {
            "habit_id": habit_id,
            "at": at,
            "uuid_node": uuid_node,
            "utc_offset_secs": utc_offset_secs,
        },
        db=db,
    )


def award_task(
    task_id: str,
    at: float,
    *,
    require_task: bool = True,
    utc_offset_secs: int | None = None,
    db: str | None = None,
) -> dict[str, Any]:
    return store.xp(
        "task",
        {
            "id": task_id,
            "at": at,
            "require_task": require_task,
            "utc_offset_secs": utc_offset_secs,
        },
        db=db,
    )


def seed(data: dict[str, Any], *, db: str | None = None) -> dict[str, Any]:
    return store.xp("seed", {"data": data}, db=db)
