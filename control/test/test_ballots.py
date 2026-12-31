"""Tests for the Native Ballot & Review Hub routes (UI-OVERHAUL-02 / #637)."""

from __future__ import annotations

import http.client
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch

from src.dashboard.review import ballots
from src.server import serve
from src.shared.errors import JobError

_PNG_1X1 = (
    b"\x89PNG\r\n\x1a\n"
    b"\x00\x00\x00\rIHDR\x00\x00\x00\x01\x00\x00\x00\x01\x08\x02\x00\x00\x00\x90wS\xde"
    b"\x00\x00\x00\x0cIDATx\x9cc\xf8\xcf\xc0\x00\x00\x03\x01\x01\x00\x18\xdd\x8d\xb0"
    b"\x00\x00\x00\x00IEND\xaeB`\x82"
)


class BallotHubTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.env_patch = patch.dict(
            os.environ,
            {"ROGUE_PLAY_DATA": str(self.data), "ROGUE_PLAY_BALLOT_ROOTS": ""},
            clear=False,
        )
        self.env_patch.start()

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def test_empty_root_returns_graceful_empty_hub(self) -> None:
        res = ballots.list_ballots()
        self.assertEqual(res["total_ballots"], 0)
        self.assertEqual(res["ballots"], [])
        self.assertEqual(len(res["families"]), 5)
        kinds = {f["kind"] for f in res["families"]}
        self.assertEqual(
            kinds,
            {
                "card_bakeoff",
                "identity_pilot",
                "same_char_trial",
                "tag_proposals",
                "answer_first",
            },
        )

    def test_all_four_families_discover_vote_image_and_export(self) -> None:
        sources = self.data / "ballots" / "sources"
        # 1. Card-screen bake-off (tags arm, verifying blind key is stripped)
        cards_dir = sources / "cards"
        review_dir = cards_dir / "review"
        review_dir.mkdir(parents=True)
        (review_dir / "slot1A.png").write_bytes(_PNG_1X1)
        (review_dir / "slot1B.png").write_bytes(_PNG_1X1)
        (cards_dir / "tags.key.json").write_text(
            json.dumps({
                "id": "sheet-tags-1",
                "recipes": {"old": "secret-old", "new": "secret-new"},
                "pairs": [
                    {"id": "slot1", "brief": "anchor", "new_side": "B"},
                ],
            }),
            encoding="utf-8",
        )

        # 2. Identity pilot (#477)
        id_dir = sources / "identity"
        id_dir.mkdir(parents=True)
        (id_dir / "a.png").write_bytes(_PNG_1X1)
        (id_dir / "b.png").write_bytes(_PNG_1X1)
        (id_dir / "identity_pilot.json").write_text(
            json.dumps({
                "id": "pilot-1",
                "pairs": [
                    {"id": 0, "stratum": "outfit", "split": "fit", "left": "a.png", "right": "b.png"},
                ],
            }),
            encoding="utf-8",
        )

        # 3. Same-character 30-question trial (#521)
        sc_dir = sources / "same_char"
        sc_dir.mkdir(parents=True)
        (sc_dir / "lock.png").write_bytes(_PNG_1X1)
        (sc_dir / "view1.png").write_bytes(_PNG_1X1)
        (sc_dir / "same_char_trial.json").write_text(
            json.dumps([
                {
                    "sheet": "character-1",
                    "lock": "lock.png",
                    "lock_sha256": "a" * 64,
                    "views": [
                        {
                            "id": "character-1:aaa:bbb",
                            "view": "neutral_front",
                            "path": "view1.png",
                            "sha256": "b" * 64,
                            "same": None,
                        }
                    ],
                }
            ]),
            encoding="utf-8",
        )

        # 4. Tag-proposal labeling (#516)
        tp_dir = sources / "tag_proposals"
        tp_dir.mkdir(parents=True)
        (tp_dir / "lock.png").write_bytes(_PNG_1X1)
        (tp_dir / "ca-tags.json").write_text(
            json.dumps([
                {
                    "sheet": "character-2",
                    "lock": "lock.png",
                    "suggestions": [
                        {"tag": "blue_hair", "field": "hair", "slot": "identity", "score": 0.88, "checked": True},
                    ],
                }
            ]),
            encoding="utf-8",
        )

        listing = ballots.list_ballots()
        self.assertEqual(listing["total_ballots"], 4)
        by_kind = {b["kind"]: b for b in listing["ballots"]}
        self.assertEqual(
            set(by_kind),
            {"card_bakeoff", "identity_pilot", "same_char_trial", "tag_proposals"},
        )

        # Card bake-off: blind key must NOT leak, image serving works, vote persists to JSONL
        card_slug = by_kind["card_bakeoff"]["slug"]
        card = ballots.get_ballot(card_slug)
        self.assertEqual(len(card["items"]), 1)
        item = card["items"][0]
        self.assertNotIn("new_side", item)
        self.assertNotIn("recipes", card)
        self.assertEqual(item["targets"], {"prop": "anchor and shield", "colour": "sapphire"})
        raw, ctype = ballots.get_image(card_slug, {"item": ["slot1"], "side": ["a"]})
        self.assertEqual(ctype, "image/png")
        self.assertEqual(raw, _PNG_1X1)

        res = ballots.record_vote(
            card_slug,
            {
                "item_id": "slot1",
                "choice": "A",
                "Aprop": "yes",
                "Acolour": "yes",
                "Bprop": "no",
                "Bcolour": "yes",
                "reviewer": "overseer",
            },
        )
        self.assertEqual(res["voted"], 1)
        self.assertEqual(res["remaining"], 0)
        self.assertEqual(res["status"], "complete")

        exp = ballots.export_ballot(card_slug)
        exported = json.loads(Path(exp["export_path"]).read_text(encoding="utf-8"))
        self.assertEqual(exported["id"], "sheet-tags-1")
        self.assertEqual(exported["votes"]["slot1"]["pick"], "A")
        self.assertEqual(exported["votes"]["slot1"]["Aprop"], "yes")

        # Same-character trial vote + export
        sc_slug = by_kind["same_char_trial"]["slug"]
        ballots.record_vote(sc_slug, {"item_id": "character-1:aaa:bbb", "choice": "same"})
        sc_exp = ballots.export_ballot(sc_slug)
        sc_data = json.loads(Path(sc_exp["export_path"]).read_text(encoding="utf-8"))
        self.assertEqual(sc_data, {"character-1:aaa:bbb": True})

        # Tag-proposal vote + export
        tp_slug = by_kind["tag_proposals"]["slug"]
        ballots.record_vote(
            tp_slug,
            {"item_id": "character-2:hair:blue_hair", "choice": "accurate", "include_in_draft": True},
        )
        tp_exp = ballots.export_ballot(tp_slug)
        tp_data = json.loads(Path(tp_exp["export_path"]).read_text(encoding="utf-8"))
        self.assertEqual(tp_data["labels"]["character-2:hair:blue_hair"], "accurate")
        self.assertTrue(tp_data["draft_choices"]["character-2:hair:blue_hair"])

    def test_invalid_vote_and_missing_ballot_errors(self) -> None:
        with self.assertRaises(JobError) as ctx:
            ballots.get_ballot("does-not-exist")
        self.assertEqual(ctx.exception.status, 404)

        with self.assertRaises(JobError) as ctx2:
            ballots.get_ballot("../escape")
        self.assertEqual(ctx2.exception.status, 400)

    def test_answer_first_gate_conceals_until_submitted_and_persists_over_http(self) -> None:
        sources = self.data / "ballots" / "sources" / "design_gate"
        sources.mkdir(parents=True)
        (sources / "answer_first.json").write_text(
            json.dumps({
                "id": "design-gate-1",
                "kind": "answer_first",
                "title": "HITL-DASH Design Questions",
                "issue": "#642",
                "items": [
                    {
                        "item_id": "q-gate",
                        "label": "Gate Semantics",
                        "category": "design_question",
                        "prompt": "Should agent proposals stay hidden on the wire until Cross submits?",
                        "context": "Goal: avoid anchoring bias during design review.",
                        # Attempted pre-fill in source manifest must be ignored.
                        "human_answer": "auto-filled-should-not-appear",
                        "agent_proposals": [
                            {
                                "option_id": "opt-a",
                                "agent": "Claude Cross",
                                "answer": "Withhold proposals in GET /ballots/{slug} until JSONL has human_answer.",
                                "rationale": "Prevents inspecting network payloads before answering.",
                            },
                            {
                                "option_id": "opt-b",
                                "agent": "Grok Cross",
                                "answer": "Allow empty quick-reveal when urgent.",
                                "rationale": "Faster triage, weaker anchoring protection.",
                            },
                        ],
                    }
                ],
            }),
            encoding="utf-8",
        )

        hot = self.root / "hot"
        playtests = self.root / "playtests"
        with patch.dict(
            os.environ,
            {
                "ROGUE_PLAY_HOT": str(hot),
                "ROGUE_PLAY_PLAYTESTS_DIR": str(playtests),
            },
            clear=False,
        ):
            server = serve(port=0, catalog_bridge=MagicMock())
            self.addCleanup(server.server_close)
            self.addCleanup(server.shutdown)

            def req(method: str, path: str, body: dict | None = None) -> tuple[int, dict]:
                conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=15)
                try:
                    raw = None if body is None else json.dumps(body).encode("utf-8")
                    headers = {"Content-Type": "application/json"} if raw is not None else {}
                    conn.request(method, path, body=raw, headers=headers)
                    resp = conn.getresponse()
                    return resp.status, json.loads(resp.read().decode("utf-8"))
                finally:
                    conn.close()

            status, listing = req("GET", "/ballots")
            self.assertEqual(status, 200)
            self.assertEqual(listing["total_ballots"], 1)
            slug = listing["ballots"][0]["slug"]

            # 1. Before answer submission: proposals concealed & human_answer is empty
            status, detail = req("GET", f"/ballots/{slug}")
            self.assertEqual(status, 200)
            self.assertTrue(detail["answer_first"])
            item = detail["items"][0]
            self.assertTrue(item["answer_first"])
            self.assertFalse(item["revealed"])
            self.assertEqual(item["human_answer"], "")
            self.assertEqual(item["sealed_proposal_count"], 2)
            self.assertEqual(item["agent_proposals"], [])

            # 2. Blank / whitespace-only answer is rejected
            status, err = req(
                "POST",
                f"/ballots/{slug}/vote",
                {"item_id": "q-gate", "action": "answer", "human_answer": "   "},
            )
            self.assertEqual(status, 400)
            self.assertIn("empty", err["error"].lower())

            # 3. Voting before submitting own answer is rejected
            status, err_vote = req(
                "POST",
                f"/ballots/{slug}/vote",
                {"item_id": "q-gate", "choice": "mine"},
            )
            self.assertEqual(status, 400)
            self.assertIn("answer", err_vote["error"].lower())

            # 4. Submitting non-empty own answer persists & reveals agent proposals
            own = "Keep proposals withheld server-side until a non-empty answer is persisted."
            status, reveal = req(
                "POST",
                f"/ballots/{slug}/vote",
                {
                    "item_id": "q-gate",
                    "action": "answer",
                    "human_answer": own,
                    "reviewer": "cross",
                },
            )
            self.assertEqual(status, 200)
            self.assertTrue(reveal["ok"])
            self.assertTrue(reveal["revealed"])
            self.assertEqual(reveal["item"]["human_answer"], own)
            self.assertEqual(len(reveal["item"]["agent_proposals"]), 2)
            self.assertEqual(reveal["item"]["agent_proposals"][0]["agent"], "Claude Cross")
            self.assertEqual(reveal["voted"], 0)

            # 5. Reloading GET /ballots/{slug} keeps answer + revealed proposals
            status, reloaded = req("GET", f"/ballots/{slug}")
            self.assertEqual(status, 200)
            self.assertTrue(reloaded["items"][0]["revealed"])
            self.assertEqual(reloaded["items"][0]["human_answer"], own)
            self.assertEqual(len(reloaded["items"][0]["agent_proposals"]), 2)

            # 6. Voting after reveal succeeds and exports cleanly
            status, voted = req(
                "POST",
                f"/ballots/{slug}/vote",
                {"item_id": "q-gate", "choice": "mine", "note": "Server gate matches mine."},
            )
            self.assertEqual(status, 200)
            self.assertEqual(voted["voted"], 1)
            self.assertEqual(voted["status"], "complete")

            status, exported = req("POST", f"/ballots/{slug}/export", {})
            self.assertEqual(status, 200)
            exp_data = json.loads(Path(exported["export_path"]).read_text(encoding="utf-8"))
            self.assertEqual(exp_data["answers"]["q-gate"]["human_answer"], own)
            self.assertEqual(exp_data["answers"]["q-gate"]["choice"], "mine")


if __name__ == "__main__":
    unittest.main()
