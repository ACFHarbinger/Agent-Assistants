"""Tests for the hand-written lore editor and contradiction checker (#649)."""

from __future__ import annotations

import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard import lore_editor
from src.shared.errors import JobError


class LoreEditorTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.data = self.root / "data"
        self.data.mkdir()
        self.env_patch = patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data)}, clear=False)
        self.env_patch.start()

    def tearDown(self) -> None:
        self.env_patch.stop()
        self._tmp.cleanup()

    def test_empty_store_is_hand_written_only(self) -> None:
        snap = lore_editor.snapshot()
        self.assertEqual(snap["entries"], [])
        self.assertEqual(snap["links"], [])
        self.assertFalse(snap["rewritten"])
        self.assertFalse(snap["canon_written"])
        self.assertIn("never rewrites", snap["notice"])

    def test_cross_can_type_an_entry_and_a_manual_link(self) -> None:
        lore_editor.add_entry({
            "id": "harbour",
            "title": "Harbour",
            "body": "Cross typed this harbour note.\nclaim: harbour.region = north",
        })
        lore_editor.add_entry({
            "id": "quay",
            "title": "Quay",
            "body": "Cross typed this quay note.",
        })
        snap = lore_editor.add_link({
            "from_id": "harbour",
            "to_id": "quay",
            "relation": "allied_with",
            "note": "Cross linked these by hand.",
        })
        self.assertEqual(len(snap["entries"]), 2)
        self.assertEqual(snap["entries"][0]["written_by"], "cross")
        self.assertEqual(len(snap["links"]), 1)
        self.assertEqual(snap["links"][0]["relation"], "allied_with")
        store = self.data / "dashboard" / "lore_editor" / "store.json"
        self.assertTrue(store.is_file())
        saved = json.loads(store.read_text(encoding="utf-8"))
        self.assertEqual(saved["entries"][0]["body"], "Cross typed this harbour note.\nclaim: harbour.region = north")

    def test_planted_mismatch_is_flagged_without_rewriting(self) -> None:
        north = "Harbour sits on the north coast.\nclaim: harbour.region = north"
        south = "Harbour sits on the south coast.\nclaim: harbour.region = south"
        lore_editor.add_entry({"id": "harbour_north", "title": "Harbour north", "body": north})
        lore_editor.add_entry({"id": "harbour_south", "title": "Harbour south", "body": south})
        lore_editor.add_link({
            "from_id": "harbour_north",
            "to_id": "harbour_south",
            "relation": "allied_with",
            "note": "planted pair",
        })
        before = lore_editor.snapshot()
        result = lore_editor.check()
        after = lore_editor.snapshot()
        kinds = {flag["kind"] for flag in result["flags"]}
        self.assertIn("claim_mismatch", kinds)
        self.assertGreaterEqual(result["flag_count"], 1)
        self.assertFalse(result["rewritten"])
        self.assertEqual(before["entries"], after["entries"])
        self.assertEqual(before["links"], after["links"])
        bodies = {row["id"]: row["body"] for row in after["entries"]}
        self.assertEqual(bodies["harbour_north"], north)
        self.assertEqual(bodies["harbour_south"], south)

    def test_check_does_not_invent_or_fill_entries(self) -> None:
        lore_editor.add_entry({
            "id": "blankish",
            "title": "Blankish",
            "body": "Cross left this without a claim line.",
        })
        result = lore_editor.check()
        self.assertEqual(result["flags"], [])
        self.assertEqual(result["entries"][0]["body"], "Cross left this without a claim line.")

    def test_agent_fill_keys_are_refused(self) -> None:
        with self.assertRaises(JobError):
            lore_editor.add_entry({
                "id": "harbour",
                "title": "Harbour",
                "body": "typed",
                "autofill": "agent wrote this",
            })
        self.assertEqual(lore_editor.snapshot()["entries"], [])

    def test_store_stays_under_data_root(self) -> None:
        lore_editor.add_entry({"id": "harbour", "title": "Harbour", "body": "typed"})
        store = (self.data / "dashboard" / "lore_editor" / "store.json").resolve()
        self.assertTrue(str(store).startswith(str(self.data.resolve())))
        self.assertFalse((self.root / "docs").exists())


if __name__ == "__main__":
    unittest.main()
