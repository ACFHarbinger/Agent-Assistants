"""Planner reminders. Port of Second-Mind ``planner/reminders.rs`` and ``commands/reminders.rs``.

The calendar window is the source of what happens and when; delivery records stop a
second notification after a restart. No clock in the engine: the caller passes ``now``.

Cozo and the planner calendar live in other lanes. This module takes ``CalendarEntry``
values. ``scheduled_entries`` is the Agent-Assistants default source (hub scheduled
goals). A later planner lane can pass extra entries through the same interface.
"""

from __future__ import annotations

import math
import uuid
from collections.abc import Callable, Iterable
from dataclasses import dataclass, field
from datetime import UTC, datetime
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from src.agents.store.errors import StoreError, invalid, not_found

ENABLED_KEY = "reminders.enabled"
INTENSITY_KEY = "reminders.intensity"
ACTIVE_SINCE_KEY = "reminders.active_since"
FILE_NAME = "reminders.json"

MINUTE = 60.0
LOOKBACK = 7.0 * 86_400.0
LATE_AFTER = 15.0 * MINUTE
HORIZON = 7.0 * 86_400.0
MAX_OFFSET_MIN = 28 * 24 * 60
SUMMARY_TITLES = 3
ANCHORS = ("start", "due")
INTENSITIES = ("low", "normal", "high")


@dataclass
class CalendarEntry:
    """One occurrence the reminder engine can fire against (planner-lane interface)."""

    node_id: str
    title: str
    kind: str  # "block" (start) or "deadline" (due)
    starts_at: float
    tz: str = "UTC"
    all_day: bool = False
    occurrence_key: str | None = None
    outcome: str | None = None
    status: str | None = None


@dataclass
class Reminder:
    id: str
    node_id: str
    anchor: str
    offset_min: int

    def as_dict(self) -> dict:
        return {
            "id": self.id,
            "node_id": self.node_id,
            "anchor": self.anchor,
            "offset_min": self.offset_min,
        }


@dataclass
class Settings:
    enabled: bool
    intensity: str

    def as_dict(self) -> dict:
        return {"enabled": self.enabled, "intensity": self.intensity}


@dataclass
class Notice:
    title: str
    body: str

    def as_dict(self) -> dict:
        return {"title": self.title, "body": self.body}


@dataclass
class Upcoming:
    title: str
    fire_at: float
    detail: str

    def as_dict(self) -> dict:
        return {"title": self.title, "fire_at": self.fire_at, "detail": self.detail}


@dataclass
class Plan:
    notices: list[Notice] = field(default_factory=list)
    deliveries: list[tuple[str, str]] = field(default_factory=list)
    batches: list[list[tuple[str, str]]] = field(default_factory=list)


@dataclass
class _Fire:
    reminder_id: str
    key: str
    title: str
    anchor: str
    at: float
    fire_at: float
    tz: str


@dataclass
class State:
    enabled: bool = False
    intensity: str = "normal"
    active_since: float | None = None
    items: list[Reminder] = field(default_factory=list)
    deliveries: set[tuple[str, str]] = field(default_factory=set)
    autostart: bool = False
    last_checked_at: float | None = None
    last_error: str | None = None

    def settings(self) -> Settings:
        return Settings(enabled=self.enabled, intensity=self.intensity)


def default_leads(intensity: str, anchor: str) -> tuple[int, ...]:
    if intensity == "low":
        return (0,)
    if intensity == "high":
        return (15, 0) if anchor == "start" else (60, 0)
    return (15,) if anchor == "start" else (60,)


def _anchor_of(kind: str) -> str:
    return "due" if kind == "deadline" else "start"


def default_id(node_id: str, anchor: str, offset_min: int) -> str:
    try:
        ns = uuid.UUID(node_id)
    except ValueError:
        ns = uuid.uuid5(uuid.NAMESPACE_URL, node_id)
    return str(uuid.uuid5(ns, f"{anchor}:{offset_min}"))


def delivery_key(entry: CalendarEntry) -> str:
    if entry.occurrence_key:
        return entry.occurrence_key
    return f"at:{int(entry.starts_at)}"


def set_enabled(state: State, enabled: bool, now: float) -> None:
    if not _finite(now):
        raise invalid("time must be finite")
    was = state.enabled
    since = state.active_since
    state.enabled = enabled
    if enabled and was and since is not None:
        return
    state.active_since = now if enabled else None


def add(
    state: State,
    node_id: str,
    anchor: str,
    offset_min: int,
    *,
    known: Callable[[str], bool] | None = None,
) -> str:
    if anchor not in ANCHORS:
        raise invalid(f"unknown reminder anchor `{anchor}`")
    if not 0 <= offset_min <= MAX_OFFSET_MIN:
        raise invalid(f"a reminder is 0 to {MAX_OFFSET_MIN} minutes before its time")
    if known is not None and not known(node_id):
        raise not_found(f"item {node_id}")
    for reminder in list_reminders(state, node_id):
        if reminder.anchor == anchor and reminder.offset_min == offset_min:
            return reminder.id
    reminder = Reminder(
        id=str(uuid.uuid4()), node_id=node_id, anchor=anchor, offset_min=offset_min
    )
    state.items.append(reminder)
    return reminder.id


def list_reminders(state: State, node_id: str) -> list[Reminder]:
    found = [r for r in state.items if r.node_id == node_id]
    found.sort(key=lambda r: (r.anchor, -r.offset_min))
    return found


def remove(state: State, reminder_id: str) -> None:
    kept = [r for r in state.items if r.id != reminder_id]
    if len(kept) == len(state.items):
        raise not_found(reminder_id)
    state.deliveries = {d for d in state.deliveries if d[0] != reminder_id}
    state.items = kept


def _fires(
    state: State,
    entries: Iterable[CalendarEntry],
    intensity: str,
    after: float,
    through: float,
) -> list[_Fire]:
    if through <= after:
        return []
    own: dict[str, list[Reminder]] = {}
    for reminder in state.items:
        own.setdefault(reminder.node_id, []).append(reminder)
    reach = MAX_OFFSET_MIN * MINUTE
    found: list[_Fire] = []
    for entry in entries:
        if entry.starts_at > through + reach + 1.0:
            continue
        if entry.outcome is not None or (entry.status or "") in ("done", "dropped", "completed", "cancelled", "failed"):
            continue
        anchor = _anchor_of(entry.kind)
        key = delivery_key(entry)
        if entry.node_id in own:
            leads = [
                (r.id, r.offset_min) for r in own[entry.node_id] if r.anchor == anchor
            ]
        elif entry.all_day and anchor == "start":
            leads = []
        else:
            leads = [
                (default_id(entry.node_id, anchor, offset), offset)
                for offset in default_leads(intensity, anchor)
            ]
        leads.sort(key=lambda item: -item[1])
        for reminder_id, offset_min in leads:
            fire_at = entry.starts_at - offset_min * MINUTE
            if fire_at <= after or fire_at > through:
                continue
            if (reminder_id, key) in state.deliveries:
                continue
            found.append(
                _Fire(
                    reminder_id=reminder_id,
                    key=key,
                    title=entry.title,
                    anchor=anchor,
                    at=entry.starts_at,
                    fire_at=fire_at,
                    tz=entry.tz,
                )
            )
    found.sort(key=lambda f: (f.fire_at, f.title))
    return found


def _clock(at: float, tz: str) -> str:
    try:
        zone = ZoneInfo(tz)
    except (ZoneInfoNotFoundError, Exception):  # noqa: BLE001
        zone = UTC
    instant = datetime.fromtimestamp(int(at), tz=UTC).astimezone(zone)
    return instant.strftime("%H:%M")


def _notice(fire: _Fire, now: float) -> Notice:
    time_text = _clock(fire.at, fire.tz)
    ahead = fire.at - now
    if fire.anchor == "start":
        if ahead > MINUTE:
            body = f"Starts at {time_text}"
        elif ahead > -MINUTE:
            body = "Starts now"
        else:
            body = f"Started at {time_text}"
    else:
        if ahead > MINUTE:
            body = f"Due at {time_text}"
        elif ahead > -MINUTE:
            body = "Due now"
        else:
            body = f"Was due at {time_text}"
    return Notice(title=fire.title, body=body)


def _summary(missed: list[_Fire]) -> Notice:
    titles: list[str] = []
    for fire in missed:
        if fire.title not in titles:
            titles.append(fire.title)
    body = ", ".join(titles[:SUMMARY_TITLES])
    if len(titles) > SUMMARY_TITLES:
        body += f" and {len(titles) - SUMMARY_TITLES} more"
    return Notice(
        title=f"{len(missed)} reminders passed while the app was away",
        body=body,
    )


def _finite(now: float) -> bool:
    return math.isfinite(now)


def _active_since(state: State, enabled: bool, now: float) -> float | None:
    stored = state.active_since
    if enabled:
        if stored is not None:
            return stored
        state.active_since = now
        return now
    if stored is not None:
        state.active_since = None
    return None


def tick(state: State, entries: Iterable[CalendarEntry], now: float) -> Plan:
    if not _finite(now):
        raise invalid("time must be finite")
    settings = state.settings()
    since = _active_since(state, settings.enabled, now)
    if since is None:
        return Plan()
    due = _fires(state, entries, settings.intensity, max(since, now - LOOKBACK), now)
    missed = [f for f in due if now - f.fire_at > LATE_AFTER]
    current = [f for f in due if now - f.fire_at <= LATE_AFTER]
    plan = Plan()

    def keys(fires: list[_Fire]) -> list[tuple[str, str]]:
        return [(f.reminder_id, f.key) for f in fires]

    if len(missed) > 1:
        plan.notices.append(_summary(missed))
        plan.batches.append(keys(missed))
    else:
        for fire in missed:
            plan.notices.append(_notice(fire, now))
            plan.batches.append(keys([fire]))
    for fire in current:
        plan.notices.append(_notice(fire, now))
        plan.batches.append(keys([fire]))
    plan.deliveries = [item for batch in plan.batches for item in batch]
    return plan


def record(state: State, plan: Plan, now: float) -> None:
    for reminder_id, key in plan.deliveries:
        state.deliveries.add((reminder_id, key))
    if plan.deliveries:
        state.last_checked_at = now


def deliver(
    state: State,
    entries: Iterable[CalendarEntry],
    now: float,
    show: Callable[[Notice], None],
) -> int:
    entries = list(entries)
    plan = tick(state, entries, now)
    shown = 0
    for notice, deliveries in zip(plan.notices, plan.batches):
        if not state.enabled:
            break
        try:
            show(notice)
        except Exception as exc:
            raise StoreError("invalid", str(exc)) from exc
        record(state, Plan(deliveries=list(deliveries)), now)
        shown += 1
    return shown


def next_upcoming(
    state: State, entries: Iterable[CalendarEntry], now: float
) -> Upcoming | None:
    if not state.enabled:
        return None
    found = _fires(state, entries, state.intensity, now, now + HORIZON)
    if not found:
        return None
    fire = found[0]
    return Upcoming(title=fire.title, fire_at=fire.fire_at, detail=_notice(fire, now).body)

