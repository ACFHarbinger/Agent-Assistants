"""Recurrence parser and expansion: port of Second-Mind ``recurrence/tests.rs``."""

from __future__ import annotations

import random
import unittest
from datetime import date, datetime, timedelta, timezone
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

from src.agents.recurrence import (
    ExceptionKind,
    Frequency,
    OccurrenceException,
    RecurrenceError,
    Series,
    TaskMode,
    expand,
    matches,
    next_completion,
    next_due,
    parse_rrule,
    split_series,
)
from src.agents.recurrence.expand import SCAN_DAY_CAP  # noqa: F401 — documents the cap

UTC = ZoneInfo("UTC")


def utc(*parts: int) -> datetime:
    return datetime(*parts, tzinfo=timezone.utc)


def series(rule: str, start: datetime, zone: ZoneInfo) -> Series:
    return Series(
        dtstart=start,
        timezone=zone,
        rule=parse_rrule(rule),
        all_day=False,
        mode=TaskMode.SCHEDULE,
        duration=None,
    )


def dates(items, zone: ZoneInfo) -> list[str]:
    return [o.starts_at.astimezone(zone).strftime("%Y-%m-%d") for o in items]


class ParseTests(unittest.TestCase):
    def test_parses_each_supported_rule_part(self) -> None:
        rule = parse_rrule(
            "FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE,FR;BYMONTHDAY=1,-1;BYMONTH=1,6;COUNT=8;WKST=SU"
        )
        self.assertEqual(rule.frequency, Frequency.WEEKLY)
        self.assertEqual(rule.interval, 2)
        self.assertEqual(len(rule.byday), 3)
        self.assertEqual(rule.bymonthday, [1, -1])
        self.assertEqual(rule.bymonth, [1, 6])
        self.assertEqual(rule.count, 8)
        self.assertEqual(rule.week_start, 6)

    def test_rejects_invalid_rule_forms(self) -> None:
        for text in [
            "BYDAY=MO",
            "FREQ=HOURLY",
            "FREQ=DAILY;INTERVAL=0",
            "FREQ=DAILY;BYDAY=0MO",
            "FREQ=DAILY;BYMONTHDAY=0",
            "FREQ=DAILY;BYMONTH=13",
            "FREQ=DAILY;COUNT=0",
            "FREQ=DAILY;BYSETPOS=1",
            "FREQ=DAILY;COUNT=2;UNTIL=20240101",
            "FREQ=DAILY;FREQ=WEEKLY",
            "FREQ=DAILY;INTERVAL=",
            "freq=daily",
            "FREQ=DAILY;BYDAY=éM",
            "FREQ=DAILY;UNTIL=2024-01-01",
            "FREQ=YEARLY;BYDAY=2MO",
        ]:
            with self.subTest(text=text):
                with self.assertRaises(RecurrenceError):
                    parse_rrule(text)


class ExpandTests(unittest.TestCase):
    def test_ordinal_weekdays_are_nth_not_calendar_week(self) -> None:
        zone = UTC
        start = utc(2024, 5, 1, 9, 0, 0)
        second_tuesday = series("FREQ=MONTHLY;BYDAY=2TU;COUNT=1", start, zone)
        self.assertEqual(
            dates(expand(second_tuesday, start, start + timedelta(days=31), []), zone),
            ["2024-05-14"],
        )
        first_monday = series("FREQ=MONTHLY;BYDAY=1MO;COUNT=1", start, zone)
        self.assertEqual(
            dates(expand(first_monday, start, start + timedelta(days=31), []), zone),
            ["2024-05-06"],
        )
        four_friday_start = utc(2024, 4, 1, 9, 0, 0)
        fifth_friday = series("FREQ=MONTHLY;BYDAY=5FR;COUNT=1", four_friday_start, zone)
        self.assertEqual(
            expand(fifth_friday, four_friday_start, four_friday_start + timedelta(days=30), []),
            [],
        )
        last_friday = series("FREQ=MONTHLY;BYDAY=-1FR;COUNT=1", start, zone)
        self.assertEqual(
            dates(expand(last_friday, start, start + timedelta(days=31), []), zone),
            ["2024-05-31"],
        )
        second_last_sunday = series("FREQ=MONTHLY;BYDAY=-2SU;COUNT=1", start, zone)
        self.assertEqual(
            dates(expand(second_last_sunday, start, start + timedelta(days=31), []), zone),
            ["2024-05-19"],
        )

    def test_rfc_examples_daily_weekly_monthly_yearly_and_wkst(self) -> None:
        start = utc(1997, 9, 2, 9, 0, 0)
        daily = series("FREQ=DAILY;COUNT=10", start, UTC)
        self.assertEqual(len(expand(daily, start, start + timedelta(days=12), [])), 10)
        alt_week = series(
            "FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE,FR;UNTIL=19971224;WKST=SU",
            start,
            UTC,
        )
        got = dates(
            expand(alt_week, start, utc(1997, 12, 30, 0, 0, 0), []),
            UTC,
        )
        self.assertEqual(
            got,
            [
                "1997-09-03",
                "1997-09-05",
                "1997-09-15",
                "1997-09-17",
                "1997-09-19",
                "1997-09-29",
                "1997-10-01",
                "1997-10-03",
                "1997-10-13",
                "1997-10-15",
                "1997-10-17",
                "1997-10-27",
                "1997-10-29",
                "1997-10-31",
                "1997-11-10",
                "1997-11-12",
                "1997-11-14",
                "1997-11-24",
                "1997-11-26",
                "1997-11-28",
                "1997-12-08",
                "1997-12-10",
                "1997-12-12",
                "1997-12-22",
                "1997-12-24",
            ],
        )
        month_first = series("FREQ=MONTHLY;BYDAY=1FR;COUNT=10", utc(1997, 9, 1, 9, 0, 0), UTC)
        self.assertEqual(
            dates(expand(month_first, month_first.dtstart, utc(1998, 7, 1, 0, 0, 0), []), UTC),
            [
                "1997-09-05",
                "1997-10-03",
                "1997-11-07",
                "1997-12-05",
                "1998-01-02",
                "1998-02-06",
                "1998-03-06",
                "1998-04-03",
                "1998-05-01",
                "1998-06-05",
            ],
        )
        last_mon = series("FREQ=MONTHLY;BYDAY=-2MO;COUNT=3", utc(1997, 9, 1, 9, 0, 0), UTC)
        self.assertEqual(
            dates(expand(last_mon, last_mon.dtstart, last_mon.dtstart + timedelta(days=100), []), UTC),
            ["1997-09-22", "1997-10-20", "1997-11-17"],
        )
        month_end = series("FREQ=MONTHLY;BYMONTHDAY=-1;COUNT=4", utc(1997, 9, 1, 9, 0, 0), UTC)
        self.assertEqual(
            dates(expand(month_end, month_end.dtstart, month_end.dtstart + timedelta(days=130), []), UTC),
            ["1997-09-30", "1997-10-31", "1997-11-30", "1997-12-31"],
        )
        yearly = series(
            "FREQ=YEARLY;BYMONTH=6,7;BYMONTHDAY=10;COUNT=4",
            utc(1997, 1, 1, 9, 0, 0),
            UTC,
        )
        self.assertEqual(
            dates(expand(yearly, yearly.dtstart, utc(2000, 1, 1, 0, 0, 0), []), UTC),
            ["1997-06-10", "1997-07-10", "1998-06-10", "1998-07-10"],
        )
        forever = series("FREQ=DAILY;INTERVAL=2", start, UTC)
        self.assertEqual(
            len(expand(forever, start + timedelta(days=20), start + timedelta(days=25), [])),
            3,
        )

    def test_weekly_wkst_changes_interval_boundary(self) -> None:
        start = utc(1997, 8, 5, 9, 0, 0)
        a = series("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=MO", start, UTC)
        b = series("FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=SU", start, UTC)
        self.assertEqual(
            dates(expand(a, start, start + timedelta(days=30), []), UTC),
            ["1997-08-05", "1997-08-10", "1997-08-19", "1997-08-24"],
        )
        self.assertEqual(
            dates(expand(b, start, start + timedelta(days=30), []), UTC),
            ["1997-08-05", "1997-08-17", "1997-08-19", "1997-08-31"],
        )

    def test_local_until_is_inclusive_and_utc_until_exact(self) -> None:
        start = utc(2024, 1, 1, 12, 0, 0)
        local = series("FREQ=DAILY;UNTIL=20240102", start, ZoneInfo("America/Los_Angeles"))
        self.assertEqual(len(expand(local, start, start + timedelta(days=4), [])), 2)
        utc_rule = series("FREQ=DAILY;UNTIL=20240102T120000Z", start, UTC)
        self.assertEqual(len(expand(utc_rule, start, start + timedelta(days=4), [])), 2)

    def test_all_day_keys_are_local_and_midnight_gap_resolves_forward(self) -> None:
        for zone_name, ymd in [
            ("America/Sao_Paulo", (2018, 11, 4)),
            ("Pacific/Auckland", (2024, 6, 1)),
        ]:
            zone = ZoneInfo(zone_name)
            day = date(*ymd)
            midnight = datetime.combine(day, datetime.min.time())
            a = midnight.replace(tzinfo=zone, fold=0).astimezone(timezone.utc)
            b = midnight.replace(tzinfo=zone, fold=1).astimezone(timezone.utc)
            a_back = a.astimezone(zone).replace(tzinfo=None)
            b_back = b.astimezone(zone).replace(tzinfo=None)
            # chrono `earliest()` is None in a DST gap; Python fold=0/1 can still
            # differ, so only treat midnight as existing when it round-trips.
            if a_back == midnight or b_back == midnight:
                utc_start = min(a, b) if a != b else a
            else:
                one = datetime.combine(day, datetime.min.time().replace(hour=1))
                utc_start = one.replace(tzinfo=zone).astimezone(timezone.utc)
            s = series("FREQ=DAILY;COUNT=1", utc_start, zone)
            s.all_day = True
            result = expand(s, utc_start - timedelta(hours=12), utc_start + timedelta(hours=36), [])
            self.assertEqual(result[0].occurrence_key, day.strftime("%Y-%m-%d"))
            self.assertEqual(result[0].starts_at.astimezone(zone).date(), day)

    def test_exception_moves_are_selected_by_effective_start_and_duration_carries(self) -> None:
        start = utc(2024, 1, 1, 9, 0, 0)
        s = series("FREQ=DAILY;COUNT=3", start, UTC)
        s.duration = timedelta(hours=2)
        key = "2024-01-01T09:00:00"
        exception = OccurrenceException(
            occurrence_key=key,
            kind=ExceptionKind.MOVE,
            starts_at=start + timedelta(days=5),
            ends_at=start + timedelta(days=5) + timedelta(hours=4),
        )
        in_original_window = expand(s, start, start + timedelta(days=2), [exception])
        self.assertEqual(len(in_original_window), 1)
        self.assertEqual(in_original_window[0].occurrence_key, "2024-01-02T09:00:00")
        moved = expand(s, start + timedelta(days=4), start + timedelta(days=6), [exception])
        self.assertEqual(len(moved), 1)
        self.assertEqual(moved[0].ends_at, start + timedelta(days=5) + timedelta(hours=4))
        self.assertEqual(
            expand(s, start + timedelta(days=1), start + timedelta(days=2), [])[0].ends_at,
            start + timedelta(days=1) + timedelta(hours=2),
        )

    def test_completion_and_split_semantics(self) -> None:
        start = utc(2024, 3, 9, 14, 0, 0)
        ny = ZoneInfo("America/New_York")
        s = series("FREQ=DAILY;COUNT=6", start, ny)
        self.assertEqual(next_completion(start, s.timezone, s.rule), utc(2024, 3, 10, 13, 0, 0))
        s.mode = TaskMode.COMPLETION
        self.assertEqual(next_due(s, None), start)
        self.assertEqual(next_due(s, start), utc(2024, 3, 10, 13, 0, 0))
        with self.assertRaises(RecurrenceError):
            expand(s, start, start + timedelta(days=1), [])
        s.mode = TaskMode.SCHEDULE
        all_occ = expand(s, start, start + timedelta(days=8), [])
        split_key = all_occ[3].occurrence_key
        old, new = split_series(s, split_key)
        left = expand(old, start, start + timedelta(days=8), [])
        right = expand(new, start, start + timedelta(days=8), [])
        self.assertEqual(left + right, all_occ)
        with self.assertRaises(RecurrenceError):
            split_series(s, all_occ[0].occurrence_key)
        with self.assertRaises(RecurrenceError):
            split_series(s, "2024-03-11T14:00:00")

    def test_scan_cap_stops_never_matching_rule(self) -> None:
        s = series("FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=31", utc(1900, 1, 1, 0, 0, 0), UTC)
        result = expand(s, s.dtstart, s.dtstart + timedelta(days=146_097), [])
        self.assertEqual(result, [])

    def test_yearly_bymonth_keeps_the_start_day_in_each_listed_month(self) -> None:
        zone = ZoneInfo("America/New_York")
        start = datetime(1997, 6, 10, 9, 0, 0, tzinfo=zone).astimezone(timezone.utc)
        s = series("FREQ=YEARLY;COUNT=10;BYMONTH=6,7", start, zone)
        all_occ = expand(s, start, start + timedelta(days=366 * 6), [])
        self.assertEqual(
            dates(all_occ, zone),
            [
                "1997-06-10",
                "1997-07-10",
                "1998-06-10",
                "1998-07-10",
                "1999-06-10",
                "1999-07-10",
                "2000-06-10",
                "2000-07-10",
                "2001-06-10",
                "2001-07-10",
            ],
        )


class PropertyTests(unittest.TestCase):
    RULES = [
        "FREQ=DAILY;INTERVAL=3",
        "FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE,FR;WKST=SU",
        "FREQ=MONTHLY;BYMONTHDAY=-1",
        "FREQ=MONTHLY;BYDAY=2TU",
        "FREQ=MONTHLY;BYMONTHDAY=31",
        "FREQ=YEARLY;BYMONTH=2;BYMONTHDAY=29",
    ]
    ZONES = [
        "America/New_York",
        "Europe/Lisbon",
        "Australia/Lord_Howe",
        "Asia/Kolkata",
    ]

    def _series(self, rule_idx: int, zone_idx: int, start_day: int) -> Series:
        zone = ZoneInfo(self.ZONES[zone_idx])
        first = datetime(2023, 1, 1, 9, 30, 0, tzinfo=zone)
        start = (first + timedelta(days=start_day)).astimezone(timezone.utc)
        return series(self.RULES[rule_idx], start, zone)

    def test_windows_partition_and_keep_wall_time(self) -> None:
        rng = random.Random(0)
        for _ in range(24):
            s = self._series(rng.randrange(6), rng.randrange(4), rng.randrange(400))
            skip, first, second = rng.randrange(900), rng.randrange(1, 200), rng.randrange(1, 900)
            a = s.dtstart + timedelta(days=skip) + timedelta(hours=5)
            b = a + timedelta(days=first)
            c = b + timedelta(days=second)
            whole = expand(s, a, c, [])
            parts = expand(s, a, b, []) + expand(s, b, c, [])
            self.assertEqual(whole, parts)
            self.assertTrue(all(a <= o.starts_at < c for o in whole))
            self.assertTrue(all(whole[i].starts_at < whole[i + 1].starts_at for i in range(len(whole) - 1)))
            wall = s.dtstart.astimezone(s.timezone).time()
            self.assertTrue(all(o.starts_at.astimezone(s.timezone).time() == wall for o in whole))

    def test_split_halves_equal_the_original_series(self) -> None:
        rng = random.Random(1)
        for _ in range(16):
            s = self._series(rng.randrange(6), rng.randrange(4), rng.randrange(400))
            count = rng.randrange(2, 25)
            s.rule.count = count
            end = s.dtstart + timedelta(days=366 * 110)
            full = expand(s, s.dtstart, end, [])
            self.assertEqual(len(full), count)
            split = rng.randrange(1, 24)
            split_at = 1 + (split - 1) % (len(full) - 1)
            old, new = split_series(s, full[split_at].occurrence_key)
            left = expand(old, s.dtstart, end, [])
            right = expand(new, s.dtstart, end, [])
            self.assertEqual(len(left), split_at)
            self.assertEqual(left + right, full)

    def test_month_end_never_leaves_month(self) -> None:
        rng = random.Random(2)
        rule = parse_rrule("FREQ=MONTHLY;BYMONTHDAY=-1")
        for _ in range(40):
            year, month = rng.randrange(2000, 2090), rng.randrange(1, 13)
            first = date(year, month, 1)
            if month == 12:
                last = date(year + 1, 1, 1) - timedelta(days=1)
            else:
                last = date(year, month + 1, 1) - timedelta(days=1)
            self.assertTrue(matches(last, first, rule))
            self.assertFalse(matches(last - timedelta(days=1), first, rule))


def load_tests(loader, tests, pattern):  # pragma: no cover
    for name in PropertyTests.ZONES:
        try:
            ZoneInfo(name)
        except ZoneInfoNotFoundError:
            raise RuntimeError(f"missing tzdata for {name}") from None
    return tests


if __name__ == "__main__":
    unittest.main()
