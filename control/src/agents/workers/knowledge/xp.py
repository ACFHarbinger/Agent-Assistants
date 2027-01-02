"""Append-only XP award log in the Cozo knowledge worker.

XP is written when it is earned and never removed. Each row is keyed by
``source``, so one source never pays twice. The daily cap is applied when
awarding; a source that arrives after the cap is recorded with 0. Streaks
never multiply XP.
"""

from __future__ import annotations

import time
from datetime import UTC, date, datetime, timedelta
from typing import Any
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from src.agents.recurrence import RecurrenceError, Series, TaskMode, expand, parse_rrule
from src.agents.workers.knowledge import habits
from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_uuid
from src.shared.errors import JobError

PREF_GAMIFICATION_ENABLED = "gamification.enabled"
PREF_DAILY_CAP_XP = "gamification.daily_cap_xp"
PREF_EVENTS_SWEPT_THROUGH = "gamification.events_swept_through"

DEFAULT_DAILY_CAP_XP = 200
XP_PER_HABIT = 10
XP_PER_TASK = 25

AWARD_KIND_HABIT = "habit"
AWARD_KIND_TASK = "task"
AWARD_KIND_EVENT = "event"

LEVEL_XP_SCALE = 100.0
LEVELS_PER_DOUBLING = 2.0
MAX_LEVEL = 200
MAX_WINDOW_DAYS = 400
SWEEP_CHUNK_SECS = float(MAX_WINDOW_DAYS * 86_400)


def local_offset_secs(at: float) -> int:
    local = datetime.fromtimestamp(at).astimezone()
    offset = local.utcoffset()
    return int(offset.total_seconds()) if offset is not None else 0


def local_day(at: float, utc_offset_secs: int | None = None) -> int:
    offset = local_offset_secs(at) if utc_offset_secs is None else utc_offset_secs
    return int((at + float(offset)) // 86400)


def threshold_for_level(level: int) -> int:
    if level <= 1:
        return 0
    exponent = float(level - 1) / LEVELS_PER_DOUBLING
    return round(LEVEL_XP_SCALE * (2.0**exponent - 1.0))


def level_for_xp(total_xp: int) -> dict[str, Any]:
    total_xp = max(0, int(total_xp))
    level = 1
    while level < MAX_LEVEL and threshold_for_level(level + 1) <= total_xp:
        level += 1
    current_level_xp = threshold_for_level(level)
    next_level_xp = threshold_for_level(level + 1)
    span = max(next_level_xp - current_level_xp, 1)
    progress_pct = int(max(0.0, min(100.0, ((total_xp - current_level_xp) / span) * 100.0)))
    if level == 1:
        title = "Novice"
    elif level == 2:
        title = "Initiate"
    elif level == 3:
        title = "Apprentice"
    elif level == 4:
        title = "Practitioner"
    elif level == 5:
        title = "Journeyman"
    elif level == 6:
        title = "Scholar"
    elif level == 7:
        title = "Researcher"
    elif level == 8:
        title = "Specialist"
    elif level == 9:
        title = "Strategist"
    elif level == 10:
        title = "Master"
    elif 11 <= level <= 14:
        title = "Grandmaster"
    elif 15 <= level <= 19:
        title = "Luminary"
    else:
        title = "Paragon"
    return {
        "level": level,
        "title": title,
        "total_xp": total_xp,
        "current_level_xp": current_level_xp,
        "next_level_xp": next_level_xp,
        "progress_pct": progress_pct,
    }


def _int(value: object, default: int = 0) -> int:
    if isinstance(value, bool) or value is None:
        return default
    if isinstance(value, int):
        return value
    if isinstance(value, float):
        return int(value)
    try:
        return int(value)  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return default


def _preference(engine: KnowledgeEngine, key: str) -> str | None:
    row = engine.one(
        "?[value] := *planner_preference{key: $key, value}",
        {"key": key},
    )
    if row is None:
        return None
    value = row.get("value")
    return None if value is None else str(value)


def _set_preference(engine: KnowledgeEngine, key: str, value: str) -> None:
    engine.run(
        "?[key, value] <- [[$key, $value]] :put planner_preference { key => value }",
        {"key": key, "value": value},
    )


def is_gamification_enabled(engine: KnowledgeEngine) -> bool:
    return _preference(engine, PREF_GAMIFICATION_ENABLED) == "true"


def daily_cap_xp(engine: KnowledgeEngine) -> int:
    raw = _preference(engine, PREF_DAILY_CAP_XP)
    if raw is not None:
        try:
            parsed = int(raw)
        except ValueError:
            parsed = 0
        if parsed > 0:
            return parsed
    return DEFAULT_DAILY_CAP_XP


def award_exists(engine: KnowledgeEngine, source: str) -> bool:
    return (
        engine.one("?[source] := *xp_award{source}, source = $source", {"source": source})
        is not None
    )


def xp_awarded_on_day(engine: KnowledgeEngine, day: int) -> int:
    row = engine.one(
        "?[sum(xp)] := *xp_award{day, xp}, day = $day",
        {"day": day},
    )
    if row is None:
        return 0
    return _int(next(iter(row.values()), 0))


def total_xp(engine: KnowledgeEngine) -> int:
    row = engine.one("?[sum(xp)] := *xp_award{xp}")
    if row is None:
        return 0
    return _int(next(iter(row.values()), 0))


def list_awards(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[source, kind, node_id, xp, day, occurred_at, awarded_at] := "
        "*xp_award{source, kind, node_id, xp, day, occurred_at, awarded_at}"
    )
    out = []
    for row in rows:
        node_id = row.get("node_id")
        out.append(
            {
                "source": str(row.get("source") or ""),
                "kind": str(row.get("kind") or ""),
                "node_id": None if node_id is None else as_uuid(node_id),
                "xp": _int(row.get("xp")),
                "day": _int(row.get("day")),
                "occurred_at": as_float(row.get("occurred_at")),
                "awarded_at": as_float(row.get("awarded_at")),
            }
        )
    out.sort(key=lambda item: (item["day"], item["occurred_at"], item["source"]))
    return out


def record_award(
    engine: KnowledgeEngine,
    *,
    source: str,
    kind: str,
    node_id: str | None,
    base_xp: int,
    occurred_at: float,
    day: int | None = None,
    awarded_at: float | None = None,
    utc_offset_secs: int | None = None,
) -> dict[str, Any]:
    if not source:
        raise JobError("source must be a non-empty string", 400)
    if kind not in {AWARD_KIND_HABIT, AWARD_KIND_TASK, AWARD_KIND_EVENT}:
        raise JobError("kind must be habit, task or event", 400)
    when = float(occurred_at)
    award_day = local_day(when, utc_offset_secs) if day is None else int(day)
    paid_at = time.time() if awarded_at is None else float(awarded_at)
    with engine.write_lock():
        if award_exists(engine, source):
            existing = engine.one(
                "?[xp] := *xp_award{source, xp}, source = $source",
                {"source": source},
            )
            return {
                "source": source,
                "xp": 0,
                "recorded": False,
                "already": True,
                "kept_xp": _int(existing.get("xp") if existing else 0),
            }
        cap = daily_cap_xp(engine)
        left = max(cap - xp_awarded_on_day(engine, award_day), 0)
        xp = max(min(int(base_xp), left), 0)
        if node_id:
            engine.run(
                "?[source, kind, node_id, xp, day, occurred_at, awarded_at] := "
                "source = $source, kind = $kind, node_id = to_uuid($node_id), "
                "xp = $xp, day = $day, occurred_at = $occurred_at, awarded_at = $awarded_at "
                ":put xp_award { source => kind, node_id, xp, day, occurred_at, awarded_at }",
                {
                    "source": source,
                    "kind": kind,
                    "node_id": node_id,
                    "xp": xp,
                    "day": award_day,
                    "occurred_at": when,
                    "awarded_at": paid_at,
                },
            )
        else:
            engine.run(
                "?[source, kind, node_id, xp, day, occurred_at, awarded_at] <- "
                "[[$source, $kind, null, $xp, $day, $occurred_at, $awarded_at]] "
                ":put xp_award { source => kind, node_id, xp, day, occurred_at, awarded_at }",
                {
                    "source": source,
                    "kind": kind,
                    "xp": xp,
                    "day": award_day,
                    "occurred_at": when,
                    "awarded_at": paid_at,
                },
            )
    return {"source": source, "xp": xp, "recorded": True, "already": False, "kept_xp": xp}


def _pay_in_order(
    engine: KnowledgeEngine,
    awards: list[dict[str, Any]],
    *,
    utc_offset_secs: int | None = None,
) -> int:
    awards.sort(key=lambda item: (item["day"], item["occurred_at"], item["source"]))
    paid = 0
    awarded_at = time.time()
    for award in awards:
        result = record_award(
            engine,
            source=award["source"],
            kind=award["kind"],
            node_id=award.get("node_id"),
            base_xp=int(award["base_xp"]),
            occurred_at=float(award["occurred_at"]),
            day=int(award["day"]),
            awarded_at=awarded_at,
            utc_offset_secs=utc_offset_secs,
        )
        paid += int(result["xp"])
    return paid


def _habit_key(
    habit_id: str, at: float, utc_offset_secs: int | None, period_index: int = 0
) -> tuple[str, int]:
    # Today writes the same check-in under a slug in JSON and a UUID in Cozo.
    slug = habits.NODE_TO_SLUG.get(habit_id, habit_id)
    if slug in habits.HABIT_NODE_IDS:
        ordinal = period_index if period_index > 0 else habits.habit_day(at).toordinal()
        return slug, ordinal - date(1970, 1, 1).toordinal()
    return habit_id, local_day(at, utc_offset_secs)


def award_habit_done(
    engine: KnowledgeEngine,
    habit_id: str,
    at: float,
    *,
    utc_offset_secs: int | None = None,
    uuid_node: bool = True,
) -> dict[str, Any]:
    source_id, day = _habit_key(habit_id, at, utc_offset_secs)
    return record_award(
        engine,
        source=f"habit:{source_id}:{day}",
        kind=AWARD_KIND_HABIT,
        node_id=habit_id if uuid_node else None,
        base_xp=XP_PER_HABIT,
        occurred_at=at,
        day=day,
        utc_offset_secs=utc_offset_secs,
    )


def award_task_completed(
    engine: KnowledgeEngine,
    node_id: str,
    at: float,
    *,
    utc_offset_secs: int | None = None,
    require_task: bool = True,
) -> dict[str, Any]:
    if require_task:
        row = engine.one(
            "?[node_type] := *node{id, node_type @ 'NOW'}, id = to_uuid($id)",
            {"id": node_id},
        )
        if row is None or str(row.get("node_type") or "") != "task":
            return {"source": f"task:{node_id}", "xp": 0, "recorded": False, "already": False}
    return record_award(
        engine,
        source=f"task:{node_id}",
        kind=AWARD_KIND_TASK,
        node_id=node_id,
        base_xp=XP_PER_TASK,
        occurred_at=at,
        utc_offset_secs=utc_offset_secs,
    )


def _event_paid_through(engine: KnowledgeEngine) -> dict[str, float]:
    rows = engine.rows(
        "?[node_id, max(occurred_at)] := *xp_award{kind: 'event', node_id, occurred_at}, "
        "!is_null(node_id)"
    )
    out: dict[str, float] = {}
    for row in rows:
        node_id = as_uuid(row.get("node_id"))
        if not node_id:
            continue
        paid = row.get("max")
        if paid is None:
            paid = next((value for key, value in row.items() if key != "node_id"), 0.0)
        out[node_id] = as_float(paid)
    return out


def _as_uuid_key(value: object) -> str:
    return as_uuid(value)


def _live_events(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[id, starts_at, ends_at, repeats] := "
        "*node{id, node_type: 'event' @ 'NOW'}, "
        "*schedule{node_id: id, starts_at, ends_at @ 'NOW'}, "
        "repeats = false, not *recurrence{node_id: id} "
        "?[id, starts_at, ends_at, repeats] := "
        "*node{id, node_type: 'event' @ 'NOW'}, "
        "*schedule{node_id: id, starts_at, ends_at @ 'NOW'}, "
        "repeats = true, *recurrence{node_id: id}"
    )
    events = []
    for row in rows:
        events.append(
            {
                "id": _as_uuid_key(row.get("id")),
                "starts_at": None
                if row.get("starts_at") is None
                else as_float(row.get("starts_at")),
                "ends_at": None if row.get("ends_at") is None else as_float(row.get("ends_at")),
                "repeats": bool(row.get("repeats")),
            }
        )
    return events


def _recurrence_for(engine: KnowledgeEngine, node_id: str) -> dict[str, Any] | None:
    return engine.one(
        "?[id, rrule, dtstart, tz, mode] := *recurrence{id, node_id, rrule, dtstart, tz, mode}, "
        "node_id = to_uuid($id)",
        {"id": node_id},
    )


def _expand_event(
    engine: KnowledgeEngine,
    node_id: str,
    starts_at: float,
    ends_at: float | None,
    from_: float,
    to: float,
) -> list[dict[str, Any]]:
    rec = _recurrence_for(engine, node_id)
    if rec is None:
        return []
    tz_name = str(rec.get("tz") or "UTC")
    try:
        tz = ZoneInfo(tz_name)
    except (ZoneInfoNotFoundError, KeyError, ValueError):
        tz = ZoneInfo("UTC")
    duration = None
    if ends_at is not None and starts_at is not None:
        duration_secs = max(ends_at - starts_at, 0.0)
        duration = timedelta(seconds=duration_secs)
    try:
        series = Series(
            dtstart=datetime.fromtimestamp(as_float(rec.get("dtstart"), starts_at), UTC),
            timezone=tz,
            rule=parse_rrule(str(rec.get("rrule") or "")),
            all_day=False,
            mode=TaskMode.SCHEDULE
            if str(rec.get("mode") or "schedule") == "schedule"
            else TaskMode.COMPLETION,
            duration=duration,
        )
        if series.mode is TaskMode.COMPLETION:
            return []
        found = expand(
            series,
            datetime.fromtimestamp(from_, UTC),
            datetime.fromtimestamp(to, UTC),
            [],
        )
    except (RecurrenceError, ValueError, OSError):
        return []
    out = []
    for occurrence in found:
        start = occurrence.starts_at.timestamp()
        end = occurrence.ends_at.timestamp() if occurrence.ends_at is not None else start
        out.append(
            {
                "occurrence_key": occurrence.occurrence_key,
                "starts_at": start,
                "ends_at": end,
            }
        )
    return out


def award_attended_events(
    engine: KnowledgeEngine,
    now: float,
    *,
    utc_offset_secs: int | None = None,
) -> int:
    events = _live_events(engine)
    paid_through = _event_paid_through(engine)
    awards: list[dict[str, Any]] = []
    repeating: dict[str, float | None] = {}
    for event in events:
        event_id = event["id"]
        starts_at = event["starts_at"]
        ends_at = event["ends_at"]
        if event["repeats"]:
            repeating[event_id] = paid_through.get(event_id)
            continue
        when = ends_at if ends_at is not None else starts_at
        if when is None:
            continue
        already = paid_through.get(event_id)
        already_paid = (
            already is not None and (starts_at if starts_at is not None else when) < already
        )
        if when <= now and not already_paid:
            awards.append(
                {
                    "source": f"event:{event_id}",
                    "kind": AWARD_KIND_EVENT,
                    "node_id": event_id,
                    "base_xp": XP_PER_TASK,
                    "occurred_at": when,
                    "day": local_day(when, utc_offset_secs),
                }
            )
    if repeating:
        swept_raw = _preference(engine, PREF_EVENTS_SWEPT_THROUGH)
        try:
            swept_through = float(swept_raw) if swept_raw is not None else float("-inf")
        except ValueError:
            swept_through = float("-inf")
        from_ = float("inf")
        starts: dict[str, float] = {}
        ends: dict[str, float | None] = {}
        for event in events:
            if event["id"] not in repeating:
                continue
            rec = _recurrence_for(engine, event["id"])
            dtstart = as_float(rec.get("dtstart"), now) if rec else now
            bound = repeating[event["id"]]
            from_ = min(from_, dtstart if bound is None else max(bound, swept_through))
            starts[event["id"]] = event["starts_at"] if event["starts_at"] is not None else dtstart
            ends[event["id"]] = event["ends_at"]
        to = now + 1.0
        chunk_start = from_ if from_ != float("inf") else now
        while chunk_start < to:
            chunk_end = min(chunk_start + SWEEP_CHUNK_SECS, to)
            for event_id, bound in repeating.items():
                for occurrence in _expand_event(
                    engine,
                    event_id,
                    starts[event_id],
                    ends[event_id],
                    chunk_start,
                    chunk_end,
                ):
                    end = occurrence["ends_at"]
                    if end > now or (bound is not None and occurrence["starts_at"] < bound):
                        continue
                    awards.append(
                        {
                            "source": f"event:{event_id}:{occurrence['occurrence_key']}",
                            "kind": AWARD_KIND_EVENT,
                            "node_id": event_id,
                            "base_xp": XP_PER_TASK,
                            "occurred_at": end,
                            "day": local_day(end, utc_offset_secs),
                        }
                    )
            chunk_start = chunk_end
        if now > swept_through:
            _set_preference(engine, PREF_EVENTS_SWEPT_THROUGH, str(now))
    return _pay_in_order(engine, awards, utc_offset_secs=utc_offset_secs)


def _habit_awards_from_cozo(
    engine: KnowledgeEngine, utc_offset_secs: int | None
) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[habit_id, at, period_index] := *habit_log{habit_id, outcome: 'done', at, period_index}"
    )
    rows.sort(key=lambda row: as_float(row.get("at")))
    seen: set[tuple[str, int]] = set()
    awards = []
    for row in rows:
        habit_id = as_uuid(row.get("habit_id"))
        if not habit_id:
            continue
        at = as_float(row.get("at"))
        key = _habit_key(habit_id, at, utc_offset_secs, _int(row.get("period_index")))
        if key in seen:
            continue
        seen.add(key)
        source_id, day = key
        awards.append(
            {
                "source": f"habit:{source_id}:{day}",
                "kind": AWARD_KIND_HABIT,
                "node_id": habit_id,
                "base_xp": XP_PER_HABIT,
                "occurred_at": at,
                "day": day,
            }
        )
    return awards


def _task_awards_from_cozo(
    engine: KnowledgeEngine, utc_offset_secs: int | None
) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[node_id, min(at)] := *status_event{node_id, status: 'done', at}, "
        "*node{id: node_id, node_type: 'task' @ 'NOW'}"
    )
    awards = []
    for row in rows:
        node_id = as_uuid(row.get("node_id"))
        at = as_float(
            row.get("min(at)")
            if "min(at)" in row
            else row.get("min")
            if "min" in row
            else row.get("at")
        )
        if not node_id:
            continue
        awards.append(
            {
                "source": f"task:{node_id}",
                "kind": AWARD_KIND_TASK,
                "node_id": node_id,
                "base_xp": XP_PER_TASK,
                "occurred_at": at,
                "day": local_day(at, utc_offset_secs),
            }
        )
    return awards


def backfill_award_log(
    engine: KnowledgeEngine, now: float, utc_offset_secs: int | None = None
) -> int:
    awards = _habit_awards_from_cozo(engine, utc_offset_secs)
    awards.extend(_task_awards_from_cozo(engine, utc_offset_secs))
    seen_events: set[str] = set()
    for event in _live_events(engine):
        event_id = event["id"]
        if event_id in seen_events:
            continue
        seen_events.add(event_id)
        when = event["ends_at"] if event["ends_at"] is not None else event["starts_at"]
        if when is None or when > now:
            continue
        awards.append(
            {
                "source": f"event:{event_id}",
                "kind": AWARD_KIND_EVENT,
                "node_id": event_id,
                "base_xp": XP_PER_TASK,
                "occurred_at": now if event["repeats"] else when,
                "day": local_day(when, utc_offset_secs),
            }
        )
    return _pay_in_order(engine, awards, utc_offset_secs=utc_offset_secs)


def pending_backfill(engine: KnowledgeEngine) -> bool:
    return engine.one("?[id] := *xp_award_backfill_pending{id}") is not None


def run_pending_award_backfill(
    engine: KnowledgeEngine,
    now: float | None = None,
    utc_offset_secs: int | None = None,
) -> dict[str, Any]:
    when = time.time() if now is None else float(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    with engine.write_lock():
        if not pending_backfill(engine):
            return {"ran": False, "paid": 0, "pending": False}
        paid = backfill_award_log(engine, when, offset)
        engine.run("?[id] := *xp_award_backfill_pending{id} :rm xp_award_backfill_pending { id }")
        return {"ran": True, "paid": paid, "pending": False}


def sweep_cozo(
    engine: KnowledgeEngine,
    now: float | None = None,
    utc_offset_secs: int | None = None,
) -> dict[str, Any]:
    when = time.time() if now is None else float(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    run_pending_award_backfill(engine, when, offset)
    paid = 0
    for award in _habit_awards_from_cozo(engine, offset):
        paid += int(
            record_award(
                engine,
                source=award["source"],
                kind=award["kind"],
                node_id=award.get("node_id"),
                base_xp=int(award["base_xp"]),
                occurred_at=float(award["occurred_at"]),
                day=int(award["day"]),
                utc_offset_secs=offset,
            )["xp"]
        )
    for award in _task_awards_from_cozo(engine, offset):
        paid += int(
            record_award(
                engine,
                source=award["source"],
                kind=award["kind"],
                node_id=award.get("node_id"),
                base_xp=int(award["base_xp"]),
                occurred_at=float(award["occurred_at"]),
                day=int(award["day"]),
                utc_offset_secs=offset,
            )["xp"]
        )
    paid += award_attended_events(engine, when, utc_offset_secs=offset)
    return {"paid": paid, **summary(engine, when, offset)}


def summary(
    engine: KnowledgeEngine,
    now: float | None = None,
    utc_offset_secs: int | None = None,
) -> dict[str, Any]:
    when = time.time() if now is None else float(now)
    offset = local_offset_secs(when) if utc_offset_secs is None else utc_offset_secs
    total = total_xp(engine)
    today = xp_awarded_on_day(engine, local_day(when, offset))
    cap = daily_cap_xp(engine)
    return {
        "enabled": is_gamification_enabled(engine),
        "total_xp": total,
        "today_xp": today,
        "daily_cap_xp": cap,
        "level": level_for_xp(total),
        "pending_backfill": pending_backfill(engine),
        "awards": len(list_awards(engine)),
    }


def seed(engine: KnowledgeEngine, payload: dict[str, Any]) -> dict[str, Any]:
    """Write planner/habit source rows the rest of this pin does not yet persist."""
    kind = str(payload.get("kind") or "")
    with engine.write_lock():
        if kind == "node":
            node_id = str(payload.get("id") or "")
            if not node_id:
                raise JobError("id must be a UUID", 400)
            now = as_float(payload.get("at"), time.time())
            engine.run(
                "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
                "id = to_uuid($id), title = $title, path = $path, created_at = $created, "
                "updated_at = $updated, node_type = $type, supertags = [], links = [] "
                ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
                {
                    "id": node_id,
                    "title": str(payload.get("title") or node_id),
                    "path": f"{node_id}.md",
                    "created": now,
                    "updated": now,
                    "type": str(payload.get("node_type") or "task"),
                },
            )
            return {"ok": True, "id": node_id}
        if kind == "retract_node":
            node_id = str(payload.get("id") or "")
            engine.run(
                "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
                "*node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'}, "
                "id = to_uuid($id), vld = 'RETRACT' "
                ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
                {"id": node_id},
            )
            return {"ok": True, "id": node_id}
        if kind == "habit_log":
            engine.run(
                "?[habit_id, at, period_index, outcome, value] := "
                "habit_id = to_uuid($id), at = $at, period_index = $period, "
                "outcome = $outcome, value = $value "
                ":put habit_log { habit_id, at => period_index, outcome, value }",
                {
                    "id": str(payload.get("habit_id") or ""),
                    "at": as_float(payload.get("at")),
                    "period": _int(payload.get("period_index"), 0),
                    "outcome": str(payload.get("outcome") or "done"),
                    "value": as_float(payload.get("value"), 1.0),
                },
            )
            return {"ok": True}
        if kind == "status":
            engine.run(
                "?[node_id, at, status] := node_id = to_uuid($id), at = $at, status = $status "
                ":put status_event { node_id, at => status }",
                {
                    "id": str(payload.get("id") or ""),
                    "at": as_float(payload.get("at")),
                    "status": str(payload.get("status") or "done"),
                },
            )
            return {"ok": True}
        if kind == "schedule":
            engine.run(
                "?[node_id, starts_at, ends_at, due_at, all_day, tz, location] := "
                "node_id = to_uuid($id), starts_at = $starts, ends_at = $ends, "
                "due_at = null, all_day = false, tz = $tz, location = '' "
                ":put schedule { node_id => starts_at, ends_at, due_at, all_day, tz, location }",
                {
                    "id": str(payload.get("id") or ""),
                    "starts": payload.get("starts_at"),
                    "ends": payload.get("ends_at"),
                    "tz": str(payload.get("tz") or "UTC"),
                },
            )
            return {"ok": True}
        if kind == "recurrence":
            rec_id = str(payload.get("recurrence_id") or payload.get("id") or "")
            engine.run(
                "?[id, node_id, rrule, dtstart, tz, mode] := "
                "id = to_uuid($rid), node_id = to_uuid($id), rrule = $rrule, "
                "dtstart = $dtstart, tz = $tz, mode = $mode "
                ":put recurrence { id => node_id, rrule, dtstart, tz, mode }",
                {
                    "rid": rec_id,
                    "id": str(payload.get("id") or ""),
                    "rrule": str(payload.get("rrule") or "FREQ=DAILY"),
                    "dtstart": as_float(payload.get("dtstart")),
                    "tz": str(payload.get("tz") or "UTC"),
                    "mode": str(payload.get("mode") or "schedule"),
                },
            )
            return {"ok": True}
        if kind == "preference":
            _set_preference(engine, str(payload.get("key") or ""), str(payload.get("value") or ""))
            return {"ok": True}
        if kind == "pending":
            engine.run("?[id] <- [[1]] :put xp_award_backfill_pending { id }")
            return {"ok": True, "pending": True}
        if kind == "clear_habit_log":
            engine.run(
                "?[habit_id, at] := *habit_log{habit_id, at}, habit_id = to_uuid($id) "
                ":rm habit_log { habit_id, at }",
                {"id": str(payload.get("habit_id") or "")},
            )
            return {"ok": True}
    raise JobError(f"unknown xp seed kind {kind}", 400)


def dispatch(engine: KnowledgeEngine, op: str, params: dict[str, Any]) -> Any:
    now = params.get("now")
    offset = params.get("utc_offset_secs")
    now_f = None if now is None else float(now)
    offset_i = None if offset is None else int(offset)
    if op == "summary":
        return summary(engine, now_f, offset_i)
    if op == "awards":
        return list_awards(engine)
    if op == "backfill":
        return run_pending_award_backfill(engine, now_f, offset_i)
    if op == "sweep":
        return sweep_cozo(engine, now_f, offset_i)
    if op == "record":
        return record_award(
            engine,
            source=str(params.get("source") or ""),
            kind=str(params.get("kind") or ""),
            node_id=params.get("node_id") if isinstance(params.get("node_id"), str) else None,
            base_xp=_int(params.get("base_xp"), 0),
            occurred_at=as_float(params.get("occurred_at"), time.time()),
            day=None if params.get("day") is None else _int(params.get("day")),
            utc_offset_secs=offset_i,
        )
    if op == "habit":
        habit_id = str(params.get("habit_id") or "")
        uuid_node = bool(params.get("uuid_node", True))
        return award_habit_done(
            engine,
            habit_id,
            as_float(params.get("at"), time.time()),
            utc_offset_secs=offset_i,
            uuid_node=uuid_node,
        )
    if op == "task":
        return award_task_completed(
            engine,
            str(params.get("id") or ""),
            as_float(params.get("at"), time.time()),
            utc_offset_secs=offset_i,
            require_task=bool(params.get("require_task", True)),
        )
    if op == "events":
        paid = award_attended_events(
            engine,
            as_float(params.get("now"), time.time()),
            utc_offset_secs=offset_i,
        )
        return {"paid": paid}
    if op == "seed":
        data = params.get("data")
        if not isinstance(data, dict):
            raise JobError("data must be an object", 400)
        return seed(engine, data)
    raise JobError(f"unknown xp operation {op}", 400)
