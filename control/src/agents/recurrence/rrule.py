"""RRULE parser for the deliberately bounded RFC 5545 subset."""

from __future__ import annotations

from datetime import datetime, timezone

from src.agents.recurrence.types import WEEKDAYS, ByDay, Frequency, RecurrenceError, Rule


def _err(message: str) -> RecurrenceError:
    return RecurrenceError(message)


def parse_weekday(value: str) -> int | None:
    try:
        return WEEKDAYS.index(value)
    except ValueError:
        return None


def parse_rrule(input: str) -> Rule:
    """Parses strict uppercase RRULE parts; UNTIL is date-only or UTC date-time."""
    if any(c.isascii() and c.islower() for c in input):
        raise _err("RRULE input must use uppercase RFC values")
    body = input[6:] if input.startswith("RRULE:") else input
    freq = None
    interval = 1
    byday: list[ByDay] = []
    bymonthday: list[int] = []
    bymonth: list[int] = []
    count = None
    until = None
    until_date = None
    week_start = 0
    seen: set[str] = set()
    for part in body.split(";"):
        if "=" not in part:
            raise _err(f"invalid RRULE part: {part}")
        key, value = part.split("=", 1)
        if key in seen:
            raise _err(f"duplicate RRULE part: {key}")
        seen.add(key)
        if value == "":
            raise _err(f"empty value for RRULE part: {key}")
        if key == "FREQ":
            try:
                freq = Frequency(value)
            except ValueError:
                raise _err(f"unsupported FREQ value: {value}") from None
        elif key == "INTERVAL":
            try:
                interval = int(value)
            except ValueError:
                raise _err("invalid INTERVAL") from None
            if interval == 0:
                raise _err("INTERVAL must be positive")
            if interval < 0:
                raise _err("invalid INTERVAL")
        elif key == "BYDAY":
            for item in value.split(","):
                if not item.isascii():
                    raise _err("BYDAY values must be ASCII weekday tokens")
                split = max(len(item) - 2, 0)
                if split > 0:
                    try:
                        ordinal: int | None = int(item[:split])
                    except ValueError:
                        raise _err("invalid BYDAY ordinal") from None
                else:
                    ordinal = None
                weekday = parse_weekday(item[split:])
                if weekday is None:
                    raise _err(f"unsupported BYDAY value: {item}")
                if ordinal == 0 or (ordinal is not None and not (-53 <= ordinal <= 53)):
                    raise _err("BYDAY ordinal is out of range")
                byday.append(ByDay(ordinal, weekday))
        elif key == "BYMONTHDAY":
            for item in value.split(","):
                try:
                    n = int(item)
                except ValueError:
                    raise _err("invalid BYMONTHDAY") from None
                if n == 0 or not (-31 <= n <= 31):
                    raise _err("invalid BYMONTHDAY value")
                bymonthday.append(n)
        elif key == "BYMONTH":
            for item in value.split(","):
                try:
                    n = int(item)
                except ValueError:
                    raise _err("invalid BYMONTH") from None
                if not (1 <= n <= 12):
                    raise _err("invalid BYMONTH value")
                bymonth.append(n)
        elif key == "COUNT":
            try:
                n = int(value)
            except ValueError:
                raise _err("invalid COUNT") from None
            if n == 0:
                raise _err("COUNT must be positive")
            if n < 0:
                raise _err("invalid COUNT")
            count = n
        elif key == "UNTIL":
            if len(value) == 8 and value.isdigit():
                try:
                    until_date = datetime.strptime(value, "%Y%m%d").date()
                except ValueError:
                    raise _err("UNTIL must be YYYYMMDD or YYYYMMDDTHHMMSSZ") from None
            elif len(value) == 16 and value.endswith("Z"):
                try:
                    until = datetime.strptime(value, "%Y%m%dT%H%M%SZ").replace(tzinfo=timezone.utc)
                except ValueError:
                    raise _err("UNTIL must be YYYYMMDD or YYYYMMDDTHHMMSSZ") from None
            else:
                raise _err("UNTIL must be YYYYMMDD or YYYYMMDDTHHMMSSZ")
        elif key == "WKST":
            week_start = parse_weekday(value)
            if week_start is None:
                raise _err(f"unsupported WKST value: {value}")
        else:
            raise _err(f"unsupported RRULE part: {key}")
    if freq is None:
        raise _err("missing FREQ")
    if count is not None and (until is not None or until_date is not None):
        raise _err("COUNT and UNTIL cannot be combined (RFC 5545)")
    if any(d.ordinal is not None for d in byday) and freq not in (Frequency.MONTHLY, Frequency.YEARLY):
        raise _err("ordinal BYDAY is only supported for MONTHLY or YEARLY")
    if freq == Frequency.YEARLY and any(d.ordinal is not None for d in byday) and not bymonth:
        raise _err("YEARLY ordinal BYDAY without BYMONTH (nth weekday of year) is unsupported")
    return Rule(
        frequency=freq,
        interval=interval,
        byday=byday,
        bymonthday=bymonthday,
        bymonth=bymonth,
        count=count,
        until=until,
        until_date=until_date,
        week_start=week_start,
    )
