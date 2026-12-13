"""Lab direction proposals: heuristic gaps, JSON parse, orchestrator seam."""

from __future__ import annotations

import json
import unittest

from src.agents.lab.directions import (
    build_context,
    heuristic_proposals,
    parse_directions_json,
    propose_directions,
)
from src.agents.lab.goals import create_goal, list_proposals
from src.agents.lab.vault import lint_vault_claims
from src.agents.lab.cozo import MemoryIndex, schema_text, set_index
from support import TempHome

FULL = "empirical: none\nformal: missing\nfaithfulness: unchecked\nreview: draft\n"


def _claim(name: str, head: str, body: str, vault) -> None:
    folder = vault / "claims"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / name).write_text(f"---\ntags: [Claim]\n{head}---\n{body}", encoding="utf-8")


class HeuristicTests(TempHome):
    def setUp(self) -> None:
        super().setUp()
        self.vault = self.home / "lab" / "vault"
        self.vault.mkdir(parents=True)
        self.idx = MemoryIndex()
        set_index(self.idx)
        self.addCleanup(set_index, None)

    def test_empty_vault_asks_for_claim_notes(self) -> None:
        goal = create_goal("Prove knapsack is the first non-routing row", "Rosetta set.")
        reports = lint_vault_claims()
        proposals = heuristic_proposals(goal, reports)
        self.assertEqual(len(proposals), 1)
        self.assertIn("#Claim", proposals[0].rationale)
        self.assertTrue(proposals[0].learn_next)

    def test_gaps_drive_learn_next(self) -> None:
        _claim("a.md", FULL, "Open claim.\n", self.vault)
        goal = create_goal("Close the knapsack row")
        reports = lint_vault_claims()
        titles = {p.title for p in heuristic_proposals(goal, reports)}
        self.assertTrue(any("Formalise" in t or "Formalize" in t or "Formalise" in t or "formal" in t.lower()
                            for t in titles) or any("Review formal" in t for t in titles))
        self.assertTrue(any("SUPPORT" in p.rationale or "runs" in p.title.lower() or "Design runs" in p.title
                            for p in heuristic_proposals(goal, reports)))

    def test_parse_directions_json_from_fenced_model_text(self) -> None:
        text = """Here you go
```json
{"directions": [
  {"title": "Lean the knapsack claim", "rationale": "formal is missing",
   "learn_next": ["Mathlib Knapsack"], "related_claims": ["claims/a.md"], "confidence": 0.7}
]}
```
"""
        rows = parse_directions_json(text, "g1", agent="lab", task_id="t1", source="model")
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0].title, "Lean the knapsack claim")
        self.assertEqual(rows[0].learn_next, ["Mathlib Knapsack"])
        self.assertEqual(rows[0].confidence, 0.7)
        self.assertEqual(rows[0].task_id, "t1")
        self.assertEqual(parse_directions_json("not json", "g1", agent=None, task_id=None, source="x"), [])

    def test_propose_stores_heuristic_and_runner_rows(self) -> None:
        _claim("a.md", FULL, "Open claim.\n", self.vault)
        goal = create_goal("Rosetta knapsack")
        reply = json.dumps({
            "directions": [{
                "title": "Add a knapsack adapter",
                "rationale": "first non-routing row",
                "learn_next": ["ADR-001 §3"],
                "related_claims": ["claims/a.md"],
                "confidence": 0.8,
            }]
        })
        out = propose_directions(goal.id, runner=lambda _prompt: reply)
        self.assertGreaterEqual(out["heuristic_count"], 1)
        self.assertEqual(out["model_count"], 1)
        titles = [row["title"] for row in out["proposals"]]
        self.assertIn("Add a knapsack adapter", titles)
        stored = list_proposals(goal.id)
        self.assertEqual(len(stored), len(out["proposals"]))
        self.assertTrue(self.idx.proposals)
        self.assertIn("Goal: Rosetta knapsack", out["context"])

    def test_build_context_includes_claim_findings(self) -> None:
        _claim(
            "over.md",
            "empirical: none\nformal: formalized\nfaithfulness: unchecked\nreview: draft\n"
            "lean_declaration: Separation\naxioms: [propext]\naxioms_source: per README\n",
            "The separation is proved.\n",
            self.vault,
        )
        goal = create_goal("VP and VNP")
        reports = lint_vault_claims()
        lint = reports[0].lint
        self.assertTrue(lint.has("proved_prose"))
        text = build_context(goal, reports, [])
        self.assertIn("proved_prose", text)
        self.assertIn("axioms_per_readme", text)

    def test_migrated_cozo_schema_declares_the_four_fields(self) -> None:
        text = schema_text()
        for field in ("empirical", "formal", "faithfulness", "review"):
            self.assertIn(field, text)
        self.assertIn(":put supertag_field", text)


if __name__ == "__main__":
    unittest.main()
