"""Calendar window: events, blocks, deadlines, and expanded recurrences.

Port of ``planner/calendar.rs``. Occurrences are computed on read.
"""

from __future__ import annotations

from dataclasses import asdict, dataclass
from datetime import UTC, datetime, time, timedelta, timezone
from uuid import UUID, uuid4
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from src.agents.planner.errors import invalid, not_found
from src.agents.planner.store import (
    ExceptionRow,
    KnowledgeStore,
    Node,
    OccurrenceLogRow,
    RecurrenceRow,
    ScheduleRow,
    WorkItemRow,
)
from src.agents.recurrence import (
    ExceptionKind as EngineKind,
)
from src.agents.recurrence import (
    OccurrenceException,
    RecurrenceError,
    Rule,
    Series,
    TaskMode,
    next_due,
    parse_rrule,
    split_series,
)
from src.agents.recurrence import (
    expand as expand_series,
)
from src.agents.recurrence.expand import resolve_local
from src.agents.recurrence.types import WEEKDAYS

MAX_WINDOW_DAYS = 400
EVENT = "event"
OUTCOMES = ("done", "skipped", "missed")
DATE_KEY = "%Y-%m-%d"
TIME_KEY = "%Y-%m-%dT%H:%M:%S"


@dataclass
class Schedule:
    starts_at: float | None = None
    ends_at: float | None = None
    due_at: float | None = None
    all_day: bool = False
    tz: str = "UTC"

    def as_dict(self) -> dict:
        return asdict(self)


def schedule_from_json(value: object) -> Schedule:
    if not isinstance(value, dict):
        raise invalid("schedule must be an object")
    return Schedule(
        starts_at=_opt_float(value.get("starts_at"), "starts_at"),
        ends_at=_opt_float(value.get("ends_at"), "ends_at"),
        due_at=_opt_float(value.get("due_at"), "due_at"),
        all_day=bool(value.get("all_day") or False),
        tz=str(value.get("tz") or "UTC"),
    )


def _opt_float(value: object, label: str) -> float | None:
    if value is None:
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise invalid(f"{label} must be a number or null")
    return float(value)


def _zone(name: str) -> ZoneInfo:
    try:
        return ZoneInfo(name)
    except (ZoneInfoNotFoundError, KeyError) as exc:
        raise invalid(f"unknown time zone `{name}`") from exc


def _instant(seconds: float) -> datetime:
    try:
        return datetime.fromtimestamp(seconds, timezone.utc)
    except (OverflowError, OSError, ValueError) as exc:
        raise invalid(f"time `{seconds}` is out of range") from exc


def _seconds(instant: datetime) -> float:
    return instant.timestamp()


def _duration_ms(start: float, end: float) -> timedelta:
    return timedelta(milliseconds=int((end - start) * 1e3))


def validate(schedule: Schedule) -> None:
    times = [t for t in (schedule.starts_at, schedule.ends_at, schedule.due_at) if t is not None]
    if any(not _finite(t) for t in times):
        raise invalid("schedule times must be finite")
    if (
        schedule.starts_at is not None
        and schedule.ends_at is not None
        and schedule.ends_at < schedule.starts_at
    ):
        raise invalid("schedule ends before it starts")
    if schedule.ends_at is not None and schedule.starts_at is None:
        raise invalid("schedule has an end but no start")
    _zone(schedule.tz)


def _finite(value: float) -> bool:
    return value == value and value not in (float("inf"), float("-inf"))


def require_start(schedule: Schedule) -> None:
    if schedule.starts_at is None:
        raise invalid("an event needs a start")


def require_event(store: KnowledgeStore, item_id: UUID) -> None:
    node = store.live_node(item_id)
    if node is None or node.node_type != EVENT:
        raise not_found(f"event `{item_id}`")


def create_event(store: KnowledgeStore, title: str, schedule: Schedule, now: float) -> UUID:
    title = title.strip()
    if not title:
        raise invalid("title is empty")
    require_start(schedule)
    validate(schedule)
    nid = uuid4()
    store.put_node(
        Node(
            id=nid,
            title=title,
            node_type=EVENT,
            created_at=now,
            updated_at=now,
            supertags=["Event"],
        )
    )
    write_schedule(store, nid, schedule, "")
    return nid


def set_event_schedule(store: KnowledgeStore, item_id: UUID, schedule: Schedule) -> None:
    require_event(store, item_id)
    require_start(schedule)
    put_schedule_locked(store, item_id, schedule, _location(store, item_id))


def rename_event(store: KnowledgeStore, item_id: UUID, title: str, now: float) -> None:
    title = title.strip()
    if not title:
        raise invalid("title is empty")
    require_event(store, item_id)
    node = store.live_node(item_id)
    assert node is not None
    node.title = title
    node.updated_at = now
    node.versions += 1


def delete_event(store: KnowledgeStore, item_id: UUID) -> None:
    require_event(store, item_id)
    put_schedule_locked(store, item_id, None, _location(store, item_id))
    store.retract_node(item_id)


def _location(store: KnowledgeStore, item_id: UUID) -> str:
    row = store.live_schedule(item_id)
    return "" if row is None else row.location


def put_schedule_locked(
    store: KnowledgeStore, item_id: UUID, schedule: Schedule | None, location: str
) -> None:
    if schedule is not None:
        validate(schedule)
    write_schedule(store, item_id, schedule, location)


def write_schedule(
    store: KnowledgeStore, item_id: UUID, schedule: Schedule | None, location: str
) -> None:
    before = _current_schedule(store, item_id)
    if schedule is not None:
        store.put_schedule(
            ScheduleRow(
                node_id=item_id,
                starts_at=schedule.starts_at,
                ends_at=schedule.ends_at,
                due_at=schedule.due_at,
                all_day=schedule.all_day,
                tz=schedule.tz,
                location=location,
            )
        )
    else:
        store.retract_schedule(item_id)
    old_anchor = _anchor(before) if before else None
    new_anchor = None if schedule is None else _anchor(schedule)
    if new_anchor is None:
        store.remove_recurrence_for(item_id)
    elif old_anchor is not None:
        delta = new_anchor - old_anchor
        for row in store.recurrences_for(item_id):
            row.dtstart += delta
            row.tz = schedule.tz  # type: ignore[union-attr]


def _anchor(schedule: Schedule) -> float | None:
    if schedule.starts_at is not None:
        return schedule.starts_at
    return schedule.due_at


def _current_schedule(store: KnowledgeStore, item_id: UUID) -> Schedule | None:
    row = store.live_schedule(item_id)
    if row is None:
        return None
    return Schedule(row.starts_at, row.ends_at, row.due_at, row.all_day, row.tz)


def set_recurrence(store: KnowledgeStore, node_id: UUID, rrule: str, mode: str) -> UUID:
    schedule = _current_schedule(store, node_id)
    dtstart = None if schedule is None else _anchor(schedule)
    if schedule is None or dtstart is None:
        raise invalid("schedule the item before making it repeat")
    series = _series(rrule, dtstart, schedule, mode)
    if mode == "schedule":
        try:
            expand_series(series, series.dtstart, series.dtstart + timedelta(days=1), [])
        except RecurrenceError as exc:
            raise invalid(str(exc)) from exc
    store.remove_recurrence_for(node_id)
    rid = uuid4()
    store.recurrences[rid] = RecurrenceRow(
        id=rid, node_id=node_id, rrule=rrule, dtstart=dtstart, tz=schedule.tz, mode=mode
    )
    return rid


def clear_recurrence(store: KnowledgeStore, node_id: UUID) -> None:
    store.remove_recurrence_for(node_id)


def set_exception(
    store: KnowledgeStore,
    recurrence_id: UUID,
    occurrence_key: str,
    kind: str,
    starts_at: float | None,
    ends_at: float | None,
) -> None:
    _require_recurrence(store, recurrence_id)
    _check_key(occurrence_key)
    if kind == "moved":
        if starts_at is None:
            raise invalid("a moved occurrence needs a new start")
        if ends_at is not None and ends_at < starts_at:
            raise invalid("occurrence ends before it starts")
    elif kind in ("cancelled", "skipped"):
        starts_at = ends_at = None
    else:
        raise invalid(f"unknown exception kind `{kind}`")
    store.exceptions[(recurrence_id, occurrence_key)] = ExceptionRow(
        recurrence_id, occurrence_key, kind, starts_at, ends_at
    )


def clear_exception(store: KnowledgeStore, recurrence_id: UUID, occurrence_key: str) -> None:
    store.exceptions.pop((recurrence_id, occurrence_key), None)


def log_occurrence(
    store: KnowledgeStore, recurrence_id: UUID, occurrence_key: str, outcome: str, at: float
) -> None:
    if outcome not in OUTCOMES:
        raise invalid(f"unknown outcome `{outcome}`")
    _require_recurrence(store, recurrence_id)
    _check_key(occurrence_key)
    store.occurrence_logs[(recurrence_id, occurrence_key)] = OccurrenceLogRow(
        recurrence_id, occurrence_key, outcome, at
    )


def _require_recurrence(store: KnowledgeStore, rid: UUID) -> RecurrenceRow:
    row = store.recurrences.get(rid)
    if row is None:
        raise not_found(f"recurrence `{rid}`")
    return row


def _check_key(key: str) -> None:
    for fmt in (DATE_KEY, TIME_KEY):
        try:
            datetime.strptime(key, fmt)
            return
        except ValueError:
            continue
    raise invalid(f"`{key}` is not an occurrence key")


def _key(instant: datetime, zone: ZoneInfo, all_day: bool) -> str:
    local = instant.astimezone(zone).replace(tzinfo=None)
    return local.strftime(DATE_KEY if all_day else TIME_KEY)


def _series(rrule: str, dtstart: float, schedule: Schedule, mode: str) -> Series:
    timezone_ = _zone(schedule.tz)
    start = _instant(dtstart)
    if schedule.all_day:
        midnight = datetime.combine(start.astimezone(timezone_).date(), time.min)
        start = resolve_local(timezone_, midnight)
    duration = None
    if schedule.starts_at is not None and schedule.ends_at is not None:
        duration = _duration_ms(schedule.starts_at, schedule.ends_at)
    try:
        rule = parse_rrule(rrule)
    except RecurrenceError as exc:
        raise invalid(str(exc)) from exc
    return Series(
        dtstart=start,
        timezone=timezone_,
        rule=rule,
        all_day=schedule.all_day,
        mode=TaskMode.COMPLETION if mode == "completion" else TaskMode.SCHEDULE,
        duration=duration,
    )


def _engine_kind(kind: str) -> EngineKind | None:
    return {
        "cancelled": EngineKind.CANCEL,
        "skipped": EngineKind.SKIP,
        "moved": EngineKind.MOVE,
    }.get(kind)


def window(store: KnowledgeStore, from_: float, to: float) -> list[dict]:
    if to <= from_:
        raise invalid("calendar window ends before it starts")
    if to - from_ > MAX_WINDOW_DAYS * 86_400:
        raise invalid(f"calendar window is longer than {MAX_WINDOW_DAYS} days")
    repeats = _load_repeats(store)
    entries: list[dict] = []
    for item in _load_scheduled(store):
        if item["status"] == "dropped":
            continue
        item_repeats = repeats.pop(item["id"], [])
        schedule = item["schedule"]
        anchored_on_start = schedule.starts_at is not None
        if not item_repeats or not anchored_on_start:
            if schedule.starts_at is not None:
                _push(entries, item, "block", schedule.starts_at, schedule.ends_at, None)
        if not item_repeats or anchored_on_start:
            if schedule.due_at is not None:
                _push(entries, item, "deadline", schedule.due_at, None, None)
        kind = "block" if anchored_on_start else "deadline"
        for repeat in item_repeats:
            for occurrence, outcome in _occurrences(repeat, schedule, from_, to):
                _push(
                    entries,
                    item,
                    kind,
                    _seconds(occurrence.starts_at),
                    None if occurrence.ends_at is None else _seconds(occurrence.ends_at),
                    (repeat["id"], occurrence.occurrence_key, outcome),
                )
    entries = [e for e in entries if _overlaps(e, from_, to)]
    entries.sort(key=lambda e: (e["starts_at"], e["title"], e["node_id"]))
    return entries


def _overlaps(entry: dict, from_: float, to: float) -> bool:
    end = entry.get("ends_at")
    if end is not None and end > entry["starts_at"]:
        return entry["starts_at"] < to and end > from_
    return from_ <= entry["starts_at"] < to


def _push(
    entries: list[dict],
    item: dict,
    kind: str,
    starts_at: float,
    ends_at: float | None,
    occurrence: tuple[UUID, str, str | None] | None,
) -> None:
    rec_id, key, outcome = (None, None, None) if occurrence is None else occurrence
    entries.append(
        {
            "node_id": str(item["id"]),
            "title": item["title"],
            "node_type": item["node_type"],
            "kind": kind,
            "starts_at": starts_at,
            "ends_at": ends_at if kind == "block" else None,
            "all_day": item["schedule"].all_day,
            "tz": item["schedule"].tz,
            "status": item["status"],
            "recurrence_id": None if rec_id is None else str(rec_id),
            "occurrence_key": key,
            "outcome": outcome,
        }
    )


def _occurrences(repeat: dict, schedule: Schedule, from_: float, to: float):
    series = _series(repeat["rrule"], repeat["dtstart"], schedule, repeat["mode"])
    if repeat["mode"] == "schedule":
        reach = series.duration or timedelta(0)
        longest_move = timedelta(0)
        for exc in repeat["exceptions"]:
            if exc.starts_at is not None and exc.ends_at is not None:
                longest_move = max(longest_move, exc.ends_at - exc.starts_at)
        try:
            found = expand_series(
                series,
                _instant(from_) - max(reach, longest_move),
                _instant(to),
                repeat["exceptions"],
            )
        except RecurrenceError as exc:
            raise invalid(str(exc)) from exc
    else:
        last = None if repeat["last_done"] is None else _instant(repeat["last_done"])
        try:
            due = next_due(series, last)
        except RecurrenceError as exc:
            raise invalid(str(exc)) from exc
        from src.agents.recurrence.types import Occurrence

        found = [
            Occurrence(
                occurrence_key=_key(due, series.timezone, series.all_day),
                starts_at=due,
                ends_at=None if series.duration is None else due + series.duration,
            )
        ]
    out = []
    for occurrence in found:
        out.append((occurrence, repeat["outcomes"].get(occurrence.occurrence_key)))
    return out


def _load_scheduled(store: KnowledgeStore) -> list[dict]:
    items = []
    for node_id, row in store.schedules.items():
        if not row.live:
            continue
        node = store.live_node(node_id)
        if node is None:
            continue
        status = store.current_status(node_id)
        items.append(
            {
                "id": node_id,
                "title": node.title,
                "node_type": node.node_type,
                "schedule": Schedule(row.starts_at, row.ends_at, row.due_at, row.all_day, row.tz),
                "status": status,
            }
        )
    return items


def _load_repeats(store: KnowledgeStore) -> dict[UUID, list[dict]]:
    by_id: dict[UUID, dict] = {}
    owner: dict[UUID, UUID] = {}
    for row in store.recurrences.values():
        owner[row.id] = row.node_id
        by_id[row.id] = {
            "id": row.id,
            "rrule": row.rrule,
            "dtstart": row.dtstart,
            "mode": row.mode,
            "exceptions": [],
            "outcomes": {},
            "last_done": None,
        }
    for exc in store.exceptions.values():
        target = by_id.get(exc.recurrence_id)
        if target is None:
            continue
        kind = _engine_kind(exc.kind)
        if kind is None:
            continue
        target["exceptions"].append(
            OccurrenceException(
                occurrence_key=exc.occurrence_key,
                kind=kind,
                starts_at=None if exc.starts_at is None else _instant(exc.starts_at),
                ends_at=None if exc.ends_at is None else _instant(exc.ends_at),
            )
        )
    for log in store.occurrence_logs.values():
        target = by_id.get(log.recurrence_id)
        if target is None:
            continue
        if log.outcome == "done":
            prev = target["last_done"]
            target["last_done"] = log.at if prev is None else max(prev, log.at)
        target["outcomes"][log.occurrence_key] = log.outcome
    by_node: dict[UUID, list[dict]] = {}
    for rid, repeat in by_id.items():
        by_node.setdefault(owner[rid], []).append(repeat)
    return by_node


def format_rrule(rule: Rule) -> str:
    """Serialize a parsed rule. COUNT and UNTIL stay mutually exclusive."""
    parts = [f"FREQ={rule.frequency.value}"]
    if rule.interval != 1:
        parts.append(f"INTERVAL={rule.interval}")
    if rule.byday:
        tokens = []
        for item in rule.byday:
            prefix = "" if item.ordinal is None else str(item.ordinal)
            tokens.append(f"{prefix}{WEEKDAYS[item.weekday]}")
        parts.append("BYDAY=" + ",".join(tokens))
    if rule.bymonthday:
        parts.append("BYMONTHDAY=" + ",".join(str(n) for n in rule.bymonthday))
    if rule.bymonth:
        parts.append("BYMONTH=" + ",".join(str(n) for n in rule.bymonth))
    if rule.until is not None:
        stamp = rule.until.astimezone(UTC).strftime("%Y%m%dT%H%M%SZ")
        parts.append(f"UNTIL={stamp}")
    elif rule.until_date is not None:
        parts.append("UNTIL=" + rule.until_date.strftime("%Y%m%d"))
    elif rule.count is not None:
        parts.append(f"COUNT={rule.count}")
    if rule.week_start != 0:
        parts.append(f"WKST={WEEKDAYS[rule.week_start]}")
    return ";".join(parts)


def export_records(store: KnowledgeStore) -> list[dict]:
    """Unexpanded calendar rows for local ICS interchange."""
    repeats = _load_repeats(store)
    records = []
    for item in _load_scheduled(store):
        if item["status"] == "dropped":
            continue
        records.append(
            {
                "id": item["id"],
                "title": item["title"],
                "node_type": item["node_type"],
                "schedule": item["schedule"],
                "repeats": [
                    {
                        "rrule": row["rrule"],
                        "mode": row["mode"],
                        "exceptions": [
                            {
                                "occurrence_key": exc.occurrence_key,
                                "kind": {
                                    EngineKind.CANCEL: "cancelled",
                                    EngineKind.SKIP: "skipped",
                                    EngineKind.MOVE: "moved",
                                }[exc.kind],
                                "starts_at": None
                                if exc.starts_at is None
                                else _seconds(exc.starts_at),
                                "ends_at": None if exc.ends_at is None else _seconds(exc.ends_at),
                            }
                            for exc in row["exceptions"]
                        ],
                    }
                    for row in repeats.get(item["id"], [])
                ],
            }
        )
    return records


def _clone_split_node(store: KnowledgeStore, node: Node, schedule: Schedule, now: float) -> UUID:
    """Copy the original item kind and schedule onto the new half of a split."""
    if node.node_type == EVENT:
        return create_event(store, node.title, schedule, now)
    nid = uuid4()
    store.put_node(
        Node(
            id=nid,
            title=node.title,
            node_type=node.node_type,
            created_at=now,
            updated_at=now,
            path=node.path,
            supertags=list(node.supertags),
        )
    )
    old_item = store.work_items.get(node.id)
    if old_item is not None:
        store.put_work_item(WorkItemRow(node_id=nid, priority=old_item.priority))
        store.set_status(nid, "todo", now)
    write_schedule(store, nid, schedule, _location(store, node.id))
    return nid


def split_recurrence(
    store: KnowledgeStore, recurrence_id: UUID, occurrence_key: str, now: float
) -> dict:
    """Split a stored schedule series at an occurrence, keeping COUNT on the new half."""
    row = _require_recurrence(store, recurrence_id)
    if row.mode != "schedule":
        raise invalid("only Schedule series can be split")
    schedule = _current_schedule(store, row.node_id)
    if schedule is None:
        raise invalid("schedule the item before splitting")
    node = store.live_node(row.node_id)
    if node is None:
        raise not_found(f"event `{row.node_id}`")
    series = _series(row.rrule, row.dtstart, schedule, row.mode)
    try:
        old, new = split_series(series, occurrence_key)
    except RecurrenceError as exc:
        raise invalid(str(exc)) from exc
    old_rule = old.rule
    if old_rule.count is not None and (
        old_rule.until is not None or old_rule.until_date is not None
    ):
        old_rule.count = None
    row.rrule = format_rrule(old_rule)
    anchor = _anchor(schedule)
    if anchor is None:
        raise invalid("schedule the item before splitting")
    delta = _seconds(new.dtstart) - anchor
    new_schedule = Schedule(
        None if schedule.starts_at is None else schedule.starts_at + delta,
        None if schedule.ends_at is None else schedule.ends_at + delta,
        None if schedule.due_at is None else schedule.due_at + delta,
        schedule.all_day,
        schedule.tz,
    )
    new_id = _clone_split_node(store, node, new_schedule, now)
    new_rid = set_recurrence(store, new_id, format_rrule(new.rule), "schedule")
    for key, exc in list(store.exceptions.items()):
        if key[0] != recurrence_id or exc.occurrence_key < occurrence_key:
            continue
        store.exceptions.pop(key)
        store.exceptions[(new_rid, exc.occurrence_key)] = ExceptionRow(
            new_rid, exc.occurrence_key, exc.kind, exc.starts_at, exc.ends_at
        )
    for key, log in list(store.occurrence_logs.items()):
        if key[0] != recurrence_id or log.occurrence_key < occurrence_key:
            continue
        store.occurrence_logs.pop(key)
        store.occurrence_logs[(new_rid, log.occurrence_key)] = OccurrenceLogRow(
            new_rid, log.occurrence_key, log.outcome, log.at
        )
    return {
        "old_id": str(row.node_id),
        "new_id": str(new_id),
        "old_recurrence_id": str(recurrence_id),
        "new_recurrence_id": str(new_rid),
        "old_rrule": row.rrule,
        "new_rrule": format_rrule(new.rule),
        "occurrence_key": occurrence_key,
    }
