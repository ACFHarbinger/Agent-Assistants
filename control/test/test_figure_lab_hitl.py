"""HITL-DASH Figure Lab tests: card head_heights exposure and non-mutation invariants."""

from __future__ import annotations

import json
import unittest

from src.dashboard.cast.parser import Record
from src.dashboard.figure_lab import routes, service
from test_figure_lab_routes import CARDS, SCHEMA, StoreCase, make_repo, needs_jsonschema


def _record(cid: str, data: dict) -> Record:
    name = data.get("name", cid)
    return Record(id=cid, base_id=cid, name=name, label=name,
                  category=data.get("category", "playable"), data=data, file=f"{cid}.md")


class HitlCardTargetsTests(unittest.TestCase):
    """service.subjects keeps existing targets shape and exposes head_heights only when set."""

    def test_head_heights_exposed_only_when_present_on_card(self):
        records = [
            _record("char_a", {
                "name": "Char A",
                "category": "playable",
                "stats": {"height_cm": 170, "height_class": "tall", "build": "athletic",
                          "bust": "large", "head_heights": 7.5},
            }),
            _record("char_b", {
                "name": "Char B",
                "category": "staff",
                "stats": {"height_cm": 165, "height_class": "average", "build": "slim",
                          "bust": "medium", "head_heights": None},
            }),
        ]
        got = {row["id"]: row for row in service.subjects(records)["subjects"]}
        self.assertEqual(got["char_a"]["head_heights"], 7.5)
        self.assertEqual(got["char_a"]["targets"],
                         {"height_cm": 170, "height_class": "tall", "build": "athletic", "bust": "large"})
        self.assertNotIn("head_heights", got["char_b"])


@needs_jsonschema
class HitlLiveReaderTests(StoreCase):
    """Live card reader passes head_heights through /figure-lab/subjects without editing cards."""

    def test_live_subjects_includes_head_heights_when_schema_allows(self):
        schema = json.loads(json.dumps(SCHEMA))
        schema["$defs"]["stats"]["properties"]["head_heights"] = {"type": ["number", "null"]}
        (self.repo / routes.CARDS_REL / "_card.schema.json").write_text(json.dumps(schema),
                                                                         encoding="utf-8")
        card = self.repo / routes.CARDS_REL / "playable/testa-probe.md"
        before_text = card.read_text(encoding="utf-8").replace(
            "  bust: large\n", "  bust: large\n  head_heights: 7.75\n"
        )
        card.write_text(before_text, encoding="utf-8")

        body, _ = self.ok(200, "GET", "/figure-lab/subjects")
        got = {s["id"]: s for s in body["subjects"]}
        self.assertEqual(got["testa"]["head_heights"], 7.75)
        self.assertNotIn("head_heights", got["probe_b"])
        self.assertEqual(card.read_text(encoding="utf-8"), before_text)


if __name__ == "__main__":
    unittest.main()
