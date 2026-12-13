"""Types for the bounded RFC 5545 recurrence engine."""

from __future__ import annotations

from dataclasses import dataclass, field
from datetime import datetime, timedelta
from enum import Enum
from zoneinfo import ZoneInfo


class RecurrenceError(Exception):
    """``Error::Recurrence``: a rule the engine refuses, or a scan that ran away."""


class Frequency(Enum):
    DAILY = "DAILY"
    WEEKLY = "WEEKLY"
    MONTHLY = "MONTHLY"
    YEARLY = "YEARLY"


class TaskMode(Enum):
    SCHEDULE = "schedule"
    COMPLETION = "completion"


class ExceptionKind(Enum):
    CANCEL = "cancel"
    SKIP = "skip"
    MOVE = "move"


# Python Monday=0 matches chrono ``Weekday::num_days_from_monday``.
WEEKDAYS = ("MO", "TU", "WE", "TH", "FR", "SA", "SU")


@dataclass(frozen=True)
class ByDay:
    ordinal: int | None
    weekday: int  # 0=Mon .. 6=Sun


@dataclass
class Rule:
    frequency: Frequency
    interval: int = 1
    byday: list[ByDay] = field(default_factory=list)
    bymonthday: list[int] = field(default_factory=list)
    bymonth: list[int] = field(default_factory=list)
    count: int | None = None
    until: datetime | None = None  # UTC instant
    until_date: object | None = None  # datetime.date, inclusive in local time
    week_start: int = 0  # 0=Mon


@dataclass
class Series:
    dtstart: datetime
    timezone: ZoneInfo
    rule: Rule
    all_day: bool = False
    mode: TaskMode = TaskMode.SCHEDULE
    duration: timedelta | None = None


@dataclass
class OccurrenceException:
    occurrence_key: str
    kind: ExceptionKind
    starts_at: datetime | None = None
    ends_at: datetime | None = None


@dataclass(frozen=True)
class Occurrence:
    occurrence_key: str
    starts_at: datetime
    ends_at: datetime | None = None
