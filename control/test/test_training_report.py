"""Advisory training report card and Bradley-Terry checkpoint tournament (#553)."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.training import report, tournament
from src.shared.errors import JobError

FIXTURES = Path(__file__).resolve().parents[1] / "src" / "dashboard" / "training" / "fixtures"


def _rows(folder: Path) -> list[dict]:
    rows = []
    for line in (folder / "metrics.jsonl").read_text(encoding="utf-8").splitlines():
        rec = json.loads(line)
        if isinstance(rec, dict) and isinstance(rec.get("step"), int):
            rows.append(rec)
    return rows


class ReportCardTests(unittest.TestCase):
    def test_inclusive_cutoffs_and_large_loss_values(self):
        rows = [{"step": 0, "loss": 1.0}, {"step": 1, "loss": 0.6, "val_loss": 0.8}]
        card = report.card_from_rows(rows)
        self.assertEqual(card["learned"]["colour"], "yellow")
        self.assertEqual(card["overfit"]["colour"], "green")
        large = [{"step": i, "loss": x} for i, x in enumerate([10**400, 1e308, 1e308])]
        json.dumps(report.card_from_rows(large), allow_nan=False)
    def test_future_or_invalid_steps_cannot_supply_a_validation_comparison(self):
        rows = [{"step": 0, "val_loss": 0.1}, {"step": False, "loss": 0.2},
                {"step": 2, "loss": 0.1}, {"step": 1, "loss": 0.9}]
        card = report.card_from_rows(rows)
        self.assertEqual(card["overfit"]["colour"], "abstain")
        self.assertEqual(card["next"]["colour"], "abstain")
        self.assertIn("and loss", card["overfit"]["source"])
        self.assertEqual(report._series(rows, "loss"), [(1, 0.9), (2, 0.1)])

    def test_repeat_step_is_one_observation(self):
        rows = [{"step": 2, "loss": x} for x in (1, 0, 0, 0, 0)]
        self.assertEqual(report.learned_answer(rows)["colour"], "abstain")

    def test_tied_leaders_or_disconnected_ratings_do_not_separate(self):
        rows = [{"ci95": bounds} for bounds in ([1, 2], [0.8, 1.2], [-2, -1])]
        self.assertFalse(tournament._separated({"leaderboard": rows, "mle_exists": True}))
        rows[1]["ci95"] = [0.1, 0.9]
        self.assertFalse(tournament._separated({"leaderboard": rows, "mle_exists": False}))
        self.assertTrue(tournament._separated({"leaderboard": rows, "mle_exists": True}))

    def test_invalid_ballots_never_count_and_shuffle_preserves_intervals(self):
        items, picks = tournament.thirty_pick_fixture()
        with self.assertRaises(JobError):
            tournament.ranking(items, [{"winner": "unknown", "loser": items[0]}])
        self.assertEqual(tournament.ranking(items, picks), tournament.ranking(items, picks[::-1]))
        self.assertEqual(tournament.keep_drop(items, picks, limit=30)["picks"], 24)

    def test_toy_run_matches_hand_reading(self):
        card = report.card_from_folder(FIXTURES / "toy", name="toy")
        learned, overfit, nxt = card["learned"], card["overfit"], card["next"]
        # Hand reading: smoothed train drop 55.9% (>50%), val logged, gap negative.
        self.assertEqual(learned["answer"], "yes")
        self.assertEqual(learned["colour"], "green")
        self.assertIn("50%", learned["threshold"])
        self.assertIn("train_loss", learned["source"])
        self.assertTrue(learned["evidence"])
        self.assertEqual(overfit["answer"], "no")
        self.assertEqual(overfit["colour"], "green")
        self.assertNotEqual(overfit["answer"], report.NO_VAL)
        self.assertEqual(nxt["answer"], "inspect checkpoint samples")
        self.assertFalse(card["picks_winner"])
        self.assertIsNone(card.get("winner"))

    def test_recorded_complete_run_matches_hand_reading(self):
        card = report.card_from_folder(FIXTURES / "lora_complete", name="lora_complete")
        learned, overfit, nxt = card["learned"], card["overfit"], card["next"]
        # Hand reading: train 0.5 -> 0.4 -> 0.3, smoothed drop 20% (yellow); no val_loss.
        self.assertEqual(learned["answer"], "partly")
        self.assertEqual(learned["colour"], "yellow")
        self.assertEqual(overfit["answer"], "no validation loss logged")
        self.assertEqual(overfit["colour"], "abstain")
        self.assertNotEqual(overfit["colour"], "green")
        self.assertEqual(nxt["answer"], "log validation loss")
        self.assertNotEqual(nxt["colour"], "green")

    def test_recorded_partial_run_matches_hand_reading(self):
        card = report.card_from_folder(FIXTURES / "lora_partial", name="lora_partial")
        learned, overfit, nxt = card["learned"], card["overfit"], card["next"]
        # Hand reading: one train point, no val_loss.
        self.assertEqual(learned["colour"], "abstain")
        self.assertNotEqual(learned["colour"], "green")
        self.assertEqual(overfit["answer"], "no validation loss logged")
        self.assertEqual(overfit["colour"], "abstain")
        self.assertEqual(nxt["answer"], "insufficient evidence; capture these")
        self.assertNotEqual(nxt["colour"], "green")

    def test_never_green_without_data(self):
        empty = report.card_from_rows([], name="empty")
        for item in empty["answers"]:
            self.assertNotEqual(item["colour"], "green", item["question"])
        no_val = report.card_from_rows(
            [{"step": i, "train_loss": 1.0 - i * 0.1} for i in range(6)], name="no-val")
        self.assertEqual(no_val["overfit"]["answer"], "no validation loss logged")
        self.assertNotEqual(no_val["overfit"]["colour"], "green")
        self.assertNotEqual(no_val["next"]["colour"], "green")

    def test_card_for_named_run_reads_training_root(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name) / "training"
        run = root / "toy"
        run.mkdir(parents=True)
        (run / "metrics.jsonl").write_text(
            (FIXTURES / "toy" / "metrics.jsonl").read_text(encoding="utf-8"), encoding="utf-8")
        env = patch.dict(os.environ, {
            "ROGUE_PLAY_TRAINING_RUNS": str(root),
            "ROGUE_PLAY_HPO_RUNS": str(Path(tmp.name) / "hpo"),
        })
        env.start()
        self.addCleanup(env.stop)
        (Path(tmp.name) / "hpo").mkdir()
        card = report.card_for_run("toy")
        self.assertEqual(card["learned"]["colour"], "green")
        with self.assertRaises(JobError):
            report.card_for_run("../toy")


class TournamentTests(unittest.TestCase):
    def test_thirty_pick_replay_same_order_both_ways(self):
        items, picks = tournament.thirty_pick_fixture()
        self.assertEqual(len(picks), 30)
        replay = tournament.replay_both_ways(items, picks)
        self.assertTrue(replay["same"])
        self.assertEqual(replay["forward"], replay["backward"])
        self.assertEqual(replay["forward"][0], "ckpt-d")
        self.assertIsNone(replay["winner"])

    def test_ranking_never_picks_a_winner(self):
        items, picks = tournament.thirty_pick_fixture()
        board = tournament.ranking(items, picks)
        self.assertIsNone(board["winner"])
        self.assertFalse(board["picks_winner"])
        self.assertEqual(board["method"], "bradley-terry")
        self.assertIn("bt.py", board["source"])

    def test_keep_drop_is_advisory_and_uses_24_picks(self):
        items, picks = tournament.thirty_pick_fixture()
        verdict = tournament.keep_drop(items, picks, limit=24)
        self.assertEqual(verdict["limit"], 24)
        self.assertEqual(verdict["picks"], 24)
        self.assertIn(verdict["decision"], ("keep", "drop"))
        self.assertIsNone(verdict["winner"])
        self.assertFalse(verdict["picks_winner"])

    def test_live_tournament_records_picks_without_a_winner(self):
        tournament.start(["ckpt-a", "ckpt-b", "ckpt-c"])
        state = tournament.record_pick("ckpt-b", "ckpt-a")
        self.assertEqual(state["picks"][0]["winner"], "ckpt-b")
        self.assertIsNone(state["winner"])
        self.assertTrue(state["blind"])
        self.assertIsNotNone(state["next_pair"])


if __name__ == "__main__":
    unittest.main()
