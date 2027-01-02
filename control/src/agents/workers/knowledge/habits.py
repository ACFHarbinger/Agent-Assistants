"""Today habit definitions and append-only check-ins on schema 003."""

from __future__ import annotations

import uuid
from datetime import date, datetime, timedelta
from typing import Any
from zoneinfo import ZoneInfo

from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_uuid
from src.shared.errors import JobError

TIMEZONE = "Europe/Lisbon"
DAY_START_MIN = 4 * 60
TZ = ZoneInfo(TIMEZONE)
HABIT_NS = uuid.UUID("6ba7b811-9dad-11d1-80b4-00c04fd430c8")

HABITS: tuple[tuple[str, str], ...] = (
    ("sleep", "Sleep"),
    ("walk", "Walk"),
    ("outside", "Time outside"),
    ("exercise", "Exercise"),
)
HABIT_NODE_IDS = {
    slug: str(uuid.uuid5(HABIT_NS, f"rogue-play:today-habit:{slug}")) for slug, _ in HABITS
}
NODE_TO_SLUG = {node_id: slug for slug, node_id in HABIT_NODE_IDS.items()}

NODE_PUT = (
    "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
    "id = to_uuid($id), title = $title, path = $path, created_at = $created, "
    "updated_at = $updated, node_type = $type, supertags = $tags, links = [] "
    ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }"
)
HABIT_PUT = (
    "?[node_id, polarity, measure, unit, target, period, quota, interval, weekdays, "
    "tracking, tz, day_start_min, paused] := "
    "node_id = to_uuid($id), polarity = 'build', measure = 'binary', unit = '', "
    "target = 1.0, period = 'day', quota = 1, interval = 1, weekdays = [], "
    "tracking = 'checkin', tz = $tz, day_start_min = $day_start, paused = false "
    ":put habit { node_id => polarity, measure, unit, target, period, quota, interval, "
    "weekdays, tracking, tz, day_start_min, paused }"
)
LOG_PUT = (
    "?[habit_id, at, period_index, outcome, value] := "
    "habit_id = to_uuid($id), at = $at, period_index = $period, outcome = $outcome, "
    "value = $value "
    ":put habit_log { habit_id, at => period_index, outcome, value }"
)


def habit_day(now: float) -> date:
    """Calendar date of the Lisbon habit day that contains ``now`` (starts 04:00)."""
    shifted = datetime.fromtimestamp(now, TZ) - timedelta(minutes=DAY_START_MIN)
    return shifted.date()


def _empty_logs() -> dict[str, dict[str, str]]:
    return {slug: {} for slug, _ in HABITS}


def _require_slug(habit_id: str) -> str:
    if habit_id not in HABIT_NODE_IDS:
        raise JobError(f"not found: {habit_id}", 404)
    return habit_id


def ensure_habits(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    """Insert the four Today habit nodes and definition rows when they are missing."""
    now = engine.now()
    with engine.write_lock():
        for slug, title in HABITS:
            node_id = HABIT_NODE_IDS[slug]
            found = engine.one(
                "?[id] := *node{id @ 'NOW'}, id = to_uuid($id)",
                {"id": node_id},
            )
            if found is None:
                engine.run(
                    NODE_PUT,
                    {
                        "id": node_id,
                        "title": title,
                        "path": f"today/habits/{slug}",
                        "created": now,
                        "updated": now,
                        "type": "habit",
                        "tags": ["Habit"],
                    },
                )
            defined = engine.one(
                "?[node_id] := *habit{node_id @ 'NOW'}, node_id = to_uuid($id)",
                {"id": node_id},
            )
            if defined is None:
                engine.run(
                    HABIT_PUT,
                    {"id": node_id, "tz": TIMEZONE, "day_start": DAY_START_MIN},
                )
    return [
        {
            "id": slug,
            "title": title,
            "node_id": HABIT_NODE_IDS[slug],
            "measure": "binary",
            "period": "day",
            "tz": TIMEZONE,
            "day_start_min": DAY_START_MIN,
        }
        for slug, title in HABITS
    ]


def load_logs(engine: KnowledgeEngine) -> dict[str, dict[str, str]]:
    """Latest done check-in per habit day. A later skip clears that day."""
    ensure_habits(engine)
    latest: dict[tuple[str, int], tuple[float, str]] = {}
    for row in engine.rows(
        "?[habit_id, at, period_index, outcome] := *habit_log{habit_id, at, period_index, outcome}"
    ):
        slug = NODE_TO_SLUG.get(as_uuid(row.get("habit_id")))
        if slug is None:
            continue
        period = int(row.get("period_index") or 0)
        at = as_float(row.get("at"))
        outcome = str(row.get("outcome") or "")
        key = (slug, period)
        previous = latest.get(key)
        if previous is None or at >= previous[0]:
            latest[key] = (at, outcome)
    store = _empty_logs()
    for (slug, period), (_at, outcome) in latest.items():
        if outcome == "done" and period > 0:
            store[slug][date.fromordinal(period).isoformat()] = "done"
    return store


def _next_at(engine: KnowledgeEngine, node_id: str, now: float) -> float:
    at = float(now)
    taken = {
        as_float(row.get("logged_at"))
        for row in engine.rows(
            "?[logged_at] := *habit_log{habit_id, at: logged_at}, habit_id = to_uuid($id)",
            {"id": node_id},
        )
    }
    while at in taken:
        at += 1e-6
    return at


def checkin(engine: KnowledgeEngine, habit_id: str, now: float, done: bool) -> dict[str, Any]:
    slug = _require_slug(habit_id)
    if not isinstance(done, bool):
        raise JobError("done must be a boolean", 400)
    ensure_habits(engine)
    node_id = HABIT_NODE_IDS[slug]
    day = habit_day(now)
    outcome = "done" if done else "skipped"
    with engine.write_lock():
        at = _next_at(engine, node_id, now)
        engine.run(
            LOG_PUT,
            {
                "id": node_id,
                "at": at,
                "period": day.toordinal(),
                "outcome": outcome,
                "value": 1.0 if done else 0.0,
            },
        )
    return {
        "id": slug,
        "node_id": node_id,
        "day": day.isoformat(),
        "done": done,
        "outcome": "done" if done else None,
        "at": at,
        "period_index": day.toordinal(),
    }


def _noon(day: str) -> float | None:
    try:
        parsed = date.fromisoformat(day)
    except ValueError:
        return None
    return datetime(parsed.year, parsed.month, parsed.day, 12, 0, tzinfo=TZ).timestamp()


def _latest_period_at(engine: KnowledgeEngine, node_id: str, period: int) -> float | None:
    latest = None
    for row in engine.rows(
        "?[logged_at, period_index] := *habit_log{habit_id, at: logged_at, period_index}, "
        "habit_id = to_uuid($id)",
        {"id": node_id},
    ):
        if int(row.get("period_index") or 0) != period:
            continue
        at = as_float(row.get("logged_at"))
        if latest is None or at > latest:
            latest = at
    return latest


def _restore_write(engine: KnowledgeEngine, slug: str, day: str, done: bool) -> None:
    """Append a fallback row later than any existing log for that habit day."""
    try:
        parsed = date.fromisoformat(day)
    except ValueError:
        return
    noon = _noon(day)
    if noon is None:
        return
    node_id = HABIT_NODE_IDS[slug]
    period = parsed.toordinal()
    latest = _latest_period_at(engine, node_id, period)
    start = noon if latest is None else latest
    with engine.write_lock():
        at = _next_at(engine, node_id, start)
        engine.run(
            LOG_PUT,
            {
                "id": node_id,
                "at": at,
                "period": period,
                "outcome": "done" if done else "skipped",
                "value": 1.0 if done else 0.0,
            },
        )


def restore_logs(engine: KnowledgeEngine, logs: object) -> dict[str, dict[str, str]]:
    """Merge JSON fallback writes into Cozo. Missing JSON days are not unchecks."""
    if not isinstance(logs, dict):
        raise JobError("logs must be an object", 400)
    current = load_logs(engine)
    for slug, _title in HABITS:
        bucket = logs.get(slug)
        if not isinstance(bucket, dict):
            continue
        for day, outcome in bucket.items():
            if not isinstance(day, str):
                continue
            if outcome == "done" and day not in current[slug]:
                _restore_write(engine, slug, day, True)
            elif outcome == "skipped" and day in current[slug]:
                _restore_write(engine, slug, day, False)
    return load_logs(engine)


def reset_logs(engine: KnowledgeEngine) -> dict[str, int]:
    """Drop append-only rows for the four Today habits. Used by tests."""
    ensure_habits(engine)
    removed = 0
    with engine.write_lock():
        for row in engine.rows("?[habit_id, at] := *habit_log{habit_id, at}"):
            node_id = as_uuid(row.get("habit_id"))
            if node_id not in NODE_TO_SLUG:
                continue
            engine.run(
                "?[habit_id, at] := habit_id = to_uuid($id), at = $at "
                ":rm habit_log { habit_id, at }",
                {"id": node_id, "at": as_float(row.get("at"))},
            )
            removed += 1
    return {"removed": removed}
