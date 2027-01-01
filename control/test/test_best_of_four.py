from __future__ import annotations

import json
import os
import tempfile
import unittest
import urllib.request
from unittest.mock import patch

from src.dashboard.review.blind import best_of_four
from src.server import serve
from src.server.accounts import bootstrap_overseer
from src.server.routes import claims
from src.shared.errors import JobError


class BestOfFourTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        env = patch.dict(os.environ, {"ROGUE_PLAY_DATA": self._tmp.name,
                                      "CA_HOME": self._tmp.name + "/ca",
                                      "ROGUE_PLAY_HOT": self._tmp.name + "/hot"})
        env.start()
        self.addCleanup(env.stop)
        self.images = {f"run-{i}": {f"image-{i}.png": bytes([i]) * 20} for i in range(4)}
        self.t1 = {run: {file: True for file in files} for run, files in self.images.items()}
        get_run = patch.object(best_of_four.research_runs, "get_run",
                               side_effect=lambda run: {"t1": self.t1[run]})
        get_run.start()
        self.addCleanup(get_run.stop)
        image = patch.object(best_of_four.research_runs, "image_bytes",
                             side_effect=lambda run, file, which: self.images[run][file])
        image.start()
        self.addCleanup(image.stop)

    def payload(self) -> dict:
        return {
            "set_id": "set-a",
            "candidates": [
                {"run": f"run-{i}", "file": f"image-{i}.png", "recipe": f"recipe-{i}",
                 "seed": 100 + i, "scores": {"composite": 0.7 + i / 100}}
                for i in range(4)
            ],
        }

    def test_review_context_stays_private_and_follows_the_pick(self) -> None:
        for axes in ([], [" "], ["a", "a"], ["a", "b", "c"]):
            with self.assertRaises(JobError):
                best_of_four.create_sheet(dict(self.payload(), axes=axes))
        sheet = best_of_four.create_sheet(dict(self.payload(), axes=["palette", "shape"], card="test"))
        self.assertNotIn("axes", sheet)
        self.assertNotIn("card", sheet)
        best_of_four.record_pick({"sheet_id": sheet["sheet_id"], "reviewer": "test", "selected_slot": 2})
        row = json.loads(best_of_four.log_path().read_text())
        private = best_of_four._load_sheet(sheet["sheet_id"])
        self.assertEqual(private["context"]["axes"], ["palette", "shape"])
        self.assertEqual(private["context"]["card"], "test")
        self.assertEqual(private["order"], [c["seed"] - 100 for c in row["candidates"]])

    def test_sheet_hides_metadata_and_serves_permuted_images(self) -> None:
        with patch.object(best_of_four.secrets.SystemRandom, "shuffle",
                          side_effect=lambda order: order.__setitem__(slice(None), [2, 0, 3, 1])):
            public = best_of_four.create_sheet(self.payload())
        self.assertEqual(public["order"], [1, 2, 3, 4])
        self.assertNotIn("recipe", json.dumps(public))
        self.assertNotIn("seed", json.dumps(public))
        self.assertNotIn("run-0", json.dumps(public))
        self.assertEqual(best_of_four.image_bytes(public["sheet_id"], 1), self.images["run-2"]["image-2.png"])
        self.assertEqual(best_of_four.image_bytes(public["sheet_id"], 4), self.images["run-1"]["image-1.png"])

    def test_requires_four_distinct_t1_checked_images(self) -> None:
        bad = self.payload()
        bad["candidates"] = bad["candidates"][:3]
        with self.assertRaisesRegex(JobError, "exactly four"):
            best_of_four.create_sheet(bad)
        bad = self.payload()
        bad["candidates"][3] = bad["candidates"][0]
        with self.assertRaisesRegex(JobError, "distinct"):
            best_of_four.create_sheet(bad)
        self.t1["run-0"]["image-0.png"] = False
        with self.assertRaisesRegex(JobError, "T1-checked"):
            best_of_four.create_sheet(self.payload())

    def test_pick_appends_all_slot_scores_and_seals_sheet(self) -> None:
        public = best_of_four.create_sheet(self.payload())
        result = best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                           "selected_slot": 2})
        self.assertEqual(result["pick_count"], 1)
        lines = best_of_four.log_path().read_text().splitlines()
        self.assertEqual(len(lines), 1)
        row = json.loads(lines[0])
        self.assertEqual(row["type"], "rp-blind4-pick@1")
        self.assertEqual(row["selected_slot"], 2)
        self.assertEqual([c["slot"] for c in row["candidates"]], [1, 2, 3, 4])
        self.assertEqual(sorted(c["seed"] for c in row["candidates"]), [100, 101, 102, 103])
        self.assertTrue(all("recipe" in c and "scores" in c for c in row["candidates"]))
        with self.assertRaisesRegex(JobError, "already logged"):
            best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                      "selected_slot": 1})
        self.assertEqual(len(best_of_four.log_path().read_text().splitlines()), 1)

    def pick(self, slot: int, **extra) -> dict:
        public = best_of_four.create_sheet(self.payload())
        return best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                         "selected_slot": slot, **extra})

    def reasons(self, sheet_id: str, **extra) -> dict:
        return best_of_four.record_win_reasons({"sheet_id": sheet_id, "reviewer": "Cross", **extra})

    def test_win_reasons_are_offered_only_in_the_reply_to_a_logged_win(self) -> None:
        public = best_of_four.create_sheet(self.payload())
        self.assertNotIn("win_reasons", public)
        self.assertNotIn("win_reasons", best_of_four.next_sheet()["sheet"])
        win = best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                        "selected_slot": 2})
        self.assertEqual(win["win_reasons"], list(best_of_four.WIN_REASONS))
        self.assertNotIn("win_reasons", self.pick(0, reject_reason="anatomy"))

    def test_win_reasons_need_the_pick_to_be_logged_first(self) -> None:
        public = best_of_four.create_sheet(self.payload())
        with self.assertRaisesRegex(JobError, "after the pick is logged"):
            self.reasons(public["sheet_id"], reasons=["palette"])
        self.assertFalse(best_of_four.reasons_path().exists())

    def test_win_reasons_go_beside_the_pick_log_once(self) -> None:
        sheet_id = self.pick(3)["sheet_id"]
        before = best_of_four.log_path().read_bytes()
        reply = self.reasons(sheet_id, reasons=["hair", "palette"], note=" the braid ")
        self.assertEqual(reply, {"logged": True, "sheet_id": sheet_id})
        self.assertEqual(best_of_four.log_path().read_bytes(), before)
        row = json.loads(best_of_four.reasons_path().read_text())
        self.assertEqual((row["type"], row["reasons"], row["note"]),
                         ("blind4-win-reasons@1", ["palette", "hair"], "the braid"))
        with self.assertRaisesRegex(JobError, "already logged"):
            self.reasons(sheet_id, reasons=["drift"])
        self.assertEqual(len(best_of_four.reasons_path().read_text().splitlines()), 1)

    def test_win_reasons_are_refused_for_reject_all(self) -> None:
        sheet_id = self.pick(0, reject_reason="detail")["sheet_id"]
        with self.assertRaisesRegex(JobError, "winning pick"):
            self.reasons(sheet_id, reasons=["palette"])

    def test_incomplete_or_invalid_pick_is_not_a_win(self) -> None:
        sheet_id = best_of_four.create_sheet(self.payload())["sheet_id"]
        row = {"sheet_id": sheet_id, "reviewer": "Cross"}
        for fields in ({}, {"selected_slot": True}, {"selected_slot": 5}, {"selected_slot": "1"}):
            with self.subTest(fields=fields):
                best_of_four.log_path().write_text(json.dumps({**row, **fields}) + "\n")
                with self.assertRaisesRegex(JobError, "winning pick"):
                    self.reasons(sheet_id, reasons=["palette"])
        self.assertFalse(best_of_four.reasons_path().exists())

    def test_win_reasons_belong_to_the_reviewer_who_picked(self) -> None:
        sheet_id = self.pick(1)["sheet_id"]
        with self.assertRaisesRegex(JobError, "only the reviewer"):
            best_of_four.record_win_reasons({"sheet_id": sheet_id, "reviewer": "Someone",
                                             "reasons": ["palette"]})

    def test_win_reasons_are_validated(self) -> None:
        sheet_id = self.pick(1)["sheet_id"]
        for extra, message in [
            ({}, "at least one"),
            ({"reasons": []}, "at least one"),
            ({"reasons": ["prettier"]}, "distinct values"),
            ({"reasons": ["hair", "hair"]}, "distinct values"),
            ({"reasons": "hair"}, "distinct values"),
            ({"note": "x" * 201}, "one line"),
            ({"note": "two\nlines"}, "one line"),
        ]:
            with self.subTest(extra=extra), self.assertRaisesRegex(JobError, message):
                self.reasons(sheet_id, **extra)
        with self.assertRaisesRegex(JobError, "invalid sheet id"):
            self.reasons("../picks", reasons=["hair"])
        self.assertFalse(best_of_four.reasons_path().exists())
        self.assertTrue(self.reasons(sheet_id, note="only a note")["logged"])

    def test_a_pick_logged_before_win_reasons_existed_still_loads(self) -> None:
        public = best_of_four.create_sheet(self.payload())
        other = best_of_four.create_sheet(self.payload())
        old = {"type": "rp-blind4-pick@1", "recorded_at": "2026-11-01T10:00:00+00:00",
               "sheet_id": public["sheet_id"], "set_id": "set-a", "reviewer": "Cross",
               "selected_slot": 4, "reject_reason": None, "candidates": []}
        best_of_four.log_path().write_text(json.dumps(old, separators=(",", ":")) + "\n")
        self.assertEqual(best_of_four.progress(), {"picked": 1, "total": 2})
        self.assertEqual(best_of_four.next_sheet()["sheet"]["sheet_id"], other["sheet_id"])
        with self.assertRaisesRegex(JobError, "already logged"):
            best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                      "selected_slot": 1})
        self.assertTrue(self.reasons(public["sheet_id"], reasons=["signature"])["logged"])

    def test_reject_all_reason_is_required_and_validated(self) -> None:
        public = best_of_four.create_sheet(self.payload())
        with self.assertRaisesRegex(JobError, "valid reject_reason"):
            best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                      "selected_slot": 0})
        best_of_four.record_pick({"sheet_id": public["sheet_id"], "reviewer": "Cross",
                                  "selected_slot": 0, "reject_reason": "anatomy"})
        row = json.loads(best_of_four.log_path().read_text())
        self.assertEqual(row["reject_reason"], "anatomy")

    def test_http_round_trip(self) -> None:
        headers = {"Authorization": "Bearer " + bootstrap_overseer("test-overseer")}
        server = serve("127.0.0.1", 0)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        host, port = server.server_address[:2]
        base = f"http://{host}:{port}"
        request = urllib.request.Request(
            f"{base}/blind4/sheet", data=json.dumps(self.payload()).encode(), method="POST",
            headers={**headers, "Content-Type": "application/json"})
        with urllib.request.urlopen(request) as response:
            self.assertEqual(response.status, 201)
            sheet = json.load(response)
        with urllib.request.urlopen(urllib.request.Request(
                f"{base}/blind4/image?sheet={sheet['sheet_id']}&slot=1", headers=headers)) as response:
            self.assertEqual(response.headers["Content-Type"], "image/png")
            self.assertEqual(len(response.read()), 20)
        pick = {"sheet_id": sheet["sheet_id"], "reviewer": "Cross", "selected_slot": 3}
        request = urllib.request.Request(
            f"{base}/blind4/pick", data=json.dumps(pick).encode(), method="POST",
            headers={**headers, "Content-Type": "application/json"})
        with urllib.request.urlopen(request) as response:
            self.assertEqual(response.status, 201)
            self.assertEqual(json.load(response)["selected_slot"], 3)
        reasons = {"sheet_id": sheet["sheet_id"], "reviewer": "Cross", "reasons": ["silhouette"]}
        request = urllib.request.Request(
            f"{base}/blind4/reasons", data=json.dumps(reasons).encode(), method="POST",
            headers={**headers, "Content-Type": "application/json"})
        with urllib.request.urlopen(request) as response:
            self.assertEqual(response.status, 201)
            self.assertEqual(json.load(response), {"logged": True, "sheet_id": sheet["sheet_id"]})

    def test_routes_are_claimed(self) -> None:
        self.assertTrue(claims("POST", "/blind4/sheet"))
        self.assertTrue(claims("GET", "/blind4/image"))
        self.assertTrue(claims("POST", "/blind4/pick"))
        self.assertTrue(claims("POST", "/blind4/reasons"))
        self.assertFalse(claims("GET", "/blind4/reasons"))
        self.assertFalse(claims("GET", "/blind4/pick"))


if __name__ == "__main__":
    unittest.main()
