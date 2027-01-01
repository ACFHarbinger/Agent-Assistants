"""Reminder engine. Ports Second-Mind ``planner/reminders/tests.rs``."""

from __future__ import annotations

import unittest
from datetime import UTC, datetime
from unittest import mock

from src.agents.reminders import (
    MAX_OFFSET_MIN,
    CalendarEntry,
    Notice,
    Plan,
    State,
    Upcoming,
    add,
    deliver,
    list_reminders,
    next_upcoming,
    record,
    remove,
    set_enabled,
    tick,
)
from src.agents.reminders_io import (
    MINIMIZED_ARG,
    apply_autostart,
    autostart_desktop_path,
    check_notification_service,
    is_autostart_registered,
    service_unavailable,
    show_desktop,
    status_error,
)
from src.agents.store.errors import StoreError

HOUR = 3_600.0
DAY = 86_400.0


def at(hour: int, minute: int) -> float:
    return datetime(2026, 3, 2, hour, minute, tzinfo=UTC).timestamp()


def block(start: float, tz: str = "UTC", all_day: bool = False) -> CalendarEntry:
    return CalendarEntry(
        node_id="event",
        title="",
        kind="block",
        starts_at=start,
        tz=tz,
        all_day=all_day,
    )


def deadline(due: float) -> CalendarEntry:
    return CalendarEntry(node_id="task", title="", kind="deadline", starts_at=due, tz="UTC")


def event(title: str, start: float, **kwargs) -> CalendarEntry:
    entry = block(start, **kwargs)
    entry.node_id = f"event-{title}"
    entry.title = title
    return entry


def task(title: str, due: float, status: str | None = None) -> CalendarEntry:
    entry = deadline(due)
    entry.node_id = f"task-{title}"
    entry.title = title
    entry.status = status
    return entry


def enable(state: State, now: float) -> None:
    set_enabled(state, True, now)
    assert tick(state, [], now) == Plan()


def shown(state: State, entries: list[CalendarEntry], now: float) -> list[Notice]:
    plan = tick(state, entries, now)
    record(state, plan, now)
    return plan.notices


def notice(title: str, body: str) -> Notice:
    return Notice(title=title, body=body)


class ReminderEngineTest(unittest.TestCase):
    def test_off_until_enabled_and_does_not_replay(self) -> None:
        state = State()
        entries = [event("Standup", at(9, 0))]
        self.assertEqual(shown(state, entries, at(9, 0)), [])
        self.assertIsNone(next_upcoming(state, entries, at(8, 0)))
        enable(state, at(12, 0))
        self.assertEqual(shown(state, entries, at(12, 1)), [])

    def test_a_block_reminds_fifteen_minutes_ahead_once(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [event("Standup", at(9, 0))]
        self.assertEqual(shown(state, entries, at(8, 44)), [])
        self.assertEqual(
            next_upcoming(state, entries, at(8, 44)),
            Upcoming(title="Standup", fire_at=at(8, 45), detail="Starts at 09:00"),
        )
        self.assertEqual(shown(state, entries, at(8, 45)), [notice("Standup", "Starts at 09:00")])
        self.assertEqual(shown(state, entries, at(8, 46)), [])
        self.assertEqual(shown(state, entries, at(9, 0)), [])
        self.assertIsNone(next_upcoming(state, entries, at(8, 46)))

    def test_a_notification_that_was_not_shown_is_tried_again(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [event("Standup", at(9, 0))]
        first = tick(state, entries, at(8, 50))
        self.assertEqual(len(first.notices), 1)
        self.assertEqual(tick(state, entries, at(8, 51)).notices, first.notices)

    def test_a_deadline_reminds_an_hour_ahead_and_not_once_done(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [task("Send report", at(17, 0)), task("Old chore", at(17, 0), status="done")]
        upcoming = next_upcoming(state, entries, at(15, 0))
        self.assertEqual(upcoming.detail if upcoming else None, "Due at 17:00")
        self.assertEqual(shown(state, entries, at(16, 0)), [notice("Send report", "Due at 17:00")])

    def test_intensity_changes_the_default_lead(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [event("Standup", at(9, 0))]
        state.intensity = "low"
        self.assertEqual(shown(state, entries, at(8, 50)), [])
        self.assertEqual(shown(state, entries, at(9, 0)), [notice("Standup", "Starts now")])

        state = State()
        enable(state, at(8, 0))
        state.intensity = "high"
        self.assertEqual(len(shown(state, entries, at(8, 50))), 1)
        self.assertEqual(shown(state, entries, at(9, 0)), [notice("Standup", "Starts now")])

    def test_an_items_own_reminders_replace_the_default(self) -> None:
        state = State()
        enable(state, at(6, 0))
        flight = event("Flight", at(12, 0))
        early = add(state, flight.node_id, "start", 120)
        self.assertEqual(add(state, flight.node_id, "start", 120), early)
        add(state, flight.node_id, "start", 30)
        self.assertEqual(
            [r.offset_min for r in list_reminders(state, flight.node_id)],
            [120, 30],
        )
        self.assertEqual(shown(state, [flight], at(10, 0)), [notice("Flight", "Starts at 12:00")])
        self.assertEqual(len(shown(state, [flight], at(11, 30))), 1)
        self.assertEqual(shown(state, [flight], at(11, 50)), [])
        remove(state, early)
        self.assertEqual(len(list_reminders(state, flight.node_id)), 1)
        with self.assertRaises(StoreError):
            add(state, flight.node_id, "start", -1)
        with self.assertRaises(StoreError):
            add(state, flight.node_id, "start", MAX_OFFSET_MIN + 1)
        with self.assertRaises(StoreError):
            add(state, "missing", "start", 5, known=lambda _n: False)
        with self.assertRaises(StoreError) as ctx:
            remove(state, "nope")
        self.assertEqual(str(ctx.exception), "not found: nope")

    def test_downtime_gives_one_summary_instead_of_a_burst(self) -> None:
        state = State()
        enable(state, at(7, 0))
        entries = [
            event("Standup", at(9, 0)),
            event("Review", at(11, 0)),
            event("Gym", at(13, 0)),
            event("Call", at(14, 0)),
            task("Send report", at(12, 0)),
            event("Dinner", at(16, 5)),
        ]
        got = shown(state, entries, at(16, 0))
        self.assertEqual(
            got,
            [
                notice(
                    "5 reminders passed while the app was away",
                    "Standup, Review, Send report and 2 more",
                ),
                notice("Dinner", "Starts at 16:05"),
            ],
        )
        self.assertEqual(shown(state, entries, at(16, 1)), [])

    def test_one_missed_reminder_is_shown_as_itself(self) -> None:
        state = State()
        enable(state, at(7, 0))
        self.assertEqual(
            shown(state, [event("Standup", at(9, 0))], at(11, 0)),
            [notice("Standup", "Started at 09:00")],
        )

    def test_reminders_older_than_a_week_are_dropped(self) -> None:
        state = State()
        enable(state, at(7, 0))
        self.assertEqual(shown(state, [event("Standup", at(9, 0))], at(9, 0) + 8.0 * DAY), [])

    def test_each_occurrence_of_a_repeating_event_reminds_once(self) -> None:
        state = State()
        enable(state, at(7, 0))
        first = event("Standup", at(9, 0))
        first.occurrence_key = "day-1"
        second = event("Standup", at(9, 0) + DAY)
        second.node_id = first.node_id
        second.occurrence_key = "day-2"
        self.assertEqual(len(shown(state, [first], at(8, 50))), 1)
        self.assertEqual(shown(state, [first], at(8, 55)), [])
        self.assertEqual(
            shown(state, [second], at(8, 50) + DAY),
            [notice("Standup", "Starts at 09:00")],
        )
        self.assertEqual(shown(state, [second], at(8, 55) + DAY), [])

    def test_a_moved_item_reminds_again_at_its_new_time(self) -> None:
        state = State()
        enable(state, at(7, 0))
        standup = event("Standup", at(9, 0))
        self.assertEqual(len(shown(state, [standup], at(8, 50))), 1)
        moved = event("Standup", at(15, 0))
        moved.node_id = standup.node_id
        self.assertEqual(shown(state, [moved], at(14, 50)), [notice("Standup", "Starts at 15:00")])

    def test_all_day_has_no_default_and_times_follow_the_item_zone(self) -> None:
        state = State()
        enable(state, at(0, 0) - DAY)
        conference = event("Conference", at(0, 0), all_day=True)
        self.assertEqual(shown(state, [conference], at(0, 0)), [])
        call = event("Call", at(9, 0), tz="Asia/Tokyo")
        self.assertEqual(shown(state, [call], at(8, 50)), [notice("Call", "Starts at 18:00")])

    def test_switching_off_and_on_again_skips_what_passed(self) -> None:
        state = State()
        enable(state, at(7, 0))
        entries = [event("Standup", at(9, 0)), event("Review", at(11, 0))]
        set_enabled(state, False, at(8, 0))
        self.assertEqual(shown(state, entries, at(8, 50)), [])
        set_enabled(state, True, at(10, 0))
        self.assertEqual(shown(state, entries, at(10, 0)), [])
        self.assertEqual(len(shown(state, entries, at(10, 50))), 1)

    def test_nothing_is_recorded_while_notifications_cannot_be_shown(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [event("Standup", at(9, 0))]

        def fail(_notice):
            raise RuntimeError("no notification service")

        with self.assertRaises(StoreError):
            deliver(state, entries, at(8, 50), fail)
        seen: list[Notice] = []
        count = deliver(state, entries, at(8, 51), seen.append)
        self.assertEqual(count, 1)
        self.assertEqual(seen, [notice("Standup", "Starts at 09:00")])
        self.assertEqual(deliver(state, entries, at(8, 52), lambda _n: None), 0)

    def test_partial_delivery_keeps_failed_and_remaining_pending(self) -> None:
        state = State()
        enable(state, at(8, 0))
        entries = [event(title, at(9, 0)) for title in ("A", "B", "C")]
        calls = {"n": 0}

        def show(_notice):
            calls["n"] += 1
            if calls["n"] == 2:
                raise RuntimeError("service stopped")

        with self.assertRaises(StoreError):
            deliver(state, entries, at(8, 50), show)
        retry = tick(state, entries, at(8, 51))
        self.assertEqual([n.title for n in retry.notices], ["B", "C"])

    def test_desktop_notify_uses_notify_send_when_present(self) -> None:
        notice = Notice(title="Standup", body="Starts at 09:00")
        with mock.patch("src.agents.reminders_io.shutil.which", return_value=None):
            show_desktop(notice)
        with (
            mock.patch("src.agents.reminders_io.shutil.which", return_value="/usr/bin/notify-send"),
            mock.patch("subprocess.run") as run,
        ):
            run.return_value = mock.Mock(returncode=0, stdout="", stderr="")
            show_desktop(notice)
            run.assert_called_once()
            argv = run.call_args[0][0]
            self.assertEqual(argv[0], "/usr/bin/notify-send")
            self.assertEqual(argv[-2:], ["Standup", "Starts at 09:00"])

    def test_status_error_clears_unavailable_on_recovery_and_keeps_refused_send(self) -> None:
        unavailable = "Linux notification service is unavailable: timeout"
        refused = "Linux notification service rejected delivery: no"
        self.assertIsNone(status_error(True, None, unavailable, probed=True))
        self.assertEqual(status_error(True, None, refused, probed=True), refused)
        self.assertEqual(status_error(True, "bus down", refused, probed=True), "bus down")
        self.assertIsNone(status_error(False, "bus down", unavailable, probed=True))
        self.assertTrue(service_unavailable("Cannot reach the Linux notification session bus: missing"))
        self.assertTrue(service_unavailable("The system does not allow notifications from Agent Assistants"))
        self.assertFalse(service_unavailable("Linux notification service returned an invalid notification ID"))

    def test_autostart_writes_and_removes_desktop_entry(self) -> None:
        import os
        import tempfile
        from pathlib import Path

        with tempfile.TemporaryDirectory(prefix="ca-autostart-test-") as tmp:
            autostart_dir = Path(tmp) / "autostart"
            with mock.patch.dict(os.environ, {"CA_AUTOSTART_DIR": str(autostart_dir)}):
                self.assertFalse(is_autostart_registered())
                self.assertTrue(apply_autostart(True, exec_cmd="/opt/bin/ca_dashboard"))
                desktop = autostart_desktop_path()
                self.assertTrue(desktop.is_file())
                self.assertTrue(is_autostart_registered())
                text = desktop.read_text(encoding="utf-8")
                self.assertIn("[Desktop Entry]", text)
                self.assertIn(f"/opt/bin/ca_dashboard {MINIMIZED_ARG}", text)
                self.assertIn("X-GNOME-Autostart-enabled=true", text)
                self.assertTrue(apply_autostart(False))
                self.assertFalse(desktop.exists())
                self.assertFalse(is_autostart_registered())
                # Idempotent remove
                self.assertTrue(apply_autostart(False))

    def test_dbus_probe_and_notify_against_isolated_bus(self) -> None:
        import shutil
        import subprocess
        import tempfile
        from pathlib import Path

        if not shutil.which("dbus-daemon") or not shutil.which("gdbus"):
            self.skipTest("dbus-daemon and gdbus are required")
        with tempfile.TemporaryDirectory(prefix="ca-dbus-test-") as tmp:
            conf = Path(tmp) / "bus.conf"
            conf.write_text(
                '<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>'
                '<policy context="default"><allow send_destination="*"/>'
                '<allow receive_sender="*"/><allow own="*"/></policy></busconfig>',
                encoding="utf-8",
            )
            proc = subprocess.Popen(
                ["dbus-daemon", "--nofork", "--print-address=1", f"--config-file={conf}"],
                stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL,
                text=True,
            )
            try:
                assert proc.stdout is not None
                address = proc.stdout.readline().strip()
                self.assertTrue(address)
                err = check_notification_service(bus_address=address, timeout=1.0)
                self.assertIsNotNone(err)
                self.assertIn("unavailable", err or "")
                with self.assertRaises(RuntimeError) as ctx:
                    show_desktop(
                        Notice(title="Call", body="<b>now</b>"),
                        bus_address=address,
                        timeout=1.0,
                        require_service=True,
                    )
                self.assertIn("rejected delivery", str(ctx.exception))
            finally:
                if proc.stdout is not None:
                    proc.stdout.close()
                proc.terminate()
                proc.wait(timeout=5)
