"""Docs-lane catalog for the Second-Mind native port.

The feature table in docs/moon/roadmaps/second_mind_merge.md is generated from
src.agents.docs.sm_merge; this suite keeps them in lockstep and checks that
declared destinations exist (or are explicitly planned).
"""

from __future__ import annotations

import unittest
from pathlib import Path

from src.agents.docs import sm_merge

ROOT = Path(__file__).resolve().parents[2]
MERGE_DOC = ROOT / "docs" / "moon" / "roadmaps" / "second_mind_merge.md"
ROADMAP = ROOT / "docs" / "moon" / "ROADMAP.md"
ADR = ROOT / "docs" / "adr" / "0005-second-mind-native-port.md"

TRACK_FILES = (
    "editor.md",
    "graph_db.md",
    "graph_viz.md",
    "planner.md",
    "whiteboard.md",
    "lab.md",
    "plugins.md",
    "ai_intelligence.md",
    "cognitive_features.md",
    "app_shell.md",
    "android.md",
    "agent_integration.md",
    "second_mind_merge.md",
)


class SecondMindMergeCatalogTests(unittest.TestCase):
    def test_lanes_are_the_seven_named_in_the_brief(self) -> None:
        self.assertEqual(sm_merge.LANES, (
            "vault/editor",
            "graph/cozo/embeddings",
            "planner/recurrence/review",
            "whiteboard",
            "lab",
            "plugins+web-clipper",
            "middleware cas/ai/export+taskbar/reminders",
        ))

    def test_ids_unique_and_lanes_legal(self) -> None:
        ids = [feat.id for feat in sm_merge.features()]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertGreaterEqual(len(ids), 90)
        for feat in sm_merge.features():
            with self.subTest(feat.id):
                self.assertIn(feat.lane, sm_merge.LANES)
                self.assertTrue(feat.sm_source)
                self.assertTrue(feat.destination)

    def test_existing_destinations_resolve(self) -> None:
        for feat in sm_merge.features():
            if not feat.dest_exists:
                continue
            primary = feat.destination.split(";")[0].strip()
            path = ROOT / primary.rstrip("/")
            if not path.exists():
                path = ROOT / primary.split()[0].rstrip("/")
            with self.subTest(feat.id, path=str(path)):
                self.assertTrue(path.exists(), f"{feat.id}: missing {path}")

    def test_planned_whiteboard_is_the_only_missing_screen(self) -> None:
        missing = [feat.id for feat in sm_merge.features() if not feat.dest_exists]
        self.assertEqual(missing, ["V1-05"])

    def test_merge_doc_contains_generated_table(self) -> None:
        text = MERGE_DOC.read_text(encoding="utf-8")
        table = sm_merge.markdown_table()
        self.assertIn(table.strip(), text)
        for feat in sm_merge.features():
            self.assertIn(f"`{feat.id}`", text)

    def test_canonical_roadmap_lists_the_new_tracks(self) -> None:
        text = ROADMAP.read_text(encoding="utf-8")
        self.assertIn("Knowledge archive", text)
        self.assertIn("## Release cuts", text)
        for name in TRACK_FILES:
            with self.subTest(name):
                self.assertIn(f"roadmaps/{name}", text)

    def test_adr_and_lab_research_landed(self) -> None:
        self.assertTrue(ADR.is_file())
        lab = ROOT / "docs" / "moon" / "research" / "lab"
        self.assertTrue((lab / "ADR-001-lab-architecture.md").is_file())
        self.assertTrue((lab / "README.md").is_file())
        self.assertTrue((lab / "proposals" / "TEMPLATE.md").is_file())
        proposals = list((lab / "proposals").glob("*.md"))
        self.assertGreaterEqual(len(proposals), 11)
        reports = list((lab / "reports").glob("*.md"))
        self.assertGreaterEqual(len(reports), 4)

    def test_imported_tracks_carry_provenance(self) -> None:
        for name in ("editor.md", "planner.md", "lab.md", "graph_db.md"):
            text = (ROOT / "docs" / "moon" / "roadmaps" / name).read_text(encoding="utf-8")
            self.assertIn(sm_merge.SOURCE_SHA, text)
            self.assertIn("second_mind_merge.md", text)

    def test_every_lane_has_features(self) -> None:
        grouped = sm_merge.by_lane()
        for lane in sm_merge.LANES:
            self.assertTrue(grouped[lane], f"lane {lane} is empty")

    def test_work_package_ids_cover_the_sm_backlog(self) -> None:
        ids = {feat.id for feat in sm_merge.features()}
        packages = (ROOT / "docs" / "moon" / "WORK_PACKAGES.md").read_text(encoding="utf-8")
        for fid in ids:
            if fid.startswith(("MW-", "DOC-")):
                continue
            self.assertIn(f"`{fid}`", packages, f"{fid} missing from WORK_PACKAGES.md")


if __name__ == "__main__":
    unittest.main()
