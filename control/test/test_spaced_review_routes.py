"""HTTP routes for the spaced-repetition queue (``/ca/review``)."""

from __future__ import annotations

from src.agents.planner.store import open_store
from src.agents.review.fsrs import DAY

from support import ServerCase

NOW = 1_799_841_600.0


class SpacedReviewRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()
        self.note_id = str(open_store().create_note("Attention", NOW))

    def test_create_grade_and_queue(self) -> None:
        status, _, card = self.call(
            "POST", "/ca/review/cards",
            {"note_id": self.note_id, "now": NOW},
        )
        self.assertEqual(status, 200, card)
        self.assertEqual(card["state"], "new")
        status, _, queue = self.call("GET", f"/ca/review/queue?now={NOW}&utc_offset_secs=0")
        self.assertEqual(status, 200, queue)
        self.assertEqual(queue["items"][0]["id"], card["id"])
        status, _, graded = self.call(
            "POST", f"/ca/review/cards/{card['id']}/grade",
            {"rating": 3, "now": NOW},
        )
        self.assertEqual(status, 200, graded)
        self.assertEqual(graded["card"]["state"], "review")
        later = NOW + 3.0 * DAY
        status, _, due = self.call("GET", f"/ca/review/queue?now={later}&lanes=recall")
        self.assertEqual([item["id"] for item in due["items"]], [card["id"]])

    def test_settings_round_trip(self) -> None:
        status, _, settings = self.call("GET", "/ca/review/settings")
        self.assertEqual(status, 200)
        self.assertEqual(settings["new_per_day"], 20)
        status, _, changed = self.call(
            "PUT", "/ca/review/settings",
            {"strict": True, "new_per_day": 5, "reminder_time": None},
        )
        self.assertEqual(status, 200, changed)
        self.assertTrue(changed["strict"])
        self.assertEqual(changed["new_per_day"], 5)
        self.assertIsNone(changed["reminder_time"])

    def test_family_is_not_media_review(self) -> None:
        from src.agents.routes import all_routes

        paths = {(row.method, row.path) for row in all_routes()}
        self.assertIn(("GET", "/ca/review/queue"), paths)
        self.assertNotIn(("GET", "/review"), {(r.method, r.path) for r in all_routes() if r.path == "/review"})

    def test_cards_list_and_drill_grade_rules_over_http(self) -> None:
        status, _, card = self.call("POST", "/ca/review/cards", {"note_id": self.note_id, "now": NOW})
        self.assertEqual(status, 200, card)
        cid = card["id"]
        status, _, listed = self.call("GET", f"/ca/review/cards?note_id={self.note_id}")
        self.assertEqual(status, 200, listed)
        self.assertEqual([c["id"] for c in listed], [cid])

        # Solver fail forces Again even when rating is omitted or Easy
        status, _, failed = self.call(
            "POST", f"/ca/review/cards/{cid}/grade", {"solver_passed": False, "rating": 4, "now": NOW}
        )
        self.assertEqual(status, 200, failed)
        self.assertEqual(failed["effective_rating"], 1)
        self.assertTrue(failed["forced_again"])

        # Solver pass rejects Again (1) and missing rating
        status, _, bad1 = self.call(
            "POST", f"/ca/review/cards/{cid}/grade", {"solver_passed": True, "rating": 1, "now": NOW + 60.0}
        )
        self.assertEqual(status, 400, bad1)
        status, _, bad2 = self.call(
            "POST", f"/ca/review/cards/{cid}/grade", {"solver_passed": True, "now": NOW + 60.0}
        )
        self.assertEqual(status, 400, bad2)

        # Solver pass accepts Good (3)
        status, _, ok = self.call(
            "POST", f"/ca/review/cards/{cid}/grade", {"solver_passed": True, "rating": 3, "now": NOW + 60.0}
        )
        self.assertEqual(status, 200, ok)
        self.assertEqual(ok["effective_rating"], 3)
        self.assertFalse(ok["forced_again"])
