"""FSRS scheduler and review queue: port of Second-Mind ``review/fsrs.rs`` and ``review/tests.rs``."""

from __future__ import annotations

import math
import unittest
from uuid import UUID, uuid4

from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import KnowledgeStore
from src.agents.review import cards, queue
from src.agents.review.fsrs import (
    AGAIN_DELAY_SECS,
    DAY,
    DEFAULT_WEIGHTS,
    CardState,
    Memory,
    Rating,
    Scheduler,
    retrievability,
)

NOW = 1_799_841_600.0
FSRS_NOW = 1_800_000_000.0


def close(a: float, b: float) -> bool:
    return abs(a - b) < 1e-6


class FsrsTests(unittest.TestCase):
    def test_retrievability_is_the_target_after_one_stability(self) -> None:
        self.assertTrue(close(retrievability(10.0, 10.0), 0.9))
        self.assertTrue(close(retrievability(0.0, 10.0), 1.0))
        self.assertLess(retrievability(30.0, 10.0), retrievability(20.0, 10.0))

    def test_new_card_uses_the_published_initial_values(self) -> None:
        scheduler = Scheduler()
        good = scheduler.grade(Memory.new_card(), FSRS_NOW, Rating.GOOD)
        self.assertTrue(close(good.memory.stability, 3.173))
        d0 = 7.1949 - math.exp(2.0 * 0.5345) + 1.0
        self.assertTrue(close(good.memory.difficulty, d0))
        self.assertEqual(good.memory.state, CardState.REVIEW)
        self.assertEqual(good.interval_days, 3.0)
        self.assertTrue(close(good.due, FSRS_NOW + 3.0 * DAY))
        self.assertFalse(good.lapse)

    def test_again_on_a_new_card_comes_back_after_a_short_wait(self) -> None:
        again = Scheduler().grade(Memory.new_card(), FSRS_NOW, Rating.AGAIN)
        self.assertEqual(again.memory.state, CardState.LEARNING)
        self.assertEqual(again.interval_days, 0.0)
        self.assertTrue(close(again.due, FSRS_NOW + AGAIN_DELAY_SECS))
        self.assertFalse(again.lapse)

    def test_intervals_rise_from_hard_to_easy(self) -> None:
        memory = Memory(CardState.REVIEW, 5.0, 5.0, FSRS_NOW - 5.0 * DAY)
        again, hard, good, easy = Scheduler().preview(memory, FSRS_NOW)
        self.assertEqual(again.interval_days, 0.0)
        self.assertLess(hard.interval_days, good.interval_days)
        self.assertLess(good.interval_days, easy.interval_days)
        self.assertGreater(good.memory.stability, memory.stability)

    def test_forgetting_a_review_card_is_a_lapse_and_lowers_stability(self) -> None:
        memory = Memory(CardState.REVIEW, 20.0, 5.0, FSRS_NOW - 20.0 * DAY)
        again = Scheduler().grade(memory, FSRS_NOW, Rating.AGAIN)
        self.assertTrue(again.lapse)
        self.assertEqual(again.memory.state, CardState.RELEARNING)
        self.assertLess(again.memory.stability, memory.stability)
        self.assertGreater(again.memory.difficulty, memory.difficulty)

    def test_higher_retention_means_shorter_intervals(self) -> None:
        loose = Scheduler(DEFAULT_WEIGHTS, 0.8)
        strict = Scheduler(DEFAULT_WEIGHTS, 0.97)
        self.assertLess(strict.interval_days(30.0), loose.interval_days(30.0))
        self.assertEqual(Scheduler().interval_days(30.0), 30.0)

    def test_difficulty_moves_with_the_grade_and_stays_in_range(self) -> None:
        scheduler = Scheduler()
        self.assertGreater(scheduler.next_difficulty(5.0, Rating.AGAIN), 5.0)
        self.assertLess(scheduler.next_difficulty(5.0, Rating.EASY), 5.0)
        self.assertLessEqual(scheduler.next_difficulty(10.0, Rating.AGAIN), 10.0)
        self.assertGreaterEqual(scheduler.next_difficulty(1.0, Rating.EASY), 1.0)

    def test_a_relearning_card_rated_good_the_same_day_returns_to_review(self) -> None:
        memory = Memory(CardState.RELEARNING, 2.0, 7.0, FSRS_NOW - AGAIN_DELAY_SECS)
        good = Scheduler().grade(memory, FSRS_NOW, Rating.GOOD)
        self.assertEqual(good.memory.state, CardState.REVIEW)
        self.assertGreaterEqual(good.interval_days, 1.0)
        self.assertFalse(good.lapse)


def note(store: KnowledgeStore, title: str, updated_at: float) -> UUID:
    return store.create_note(title, updated_at)


def card_at(store: KnowledgeStore, note_id: UUID, at: float) -> dict:
    return cards.create_card(store, note_id, at)


def lane_ids(result: dict, lane: str) -> list[UUID]:
    return [UUID(item["id"]) for item in result["items"] if item["lane"] == lane]


class QueueTests(unittest.TestCase):
    def setUp(self) -> None:
        self.store = KnowledgeStore()

    def q(self, now: float, query: dict | None = None) -> dict:
        return queue.get_queue(self.store, query, now, 0)

    def test_create_card_from_an_anchor_uses_its_excerpt_and_is_idempotent(self) -> None:
        n = note(self.store, "Attention", NOW)
        self.store.put_anchor(n, "def", "Attention is a weighted sum.")
        card = cards.create_card(self.store, n, NOW, anchor_slug="def")
        self.assertEqual(card["front"], "Attention")
        self.assertEqual(card["back"], "Attention is a weighted sum.")
        self.assertEqual(card["state"], "new")
        again = cards.create_card(self.store, n, NOW + 5.0, anchor_slug="def")
        self.assertEqual(again["id"], card["id"])
        self.assertEqual(len(cards.list_cards_for_note(self.store, n)), 1)
        card_at(self.store, n, NOW)
        self.assertEqual(len(cards.list_cards_for_note(self.store, n)), 2)

    def test_create_card_rejects_a_missing_note_or_anchor(self) -> None:
        with self.assertRaises(KnowledgeError) as caught:
            cards.create_card(self.store, uuid4(), NOW)
        self.assertEqual(caught.exception.kind, "not_found")
        n = note(self.store, "Note", NOW)
        with self.assertRaises(KnowledgeError):
            cards.create_card(self.store, n, NOW, anchor_slug="nope")

    def test_grading_logs_the_grade_and_schedules_the_card(self) -> None:
        card = card_at(self.store, note(self.store, "N", NOW), NOW)
        result = cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, NOW)
        self.assertEqual(result["card"]["state"], "review")
        self.assertEqual(result["card"]["reps"], 1)
        self.assertTrue(close(result["card"]["due"], NOW + 3.0 * DAY))
        logs = [row for row in self.store.review_logs if row.card_id == UUID(card["id"])]
        self.assertEqual(len(logs), 1)
        self.assertEqual(logs[0].rating, 3)
        self.assertEqual(logs[0].state_before, "new")
        self.assertEqual(lane_ids(self.q(NOW + 1.0), "recall"), [])
        self.assertEqual(lane_ids(self.q(NOW + 3.0 * DAY), "recall"), [UUID(card["id"])])

    def test_desired_retention_setting_changes_the_interval(self) -> None:
        card = card_at(self.store, note(self.store, "N", NOW), NOW)
        cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, NOW)
        later = NOW + 3.0 * DAY
        loose = cards.preview_card(self.store, UUID(card["id"]), later)[2]["interval_days"]
        settings = queue.get_settings(self.store)
        settings.desired_retention = 0.97
        queue.set_settings(self.store, settings)
        strict = cards.preview_card(self.store, UUID(card["id"]), later)[2]["interval_days"]
        self.assertLess(strict, loose)

    def test_a_card_that_lapses_eight_times_is_suspended_and_tagged_not_deleted(self) -> None:
        card = card_at(self.store, note(self.store, "N", NOW), NOW)
        now = NOW
        cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, now)
        leech_at = None
        for lapse in range(1, 9):
            now += 5.0 * DAY
            result = cards.grade_card(self.store, UUID(card["id"]), Rating.AGAIN, now)
            self.assertEqual(result["card"]["lapses"], lapse)
            if result["became_leech"]:
                leech_at = lapse
                break
            now += 600.0
            cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, now)
        self.assertEqual(leech_at, 8)
        stored = cards.get_card(self.store, UUID(card["id"]))
        self.assertTrue(stored["suspended"] and stored["leech"])
        self.assertEqual(lane_ids(self.q(now + 30.0 * DAY), "recall"), [])
        with self.assertRaises(KnowledgeError):
            cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, now)
        restored = cards.unsuspend_card(self.store, UUID(card["id"]))
        self.assertTrue(restored["leech"] and not restored["suspended"])
        self.assertEqual(lane_ids(self.q(now + 1_000.0), "recall"), [UUID(card["id"])])

    def test_suspend_and_bury_keep_a_card_out_of_the_queue(self) -> None:
        n = note(self.store, "N", NOW)
        card = card_at(self.store, n, NOW)
        self.assertEqual(lane_ids(self.q(NOW), "recall"), [UUID(card["id"])])
        cards.suspend_card(self.store, UUID(card["id"]))
        self.assertEqual(lane_ids(self.q(NOW), "recall"), [])
        self.assertEqual([c["id"] for c in cards.list_suspended_cards(self.store)], [card["id"]])
        cards.unsuspend_card(self.store, UUID(card["id"]))
        self.assertEqual(cards.list_suspended_cards(self.store), [])
        self.assertEqual(lane_ids(self.q(NOW), "recall"), [UUID(card["id"])])
        cards.bury(self.store, "recall", UUID(card["id"]), NOW, 0)
        self.assertEqual(lane_ids(self.q(NOW), "recall"), [])
        midnight = queue.day_start(NOW, 0) + DAY
        self.assertEqual(lane_ids(self.q(midnight - 1.0), "recall"), [])
        self.assertEqual(lane_ids(self.q(midnight), "recall"), [UUID(card["id"])])

    def test_daily_caps_limit_new_cards_and_reviews(self) -> None:
        settings = queue.get_settings(self.store)
        settings.new_per_day = 2
        settings.reviews_per_day = 1
        queue.set_settings(self.store, settings)
        card_list = [
            card_at(self.store, note(self.store, f"N{i}", NOW), NOW - 10.0 + i)
            for i in range(4)
        ]
        first = self.q(NOW)
        self.assertEqual(lane_ids(first, "recall"), [UUID(card_list[0]["id"]), UUID(card_list[1]["id"])])
        cards.grade_card(self.store, UUID(card_list[0]["id"]), Rating.GOOD, NOW)
        self.assertEqual(len(lane_ids(self.q(NOW + 1.0), "recall")), 1)
        cards.grade_card(self.store, UUID(card_list[1]["id"]), Rating.GOOD, NOW + 2.0)
        self.assertEqual(lane_ids(self.q(NOW + 3.0), "recall"), [])
        later = NOW + 10.0 * DAY
        due = [
            UUID(item["id"])
            for item in self.q(later)["items"]
            if item["card_state"] == "review"
        ]
        self.assertEqual(len(due), 1)

    def test_settings_have_the_provisional_defaults_and_validate(self) -> None:
        settings = queue.get_settings(self.store)
        self.assertEqual(settings.desired_retention, 0.90)
        self.assertEqual(settings.new_per_day, 20)
        self.assertEqual(settings.reviews_per_day, 200)
        self.assertEqual(settings.leech_lapses, 8)
        self.assertFalse(settings.strict)
        bad = queue.ReviewSettings(desired_retention=1.2)
        with self.assertRaises(KnowledgeError):
            queue.set_settings(self.store, bad)
        with self.assertRaises(KnowledgeError):
            queue.set_settings(self.store, queue.ReviewSettings(reminder_time="25:00"))
        changed = queue.ReviewSettings(strict=True, reminder_time=None, new_per_day=5)
        queue.set_settings(self.store, changed)
        got = queue.get_settings(self.store)
        self.assertTrue(got.strict)
        self.assertIsNone(got.reminder_time)
        self.assertEqual(got.new_per_day, 5)

    def test_old_notes_resurface_until_seen_within_the_daily_cap(self) -> None:
        old = note(self.store, "Old", NOW - 40.0 * DAY)
        older = note(self.store, "Older", NOW - 50.0 * DAY)
        note(self.store, "Fresh", NOW - 2.0 * DAY)
        self.assertEqual(lane_ids(self.q(NOW), "resurface"), [older, old])
        cards.mark_resurfaced_seen(self.store, older, NOW)
        self.assertEqual(lane_ids(self.q(NOW), "resurface"), [old])
        back = self.q(NOW + 31.0 * DAY)
        self.assertIn(older, lane_ids(back, "resurface"))
        settings = queue.get_settings(self.store)
        settings.resurface_per_day = 1
        queue.set_settings(self.store, settings)
        self.assertEqual(lane_ids(self.q(NOW), "resurface"), [])

    def test_burying_a_resurfaced_note_puts_it_off_until_tomorrow(self) -> None:
        old = note(self.store, "Old", NOW - 40.0 * DAY)
        cards.bury(self.store, "resurface", old, NOW, 0)
        self.assertEqual(lane_ids(self.q(NOW), "resurface"), [])
        self.assertEqual(lane_ids(self.q(queue.day_start(NOW, 0) + DAY), "resurface"), [old])

    def test_unblock_lane_is_empty_until_fed_and_dismiss_removes_items(self) -> None:
        self.assertEqual(lane_ids(self.q(NOW), "unblock"), [])
        idea = note(self.store, "Idea", NOW)
        failed = note(self.store, "Failed run", NOW)
        rid = cards.enqueue_revisit(self.store, idea, failed, "same loss spike", NOW)
        self.assertEqual(cards.enqueue_revisit(self.store, idea, failed, "again", NOW), rid)
        item = next(i for i in self.q(NOW)["items"] if i["lane"] == "unblock")
        self.assertEqual(UUID(item["id"]), rid)
        self.assertEqual(UUID(item["note_id"]), idea)
        self.assertEqual(item["target_title"], "Failed run")
        self.assertEqual(item["reason"], "same loss spike")
        cards.bury(self.store, "unblock", rid, NOW, 0)
        self.assertEqual(lane_ids(self.q(NOW), "unblock"), [])
        tomorrow = queue.day_start(NOW, 0) + DAY
        self.assertEqual(lane_ids(self.q(tomorrow), "unblock"), [rid])
        cards.dismiss_revisit(self.store, rid, tomorrow)
        self.assertEqual(lane_ids(self.q(tomorrow), "unblock"), [])
        self.assertEqual(len(cards.list_revisits(self.store)), 1)

    def test_lane_filter_and_ordering(self) -> None:
        old = note(self.store, "Old", NOW - 40.0 * DAY)
        card = card_at(self.store, note(self.store, "Card", NOW), NOW)
        only_recall = self.q(NOW, {"lanes": ["recall"]})
        self.assertTrue(all(i["lane"] == "recall" for i in only_recall["items"]))
        self.assertEqual(len(only_recall["items"]), 1)
        by_due = self.q(NOW)
        self.assertEqual(UUID(by_due["items"][0]["id"]), old)
        by_lane = self.q(NOW, {"order": "lane"})
        self.assertEqual(by_lane["items"][0]["id"], card["id"])
        self.assertEqual(UUID(by_lane["items"][1]["id"]), old)
        shuffled = self.q(NOW, {"order": "shuffle"})
        self.assertEqual(len(shuffled["items"]), 2)

    def test_quiet_mode_has_no_counts_and_strict_mode_does(self) -> None:
        card_at(self.store, note(self.store, "N", NOW), NOW)
        self.assertIsNone(self.q(NOW)["strict"])
        self.assertIsNone(queue.get_status(self.store, NOW, 0))
        settings = queue.get_settings(self.store)
        settings.strict = True
        queue.set_settings(self.store, settings)
        status = queue.get_status(self.store, NOW, 0)
        self.assertEqual(status["due_recall"], 1)
        self.assertEqual(status["reviewed_today"], 0)
        self.assertEqual(status["daily_target"], 20)

    def test_strict_reminder_fires_once_a_day_after_its_time_and_never_in_quiet_mode(self) -> None:
        card_at(self.store, note(self.store, "N", NOW), NOW)
        morning = queue.day_start(NOW, 0) + 10.0 * 3600.0
        self.assertIsNone(queue.reminder_notice(self.store, morning, 0))
        settings = queue.get_settings(self.store)
        settings.strict = True
        queue.set_settings(self.store, settings)
        early = queue.day_start(NOW, 0) + 8.0 * 3600.0
        self.assertIsNone(queue.reminder_notice(self.store, early, 0))
        notice = queue.reminder_notice(self.store, morning, 0)
        self.assertEqual(notice["body"], "1 card is ready when you are.")
        self.assertIsNotNone(queue.deliver_reminder(self.store, morning, 0))
        self.assertIsNone(queue.deliver_reminder(self.store, morning + 60.0, 0))

    def test_update_and_delete_card(self) -> None:
        card = card_at(self.store, note(self.store, "N", NOW), NOW)
        cards.grade_card(self.store, UUID(card["id"]), Rating.GOOD, NOW)
        updated = cards.update_card_text(self.store, UUID(card["id"]), "Q?", "A.", NOW + 1.0)
        self.assertEqual(updated["front"], "Q?")
        stored = cards.get_card(self.store, UUID(card["id"]))
        self.assertEqual(stored["back"], "A.")
        self.assertEqual(stored["reps"], 1)
        cards.delete_card(self.store, UUID(card["id"]))
        with self.assertRaises(KnowledgeError):
            cards.get_card(self.store, UUID(card["id"]))
        self.assertEqual(self.store.review_logs, [])

    def test_stored_weights_replace_the_defaults(self) -> None:
        self.assertEqual(queue.load_weights(self.store), DEFAULT_WEIGHTS)
        weights = list(DEFAULT_WEIGHTS)
        weights[2] = 5.0
        self.store.review_weights["default"] = weights
        self.assertEqual(queue.load_weights(self.store)[2], 5.0)

    def test_solver_fail_forces_again_and_pass_requires_hard_good_or_easy(self) -> None:
        card = card_at(self.store, note(self.store, "Drill Family", NOW), NOW)
        cid = UUID(card["id"])
        # Solver fail overrides even an Easy rating (and accepts None)
        res = cards.grade_card(self.store, cid, Rating.EASY, NOW, solver_passed=False)
        self.assertEqual(res["effective_rating"], Rating.AGAIN.value)
        self.assertTrue(res["forced_again"])
        self.assertEqual(res["card"]["state"], "learning")
        self.assertTrue(close(res["card"]["due"], NOW + AGAIN_DELAY_SECS))
        self.assertEqual(self.store.review_logs[-1].rating, 1)

        # Solver pass rejects Again and missing rating
        with self.assertRaises(KnowledgeError):
            cards.grade_card(self.store, cid, Rating.AGAIN, NOW + 60.0, solver_passed=True)
        with self.assertRaises(KnowledgeError):
            cards.grade_card(self.store, cid, None, NOW + 60.0, solver_passed=True)

        # Solver pass accepts Hard/Good/Easy
        passed = cards.grade_card(self.store, cid, Rating.HARD, NOW + 60.0, solver_passed=True)
        self.assertEqual(passed["effective_rating"], Rating.HARD.value)
        self.assertFalse(passed["forced_again"])
        self.assertEqual(self.store.review_logs[-1].rating, 2)

    def test_ensure_drill_family_cards_is_idempotent_per_anchor(self) -> None:
        fam = note(self.store, "DP Drills", NOW)
        drills = [
            {"anchor_slug": "knapsack-1", "front": "0/1 Knapsack", "back": "dp[w] = max(...)"},
            {"anchor_slug": "lis-1", "front": "LIS", "back": "patience sorting"},
        ]
        first = cards.ensure_drill_family_cards(self.store, fam, drills, NOW)
        second = cards.ensure_drill_family_cards(self.store, fam, drills, NOW + 10.0)
        self.assertEqual([c["id"] for c in first], [c["id"] for c in second])
        self.assertEqual([c["anchor_slug"] for c in cards.list_cards(self.store, fam)], ["knapsack-1", "lis-1"])


if __name__ == "__main__":
    unittest.main()
