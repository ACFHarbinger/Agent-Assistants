"""Habit day in Europe/Lisbon. The day starts at 04:00 local time."""

from __future__ import annotations

from datetime import date, datetime, timedelta
from zoneinfo import ZoneInfo

TIMEZONE = "Europe/Lisbon"
DAY_START_HOUR = 4
DAY_START_MIN = DAY_START_HOUR * 60
TZ = ZoneInfo(TIMEZONE)


def local_now(now: float) -> datetime:
    return datetime.fromtimestamp(now, TZ)


def habit_day(now: float) -> date:
    """Calendar date of the habit day that contains ``now``."""
    shifted = local_now(now) - timedelta(minutes=DAY_START_MIN)
    return shifted.date()


def habit_day_iso(now: float) -> str:
    return habit_day(now).isoformat()


def habit_day_bounds(day: date) -> tuple[float, float]:
    start = datetime(day.year, day.month, day.day, DAY_START_HOUR, 0, tzinfo=TZ)
    end = start + timedelta(days=1)
    return start.timestamp(), end.timestamp()


def habit_day_bounds_at(now: float) -> tuple[float, float]:
    return habit_day_bounds(habit_day(now))


def habit_week_start(now: float) -> date:
    """Sunday of the habit week that contains ``now``."""
    day = habit_day(now)
    return day - timedelta(days=(day.weekday() + 1) % 7)


def habit_week_days(now: float) -> list[date]:
    start = habit_week_start(now)
    return [start + timedelta(days=offset) for offset in range(7)]
