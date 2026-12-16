"""Relations, pair notes and underscore side files in the card validator, over made-up cards.

The schema here is a tiny synthetic one, so these need no host repository: the rules under test are
the cross-file checks of ``validate_cards.check``. Also pins the two coverage exclusions that came
with the card fields ``hair_colours`` and ``true_age``.
"""
import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

from src.dashboard.cast import validate_cards

SCHEMA = {"type": "object", "required": ["id"], "properties": {"id": {"type": "string"}}}
EXTRA = validate_cards.EXTRA_NAME


def needs(module):
    return unittest.skipUnless(importlib.util.find_spec(module), f"{module} is not installed here")


def tie(target, label="tie"):
    return {"with": target, "label": label, "status": "decided", "direction": "out"}


def node(nid, group=None):
    return {"id": nid, "label": nid.title(), "group": group}


def edge(source, target, **over):
    return {"from": source, "with": target, "label": "runs", "status": "open", "direction": "out", **over}


@needs("jsonschema")
@needs("yaml")
class CardFolderTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.cards = self.root / "cards"
        self.cards.mkdir()
        self.schema = self.root / "schema.json"
        self.schema.write_text(json.dumps(SCHEMA), encoding="utf-8")

    def card(self, cid, **data):
        # JSON is YAML, so the front matter needs no YAML writer.
        text = "---\n" + json.dumps({"id": cid, **data}) + "\n---\n"
        (self.cards / f"{cid}.md").write_text(text, encoding="utf-8")

    def extra(self, nodes=(), edges=(), path=None):
        path = path or self.cards / EXTRA
        path.write_text(json.dumps({"nodes": list(nodes), "edges": list(edges)}), encoding="utf-8")

    def check(self, extra=None):
        return validate_cards.check(str(self.schema), [str(self.cards)], extra)

    def assertProblem(self, *needles):
        _, problems = self.check()
        for needle in needles:
            self.assertTrue(any(needle in p for p in problems), (needle, problems))
        return problems

    # side files
    def test_underscore_files_in_a_folder_are_not_cards(self):
        self.card("alpha")
        self.extra([node("club")], [edge("club", "alpha")])
        (self.cards / "_layout.yaml").write_text("direction: LR\n", encoding="utf-8")
        (self.cards / "nested").mkdir()
        (self.cards / "nested" / "_notes.md").write_text("---\nnot_a_card: true\n---\n", encoding="utf-8")
        cards, problems = self.check()
        self.assertEqual((sorted(cards), problems), (["alpha"], []))

    def test_a_file_without_the_underscore_is_still_checked_as_a_card(self):
        (self.cards / "layout.yaml").write_text("direction: LR\n", encoding="utf-8")
        self.assertProblem("layout.yaml", "'id' is a required property")

    def test_an_underscore_file_named_directly_is_loaded_as_given(self):
        path = self.cards / "_draft.yaml"
        path.write_text("id: draft\n", encoding="utf-8")
        cards, problems = validate_cards.check(str(self.schema), [str(path)])
        self.assertEqual((sorted(cards), problems), (["draft"], []))

    def test_an_extra_file_named_directly_is_checked_and_is_not_a_card(self):
        self.extra([node("club")], [edge("club", "club")])
        cards, problems = validate_cards.check(str(self.schema), [str(self.cards / EXTRA)])
        self.assertEqual(cards, {})
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("cannot relate to itself", problems[0])

    def test_extra_file_elsewhere(self):
        self.card("alpha", relations=[tie("club")])
        elsewhere = self.root / "elsewhere.yaml"
        self.extra([node("club")], path=elsewhere)
        self.assertEqual(self.check(str(elsewhere))[1], [])
        self.assertIn("no such file", " ".join(self.check(str(self.root / "gone.yaml"))[1]))

    def test_extra_node_id_that_is_a_card_id(self):
        self.card("alpha")
        self.extra([node("alpha")])
        self.assertProblem("id is already a card id")

    def test_extra_nodes_are_checked(self):
        self.extra([node("club"), node("club"), node("Bad Id"), {"id": "crew", "label": "", "group": "nowhere"}])
        self.assertProblem("id is used twice", "must be lowercase", "label must be non-empty", "unknown group 'nowhere'")

    def test_extra_edges_are_checked(self):
        self.card("alpha")
        self.extra([node("club")], [edge("alpha", "club"), edge("club", "ghost"), edge("club", "alpha", status="maybe"),
                                    edge("club", "alpha", direction="sideways", label="owns"),
                                    edge("club", "alpha", label=""), edge("club", "alpha", colour="red", label="pays")])
        self.assertProblem("from 'alpha' is not a node of this file", "with 'ghost' is neither", "status 'maybe'",
                           "direction 'sideways'", "label must be non-empty", "unknown key 'colour'")

    def test_extra_edge_label_twice(self):
        self.card("alpha")
        self.extra([node("club")], [edge("club", "alpha"), edge("club", "alpha")])
        self.assertProblem("already has the label 'runs'")

    def test_extra_file_with_an_unknown_key(self):
        (self.cards / EXTRA).write_text(json.dumps({"nodes": [], "edges": [], "colour": "red"}), encoding="utf-8")
        self.assertProblem("colour: unknown key")

    def test_extra_file_that_is_not_a_mapping(self):
        (self.cards / EXTRA).write_text("- one\n", encoding="utf-8")
        self.assertProblem("must be a mapping with nodes and edges")

    # relations on cards
    def test_relations_to_a_card_and_to_an_extra_node(self):
        self.card("alpha", relations=[tie("bravo"), tie("bravo", "other"), tie("club")])
        self.card("bravo")
        self.extra([node("club")])
        self.assertEqual(self.check()[1], [])

    def test_relation_target_that_does_not_exist(self):
        self.card("alpha", relations=[tie("ghost")])
        self.assertProblem("relation target 'ghost' is neither a card id nor an extra node")

    def test_without_the_extra_file_its_nodes_are_not_targets(self):
        self.card("alpha", relations=[tie("club")])
        self.assertProblem("relation target 'club'")

    def test_relation_with_the_card_itself(self):
        self.card("alpha", relations=[tie("alpha")])
        self.assertProblem("relation with 'alpha' points at the card itself")

    def test_the_same_label_twice_for_one_target(self):
        self.card("alpha", relations=[tie("bravo"), tie("bravo")])
        self.card("bravo")
        self.assertProblem("relation with 'bravo' already has the label 'tie'")

    # romance pair notes
    def pair(self, mine, theirs):
        base = {"gate": "G", "status": "approved"}
        self.card("alpha", romance={"pairs": [{"with": "bravo", **base, **mine}]})
        self.card("bravo", romance={"pairs": [{"with": "alpha", **base, **theirs}]})
        return self.check()[1]

    def test_matching_pair_notes(self):
        self.assertEqual(self.pair({"note": "optional"}, {"note": "optional"}), [])

    def test_different_pair_notes(self):
        problems = self.pair({"note": "optional"}, {"note": "required"})
        self.assertEqual(len(problems), 2, problems)
        self.assertTrue(all("note" in p and "differs" in p for p in problems), problems)

    def test_pair_note_on_one_card_only(self):
        problems = self.pair({"note": "optional"}, {})
        self.assertIn("alpha.md: note 'optional' differs from None on bravo.md", problems)

    def test_gate_and_note_are_reported_separately(self):
        problems = self.pair({"gate": "One", "note": "a"}, {"gate": "Two", "note": "b"})
        self.assertEqual(sum(": gate " in p for p in problems), 2, problems)
        self.assertEqual(sum(": note " in p for p in problems), 2, problems)


@needs("yaml")
class CoverageExclusionTests(unittest.TestCase):
    def test_conditional_and_histogram_fields_are_not_judged(self):
        from src.dashboard.cast.build import load_config

        excluded = load_config()["coverage"]["exclude_fields"]
        self.assertIn("stats.hair_colours", excluded)
        self.assertIn("true_age", excluded)


if __name__ == "__main__":
    unittest.main()
