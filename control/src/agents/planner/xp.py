"""Planner XP: award from stored habit logs, completed tasks, and ended events.

Habit check-in, calendar, and planner routes stay on their own lanes. This
module reads the logs those lanes already persist and writes the append-only
``xp_award`` relation through ``src.knowledge.store``.
"""

from __future__ import annotations

import json
import time
from datetime import date, datetime
from typing import Any
from uuid import UUID

from src.agents import paths
from src.agents.planner import calendar as cal
from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import KnowledgeStore, open_store
from src.knowledge import xp as xp_store

HABIT_LOG_NAME = "habit_logs.json"


def _now(now: float | None) -> float:
    return time.time() if now is None else float(now)


def local_offset_secs(at: float) -> int:
    offset = datetime.fromtimestamp(at).astimezone().utcoffset()
    return int(offset.total_seconds()) if offset is not None else 0


def local_day(at: float, utc_offset_secs: int | None = None) -> int:
    offset = local_offset_secs(at) if utc_offset_secs is None else utc_offset_secs
    return int((at + float(offset)) // 86400)


def _habit_log_path():
    return paths.data_root() / "today" / HABIT_LOG_NAME


def stored_habit_logs() -> dict[str, dict[str, str]]:
    """Read Today habit logs from disk. Does not import the check-in module."""
    path = _habit_log_path()
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    if not isinstance(data, dict):
        return {}
    out: dict[str, dict[str, str]] = {}
    for habit_id, days in data.items():
        if not isinstance(habit_id, str) or not isinstance(days, dict):
            continue
        bucket: dict[str, str] = {}
        for day, outcome in days.items():
            if isinstance(day, str) and outcome in {"done", "skipped"}:
                bucket[day] = outcome
        out[habit_id] = bucket
    return out


def _iso_day_noon(day: str) -> tuple[int, float] | None:
    try:
        parsed = datetime.fromisoformat(day)
    except ValueError:
        return None
    local = parsed.replace(hour=12, minute=0, second=0, microsecond=0)
    if local.tzinfo is None:
        local = local.astimezone()
    # Today has already assigned the habit day. A sweep's offset must not shift it.
    return (parsed.date() - date(1970, 1, 1)).days, local.timestamp()


def _award_json_habits(utc_offset_secs: int) -> int:
    paid = 0
    for habit_id, days in stored_habit_logs().items():
        for day, outcome in days.items():
            if outcome != "done":
                continue
            parsed = _iso_day_noon(day)
            if parsed is None:
                continue
            award_day, at = parsed
            result = xp_store.record(
                f"habit:{habit_id}:{award_day}",
                "habit",
                node_id=None,
                base_xp=xp_store.XP_PER_HABIT,
                occurred_at=at,
                day=award_day,
                utc_offset_secs=utc_offset_secs,
            )
            paid += int(result.get("xp") or 0)
    return paid


def _first_done_at(store: KnowledgeStore, node_id: UUID) -> float | None:
    events = store.status_events.get(node_id) or []
    dones = [at for at, status in events if status == "done"]
    return min(dones) if dones else None


def _award_planner_tasks(store: KnowledgeStore, utc_offset_secs: int) -> int:
    paid = 0
    for node in store.nodes.values():
        if not node.live or node.node_type != "task":
            continue
        at = _first_done_at(store, node.id)
        if at is None:
            continue
        result = xp_store.award_task(
            str(node.id),
            at,
            require_task=False,
            utc_offset_secs=utc_offset_secs,
        )
        paid += int(result.get("xp") or 0)
    return paid


def _event_paid_through() -> dict[str, float]:
    paid: dict[str, float] = {}
    for row in xp_store.awards():
        if row.get("kind") != "event":
            continue
        node_id = row.get("node_id")
        if not node_id:
            continue
        at = float(row.get("occurred_at") or 0.0)
        paid[str(node_id)] = max(paid.get(str(node_id), at), at)
    return paid


def _award_planner_events(store: KnowledgeStore, now: float, utc_offset_secs: int) -> int:
    paid_through = _event_paid_through()
    awards: list[tuple[int, float, str, str | None, float]] = []
    repeats = {row.node_id: row for row in store.recurrences.values() if row.mode == "schedule"}
    for node in store.nodes.values():
        if not node.live or node.node_type != "event":
            continue
        schedule = store.schedules.get(node.id)
        if schedule is None or not schedule.live:
            continue
        event_id = str(node.id)
        if node.id in repeats:
            continue
        when = schedule.ends_at if schedule.ends_at is not None else schedule.starts_at
        if when is None or when > now:
            continue
        start = schedule.starts_at if schedule.starts_at is not None else when
        already = paid_through.get(event_id)
        if already is not None and start < already:
            continue
        day = local_day(when, utc_offset_secs)
        awards.append((day, when, f"event:{event_id}", event_id, when))

    repeating_ids = [
        node.id
        for node in store.nodes.values()
        if node.live and node.node_type == "event" and node.id in repeats
    ]
    if repeating_ids:
        starts = [
            store.schedules[node_id].starts_at
            for node_id in repeating_ids
            if node_id in store.schedules and store.schedules[node_id].starts_at is not None
        ]
        to = now + 1.0
        chunk_start = min(starts) if starts else now
        entries: list[dict] = []
        try:
            while chunk_start < to:
                chunk_end = min(chunk_start + float(cal.MAX_WINDOW_DAYS * 86_400), to)
                if chunk_end <= chunk_start:
                    break
                entries.extend(cal.window(store, chunk_start, chunk_end))
                chunk_start = chunk_end
        except (KnowledgeError, ValueError, OSError):
            entries = []
        wanted = {str(node_id) for node_id in repeating_ids}
        for entry in entries:
            if entry.get("node_type") != "event":
                continue
            event_id = str(entry.get("node_id") or "")
            key = entry.get("occurrence_key")
            if event_id not in wanted or not key:
                continue
            start = float(entry.get("starts_at") or 0.0)
            end = entry.get("ends_at")
            when = float(end) if end is not None else start
            bound = paid_through.get(event_id)
            if when > now or (bound is not None and start < bound):
                continue
            day = local_day(when, utc_offset_secs)
            awards.append((day, when, f"event:{event_id}:{key}", event_id, when))

    awards.sort()
    paid = 0
    for day, _when, source, node_id, occurred_at in awards:
        result = xp_store.record(
            source,
            "event",
            node_id=node_id,
            base_xp=xp_store.XP_PER_TASK,
            occurred_at=occurred_at,
            day=day,
            utc_offset_secs=utc_offset_secs,
        )
        paid += int(result.get("xp") or 0)
    return paid


def sweep(now: float | None = None, utc_offset_secs: int | None = None) -> dict[str, Any]:
    when = _now(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    xp_store.backfill(now=when, utc_offset_secs=offset)
    cozo = xp_store.sweep_cozo(now=when, utc_offset_secs=offset)
    paid = int(cozo.get("paid") or 0)
    paid += _award_json_habits(offset)
    store = open_store()
    paid += _award_planner_tasks(store, offset)
    paid += _award_planner_events(store, when, offset)
    summary = xp_store.summary(now=when, utc_offset_secs=offset)
    summary["paid"] = paid
    return summary


def summary(now: float | None = None, utc_offset_secs: int | None = None) -> dict[str, Any]:
    when = _now(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    return xp_store.summary(now=when, utc_offset_secs=offset)


def awards(now: float | None = None, utc_offset_secs: int | None = None) -> list[dict[str, Any]]:
    when = _now(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    return xp_store.awards(now=when, utc_offset_secs=offset)


def backfill(now: float | None = None, utc_offset_secs: int | None = None) -> dict[str, Any]:
    when = _now(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    return xp_store.backfill(now=when, utc_offset_secs=offset)
