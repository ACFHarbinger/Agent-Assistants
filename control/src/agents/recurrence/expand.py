"""Local-time recurrence matching, expansion, and series operations."""

from __future__ import annotations

from calendar import monthrange
from datetime import date, datetime, time, timedelta, timezone
from zoneinfo import ZoneInfo

from src.agents.recurrence.types import (
    ByDay,
    ExceptionKind,
    Frequency,
    Occurrence,
    OccurrenceException,
    RecurrenceError,
    Rule,
    Series,
    TaskMode,
)

SCAN_DAY_CAP = 1_000_000


def _err(message: str) -> RecurrenceError:
    return RecurrenceError(message)


def _add_months(day: date, months: int) -> date | None:
    """chrono ``NaiveDate::checked_add_months``: None when the day does not exist."""
    year = day.year + (day.month - 1 + months) // 12
    month = (day.month - 1 + months) % 12 + 1
    if year < 1 or year > 9999:
        return None
    last = monthrange(year, month)[1]
    if day.day > last:
        return None
    return date(year, month, day.day)


def _last_day(day: date) -> int:
    first = day.replace(day=1)
    nxt = _add_months(first, 1)
    if nxt is None:
        return 31
    return (nxt - timedelta(days=1)).day


def month_days(day: date, days: list[int]) -> bool:
    if not days:
        return True
    last = _last_day(day)
    return any(
        day.day == n if n > 0 else day.day == (last + n + 1)
        for n in days
    )


def ordinal_match(day: date, selectors: list[ByDay]) -> bool:
    for selector in selectors:
        if day.weekday() != selector.weekday:
            continue
        if selector.ordinal is None:
            return True
        n = selector.ordinal
        if n > 0:
            ordinal = (day.day - 1) // 7 + 1
        else:
            last = _last_day(day)
            ordinal = -((last - day.day) // 7 + 1)
        if ordinal == n:
            return True
    return False


def matches(day: date, start: date, rule: Rule) -> bool:
    if rule.bymonth and day.month not in rule.bymonth:
        return False
    if not month_days(day, rule.bymonthday):
        return False
    if rule.byday:
        if any(d.ordinal is not None for d in rule.byday):
            if not ordinal_match(day, rule.byday):
                return False
        elif not any(d.weekday == day.weekday() for d in rule.byday):
            return False
    freq = rule.frequency
    if freq is Frequency.DAILY:
        return (day - start).days % rule.interval == 0
    if freq is Frequency.WEEKLY:
        def offset(d: date) -> int:
            return (d.weekday() - rule.week_start) % 7

        weeks = ((day - timedelta(days=offset(day))) - (start - timedelta(days=offset(start)))).days
        return weeks % (7 * rule.interval) == 0 and (bool(rule.byday) or day.weekday() == start.weekday())
    if freq is Frequency.MONTHLY:
        diff = (day.year - start.year) * 12 + day.month - start.month
        return (
            diff >= 0
            and diff % rule.interval == 0
            and (bool(rule.byday) or bool(rule.bymonthday) or day.day == start.day)
        )
    # YEARLY
    diff = day.year - start.year
    return (
        diff >= 0
        and diff % rule.interval == 0
        and (
            bool(rule.byday)
            or bool(rule.bymonthday)
            or (day.day == start.day and (bool(rule.bymonth) or day.month == start.month))
        )
    )


def _maps_to(tz: ZoneInfo, instant: datetime, naive: datetime) -> bool:
    return instant.astimezone(tz).replace(tzinfo=None) == naive


def resolve_local(tz: ZoneInfo, local: datetime) -> datetime:
    """UTC of a naive local wall time, matching chrono_tz: earlier of an ambiguous
    pair, and a one-minute walk forward through a DST gap (up to 180 minutes)."""
    naive = local.replace(tzinfo=None)
    a = naive.replace(tzinfo=tz, fold=0).astimezone(timezone.utc)
    b = naive.replace(tzinfo=tz, fold=1).astimezone(timezone.utc)
    a_ok, b_ok = _maps_to(tz, a, naive), _maps_to(tz, b, naive)
    # Ambiguous only when both folds exist and round-trip. A DST gap can still
    # produce two different UTCs; those must not be treated as a fold pair.
    if a != b and a_ok and b_ok:
        return min(a, b)
    if a_ok:
        return a
    if b_ok:
        return b
    t = naive
    for _ in range(180):
        t = t + timedelta(minutes=1)
        cand_a = t.replace(tzinfo=tz, fold=0).astimezone(timezone.utc)
        cand_b = t.replace(tzinfo=tz, fold=1).astimezone(timezone.utc)
        if cand_a != cand_b and _maps_to(tz, cand_a, t) and _maps_to(tz, cand_b, t):
            return min(cand_a, cand_b)
        if _maps_to(tz, cand_a, t):
            return cand_a
        if _maps_to(tz, cand_b, t):
            return cand_b
    raise _err("could not resolve local time in DST gap")


def expand(
    series: Series,
    from_: datetime,
    to: datetime,
    exceptions: list[OccurrenceException],
) -> list[Occurrence]:
    """Expands a schedule over a half-open UTC window, applying exceptions at their effective start."""
    if series.mode is TaskMode.COMPLETION:
        raise _err("expand does not apply to Completion mode; use next_due")
    if to <= from_:
        return []
    local_start = series.dtstart.astimezone(series.timezone).replace(tzinfo=None)
    start_date = local_start.date()
    local_from = from_.astimezone(series.timezone).date()
    seek = start_date if series.rule.count is not None else local_from - timedelta(days=370)
    day = max(seek, start_date)
    final_date = to.astimezone(series.timezone).date() + timedelta(days=2)
    scan_start = day
    found = 0
    out: list[Occurrence] = []
    rule_name = series.rule.frequency.value
    while day < final_date:
        if (day - scan_start).days >= SCAN_DAY_CAP:
            raise _err(f"{rule_name} recurrence scan exceeded {SCAN_DAY_CAP} day cap")
        if matches(day, start_date, series.rule):
            wall_time = time.min if series.all_day else local_start.time()
            local = datetime.combine(day, wall_time)
            original = resolve_local(series.timezone, local)
            if original >= series.dtstart:
                if (series.rule.until is not None and original > series.rule.until) or (
                    series.rule.until_date is not None and day > series.rule.until_date
                ):
                    break
                found += 1
                if series.rule.count is not None and found > series.rule.count:
                    break
                key = day.strftime("%Y-%m-%d") if series.all_day else local.strftime("%Y-%m-%dT%H:%M:%S")
                exception = next((e for e in exceptions if e.occurrence_key == key), None)
                if not (
                    exception is not None
                    and exception.kind in (ExceptionKind.CANCEL, ExceptionKind.SKIP)
                ):
                    starts = (
                        exception.starts_at
                        if exception is not None and exception.starts_at is not None
                        else original
                    )
                    if from_ <= starts < to:
                        duration = series.duration
                        if exception is not None and exception.ends_at is not None:
                            ends = exception.ends_at
                        elif duration is not None:
                            ends = starts + duration
                        else:
                            ends = None
                        out.append(Occurrence(key, starts, ends))
        nxt = day + timedelta(days=1)
        if nxt == day:
            raise _err("date overflow")
        day = nxt
    effective_moves = [
        e
        for e in exceptions
        if e.kind is ExceptionKind.MOVE
        and e.starts_at is not None
        and from_ <= e.starts_at < to
        and not any(o.occurrence_key == e.occurrence_key for o in out)
    ]
    for exception in effective_moves:
        try:
            if series.all_day:
                local_date = datetime.strptime(exception.occurrence_key, "%Y-%m-%d").date()
            else:
                local_date = datetime.strptime(exception.occurrence_key, "%Y-%m-%dT%H:%M:%S").date()
        except ValueError:
            continue
        if local_date < start_date or not matches(local_date, start_date, series.rule):
            continue
        wall_time = time.min if series.all_day else local_start.time()
        original = resolve_local(series.timezone, datetime.combine(local_date, wall_time))
        if original < series.dtstart:
            continue
        if series.rule.until is not None and original > series.rule.until:
            continue
        if series.rule.until_date is not None and local_date > series.rule.until_date:
            continue
        if series.rule.count is not None:
            candidate = start_date
            occurrence_number = 0
            while candidate <= local_date:
                if (candidate - start_date).days >= SCAN_DAY_CAP:
                    raise _err(f"{rule_name} recurrence scan exceeded {SCAN_DAY_CAP} day cap")
                if matches(candidate, start_date, series.rule):
                    candidate_time = time.min if series.all_day else local_start.time()
                    if (
                        resolve_local(series.timezone, datetime.combine(candidate, candidate_time))
                        >= series.dtstart
                    ):
                        occurrence_number += 1
                nxt = candidate + timedelta(days=1)
                if nxt == candidate:
                    raise _err("date overflow")
                candidate = nxt
            if occurrence_number > series.rule.count:
                continue
        starts = exception.starts_at
        if starts is None:
            continue
        ends = exception.ends_at
        if ends is None and series.duration is not None:
            ends = starts + series.duration
        out.append(Occurrence(exception.occurrence_key, starts, ends))
    out.sort(key=lambda o: o.starts_at)
    return out


def next_completion(last: datetime, tz: ZoneInfo, rule: Rule) -> datetime:
    """Next interval from a prior completion, preserving its local wall-clock time."""
    local = last.astimezone(tz)
    local_date = local.date()
    if rule.frequency is Frequency.DAILY:
        nxt = local_date + timedelta(days=rule.interval)
    elif rule.frequency is Frequency.WEEKLY:
        nxt = local_date + timedelta(weeks=rule.interval)
    elif rule.frequency is Frequency.MONTHLY:
        nxt = _add_months(local_date, rule.interval)
        if nxt is None:
            raise _err("date overflow")
    else:
        nxt = _add_months(local_date, rule.interval * 12)
        if nxt is None:
            raise _err("date overflow")
    return resolve_local(tz, datetime.combine(nxt, local.time().replace(tzinfo=None)))


def next_due(series: Series, last_completion: datetime | None) -> datetime:
    """Due time for a completion series; DTSTART before the first completion."""
    if series.mode is not TaskMode.COMPLETION:
        raise _err("next_due requires Completion mode")
    if last_completion is None:
        return series.dtstart
    return next_completion(last_completion, series.timezone, series.rule)


def split_series(series: Series, split_key: str) -> tuple[Series, Series]:
    """Splits a schedule at an existing occurrence, retaining COUNT semantics on both halves."""
    if series.mode is not TaskMode.SCHEDULE:
        raise _err("only Schedule series can be split")
    fmt = "%Y-%m-%d" if series.all_day else "%Y-%m-%dT%H:%M:%S"
    try:
        if series.all_day:
            local = datetime.combine(datetime.strptime(split_key, fmt).date(), time.min)
        else:
            local = datetime.strptime(split_key, fmt)
    except ValueError as exc:
        raise _err("invalid occurrence_key") from exc
    instant = resolve_local(series.timezone, local)
    occurrences = expand(series, series.dtstart, instant + timedelta(seconds=1), [])
    try:
        index = next(i for i, o in enumerate(occurrences) if o.occurrence_key == split_key)
    except StopIteration:
        raise _err("split key is not an occurrence of this series") from None
    if index == 0:
        raise _err("cannot split at the first occurrence")
    old = Series(
        dtstart=series.dtstart,
        timezone=series.timezone,
        rule=_copy_rule(series.rule),
        all_day=series.all_day,
        mode=series.mode,
        duration=series.duration,
    )
    new = Series(
        dtstart=series.dtstart,
        timezone=series.timezone,
        rule=_copy_rule(series.rule),
        all_day=series.all_day,
        mode=series.mode,
        duration=series.duration,
    )
    until = instant - timedelta(microseconds=1)
    old.rule.until = until if old.rule.until is None else min(old.rule.until, until)
    old.rule.until_date = None
    new.dtstart = instant
    if series.rule.count is not None:
        new.rule.count = max(series.rule.count - index, 0)
    new.rule.until_date = series.rule.until_date
    return old, new


def _copy_rule(rule: Rule) -> Rule:
    return Rule(
        frequency=rule.frequency,
        interval=rule.interval,
        byday=list(rule.byday),
        bymonthday=list(rule.bymonthday),
        bymonth=list(rule.bymonth),
        count=rule.count,
        until=rule.until,
        until_date=rule.until_date,
        week_start=rule.week_start,
    )
