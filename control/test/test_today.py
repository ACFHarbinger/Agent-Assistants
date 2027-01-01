"""Today routes: habits, inbox, task status, card grade, Lisbon 04:00 day."""

from __future__ import annotations

import os
from datetime import datetime
from unittest.mock import patch
from zoneinfo import ZoneInfo

from src.agents.planner.store import open_store, reset_stores
from src.agents.review import cards
from src.dashboard import time_log
from src.dashboard.today.day import habit_day_iso
from src.dashboard.today.habits import drop_habit_cache, reset_habits, store_path

from support import ServerCase

LISBON = ZoneInfo("Europe/Lisbon")
# 2026-12-30 is WET (UTC+0).
BEFORE_START = datetime(2026, 12, 30, 3, 30, tzinfo=LISBON).timestamp()
AT_START = datetime(2026, 12, 30, 4, 0, tzinfo=LISBON).timestamp()
NOON = datetime(2026, 12, 30, 12, 0, tzinfo=LISBON).timestamp()


class TodayRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        data = self.home / "rp-data"
        data.mkdir()
        env_patch = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(data)}, clear=False)
        env_patch.start()
        self.addCleanup(env_patch.stop)
        reset_stores()
        reset_habits()
        self.start()

    def test_habit_day_starts_at_0400_lisbon(self) -> None:
        self.assertEqual(habit_day_iso(BEFORE_START), "2026-12-29")
        self.assertEqual(habit_day_iso(AT_START), "2026-12-30")
        status, _, body = self.call("GET", f"/today?now={BEFORE_START}")
        self.assertEqual(status, 200, body)
        self.assertEqual(body["timezone"], "Europe/Lisbon")
        self.assertEqual(body["day_start"], "04:00")
        self.assertEqual(body["day"], "2026-12-29")
        status, _, later = self.call("GET", f"/today?now={AT_START}")
        self.assertEqual(status, 200, later)
        self.assertEqual(later["day"], "2026-12-30")

    def test_four_binary_habits_and_checkin(self) -> None:
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        ids = [row["id"] for row in body["habits"]]
        self.assertEqual(ids, ["sleep", "walk", "outside", "exercise"])
        self.assertTrue(all(row["measure"] == "binary" for row in body["habits"]))
        self.assertTrue(all(row["done"] is False for row in body["habits"]))
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        self.assertTrue(checked["done"])
        status, _, again = self.call("GET", f"/today?now={NOON}")
        walk = next(row for row in again["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        status, _, cleared = self.call(
            "POST", "/today/habits/walk/checkin", {"done": False, "now": NOON}
        )
        self.assertEqual(status, 200, cleared)
        self.assertFalse(cleared["done"])

    def test_checkin_before_0400_stays_on_previous_habit_day(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": BEFORE_START}
        )
        self.assertEqual(status, 200, checked)
        self.assertEqual(checked["day"], "2026-12-29")
        status, _, morning = self.call("GET", f"/today?now={AT_START}")
        sleep = next(row for row in morning["habits"] if row["id"] == "sleep")
        self.assertFalse(sleep["done"])
        status, _, previous = self.call("GET", f"/today?now={BEFORE_START}")
        sleep_prev = next(row for row in previous["habits"] if row["id"] == "sleep")
        self.assertTrue(sleep_prev["done"])

    def test_inbox_capture_and_task_status(self) -> None:
        status, _, created = self.call("POST", "/today/inbox", {"title": "Buy milk", "now": NOON})
        self.assertEqual(status, 200, created)
        self.assertEqual(created["title"], "Buy milk")
        self.assertIsNone(created["parent"])
        status, _, today = self.call("GET", f"/today?now={NOON}")
        self.assertEqual([row["title"] for row in today["inbox"]], ["Buy milk"])
        status, _, changed = self.call(
            "POST",
            f"/today/tasks/{created['id']}/status",
            {"status": "done", "now": NOON + 1},
        )
        self.assertEqual(status, 200, changed)
        self.assertEqual(changed["outcome"], "applied")
        self.assertEqual(changed["item"]["status"], "done")
        status, _, after = self.call("GET", f"/today?now={NOON + 1}")
        self.assertEqual(after["inbox"], [])

    def test_committed_task_appears_on_today(self) -> None:
        store = open_store()
        item = __import__("src.agents.planner.items", fromlist=["create"]).create(
            store, "task", "Ship notes", None, 0, NOON
        )
        from uuid import UUID

        from src.agents.planner import items as planner_items
        from src.agents.planner.calendar import Schedule

        planner_items.set_schedule(
            store,
            UUID(item["id"]),
            Schedule(starts_at=None, ends_at=None, due_at=NOON, all_day=False, tz="Europe/Lisbon"),
        )
        status, _, today = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, today)
        self.assertEqual([row["title"] for row in today["tasks"]], ["Ship notes"])

    def test_card_grade_and_drill_solver_rules(self) -> None:
        store = open_store()
        note_id = store.create_note("Lean drills", NOON)
        store.put_anchor(note_id, "and-intro", "Prove A /\\ B.")
        regular_note = store.create_note("Attention", NOON)
        regular = cards.create_card(store, regular_note, NOON, front="What is attention?")
        drill = cards.create_card(
            store, note_id, NOON, anchor_slug="and-intro", front="Prove A /\\ B."
        )
        status, _, today = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, today)
        by_id = {row["id"]: row for row in today["cards"]}
        self.assertIn(regular["id"], by_id)
        self.assertIn(drill["id"], by_id)
        self.assertTrue(by_id[drill["id"]]["drill"])
        self.assertFalse(by_id[regular["id"]]["drill"])

        status, _, graded = self.call(
            "POST",
            f"/today/cards/{regular['id']}/grade",
            {"rating": 3, "now": NOON},
        )
        self.assertEqual(status, 200, graded)
        self.assertEqual(graded["card"]["state"], "review")

        status, _, refused = self.call(
            "POST",
            f"/today/cards/{drill['id']}/grade",
            {"solver": "pass", "rating": 1, "now": NOON},
        )
        self.assertEqual(status, 400, refused)

        status, _, failed = self.call(
            "POST",
            f"/today/cards/{drill['id']}/grade",
            {"solver": "fail", "rating": 4, "now": NOON},
        )
        self.assertEqual(status, 200, failed)
        self.assertEqual(failed["card"]["last_review"], NOON)
        log = store.review_logs[-1]
        self.assertEqual(log.rating, 1)

        later_note = store.create_note("Opt drills", NOON)
        store.put_anchor(later_note, "lp-1", "Write the LP.")
        passed_card = cards.create_card(
            store, later_note, NOON, anchor_slug="lp-1", front="Write the LP."
        )
        status, _, passed = self.call(
            "POST",
            f"/today/cards/{passed_card['id']}/grade",
            {"solver": "pass", "rating": 3, "now": NOON},
        )
        self.assertEqual(status, 200, passed)
        self.assertEqual(store.review_logs[-1].rating, 3)

    def test_unknown_habit_is_404(self) -> None:
        status, _, body = self.call(
            "POST", "/today/habits/coffee/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 404, body)

    def test_checkin_survives_simulated_restart(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        self.assertTrue(store_path().is_file())
        drop_habit_cache()
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        walk = next(row for row in body["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        self.assertEqual(walk["outcome"], "done")

    def test_week_shows_current_habit_week_without_inventing_empty_days(self) -> None:
        status, _, checked = self.call(
            "POST", "/today/habits/sleep/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        week = body["week"]
        # 2026-12-30 is a Wednesday; the Lisbon habit week starts Sunday 2026-12-27.
        self.assertEqual(week["start"], "2026-12-27")
        self.assertEqual(week["end"], "2027-01-02")
        self.assertEqual(len(week["days"]), 7)
        self.assertEqual(
            [row["day"] for row in week["days"]],
            [
                "2026-12-27",
                "2026-12-28",
                "2026-12-29",
                "2026-12-30",
                "2026-12-31",
                "2027-01-01",
                "2027-01-02",
            ],
        )
        by_day = {row["day"]: row["habits"] for row in week["days"]}
        self.assertEqual(by_day["2026-12-27"], [])
        self.assertEqual(by_day["2026-12-28"], [])
        self.assertEqual(by_day["2026-12-29"], [])
        self.assertEqual(
            by_day["2026-12-30"],
            [
                {
                    "id": "sleep",
                    "title": "Sleep",
                    "day": "2026-12-30",
                    "done": True,
                    "outcome": "done",
                }
            ],
        )
        self.assertEqual(by_day["2026-12-31"], [])
        self.assertEqual(by_day["2027-01-01"], [])
        self.assertEqual(by_day["2027-01-02"], [])

    def test_hours_week_reads_the_time_log_without_inventing_empty_days(self) -> None:
        time_log.save_day(
            {
                "date": "2026-12-30",
                "hand_minutes": 90,
                "delegated_minutes": 40,
                "note": "card sketches",
            }
        )
        status, _, body = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, body)
        for key in (
            "day",
            "timezone",
            "day_start",
            "habits",
            "week",
            "inbox",
            "tasks",
            "cards",
        ):
            self.assertIn(key, body)
        hours = body["hours"]
        self.assertEqual(hours["start"], "2026-12-27")
        self.assertEqual(hours["end"], "2027-01-02")
        self.assertEqual(len(hours["days"]), 7)
        by_date = {row["date"]: row for row in hours["days"]}
        self.assertEqual(by_date["2026-12-27"], {"date": "2026-12-27", "recorded": False})
        self.assertNotIn("hand_minutes", by_date["2026-12-27"])
        self.assertNotIn("delegated_minutes", by_date["2026-12-28"])
        recorded = by_date["2026-12-30"]
        self.assertTrue(recorded["recorded"])
        self.assertEqual(recorded["hand_minutes"], 90)
        self.assertEqual(recorded["delegated_minutes"], 40)
        self.assertEqual(hours["totals"]["recorded_days"], 1)
        self.assertEqual(hours["totals"]["hand_minutes"], 90)
        self.assertEqual(hours["totals"]["delegated_minutes"], 40)
        self.assertEqual(body["week"]["start"], hours["start"])

        status, _, checked = self.call(
            "POST", "/today/habits/walk/checkin", {"done": True, "now": NOON}
        )
        self.assertEqual(status, 200, checked)
        status, _, again = self.call("GET", f"/today?now={NOON}")
        self.assertEqual(status, 200, again)
        walk = next(row for row in again["habits"] if row["id"] == "walk")
        self.assertTrue(walk["done"])
        self.assertEqual(again["hours"]["days"][3]["hand_minutes"], 90)

    def test_ca_planner_and_review_still_serve(self) -> None:
        status, _, item = self.call(
            "POST", "/ca/planner/items", {"kind": "task", "title": "Keep AA store", "now": NOON}
        )
        self.assertEqual(status, 200, item)
        note_id = str(open_store().create_note("Keep review", NOON))
        status, _, card = self.call("POST", "/ca/review/cards", {"note_id": note_id, "now": NOON})
        self.assertEqual(status, 200, card)
        status, _, queue = self.call("GET", f"/ca/review/queue?now={NOON}&utc_offset_secs=0")
        self.assertEqual(status, 200, queue)
        self.assertTrue(any(row["id"] == card["id"] for row in queue["items"]))
