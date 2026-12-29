"""Tests for the character statistics suite. Fixture characters are made up.

Run every one with `just validation::character-stats-test`. Where jsonschema is not installed
(the `just ci control` venv) the tests that validate cards are skipped.
"""
import contextlib
import importlib.util
import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.cast import compute, explore, relations, report, summary
from src.dashboard.cast.__main__ import main
from src.dashboard.cast.build import build, load_config
from src.dashboard.cast.parser import TBD, InvalidCards, Record, load_cast, select
from src.dashboard.cast.schema import Field, SchemaInfo, load_schema
from src.dashboard.cast.service import default_repo
from rp_host import HOST as REPO, needs_host  # the card schema is the host's

HERE = Path(__file__).resolve().parent

SCHEMA = REPO / "docs/design/characters/_card.schema.json"
VALID = HERE / "fixtures/cast/valid"
INVALID = HERE / "fixtures/cast/invalid"
needs_jsonschema = unittest.skipUnless(
    importlib.util.find_spec("jsonschema"),
    "jsonschema is not installed here; `just validation::character-stats-test` runs this")


def raw_enum(path):
    """Read an enum straight from the schema file, so no test repeats a value list."""
    root = json.loads(SCHEMA.read_text(encoding="utf-8"))
    node = root["$defs"]["stats"]["properties"][path]
    while "$ref" in node:
        node = root["$defs"][node["$ref"].split("/")[-1]]
    return [v for v in node["enum"] if v is not None]


class SchemaTests(unittest.TestCase):
    @needs_host("docs/design/characters/_card.schema.json")
    def test_fields_and_values_come_from_the_schema(self):
        info = load_schema(SCHEMA)
        self.assertEqual(list(info.values("stats.hair_colour")), raw_enum("hair_colour"))
        self.assertEqual(info.get("stats.features").kind, "multi")
        self.assertEqual(info.get("personality.traits").kind, "tags")
        self.assertIsNotNone(info.get("category"))
        self.assertEqual((info.age_min, info.age_max), (18, 65))

    @needs_host("docs/design/characters/_card.schema.json")
    def test_an_age_bound_set_only_for_some_cards_is_still_read(self):
        root = json.loads(SCHEMA.read_text(encoding="utf-8"))
        root["properties"]["age"] = {"type": ["integer", "null"]}
        root["allOf"] = [{"if": {}, "then": {"properties": {"age": {"minimum": 21, "maximum": 40}}}},
                         {"if": {}, "then": {"properties": {"age": {"maximum": 72}}},
                          "else": {"properties": {"age": {"minimum": 19}}}},
                         {"if": {}, "then": {"required": ["squad"]}}]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "schema.json"
            path.write_text(json.dumps(root), encoding="utf-8")
            info = load_schema(path)
            self.assertEqual((info.age_min, info.age_max), (19, 72))
            root["properties"]["age"].update(minimum=0, maximum=50)
            path.write_text(json.dumps(root), encoding="utf-8")
            info = load_schema(path)
            self.assertEqual((info.age_min, info.age_max), (0, 50))
            root["properties"]["age"], root["allOf"] = {"type": ["integer", "null"]}, []
            path.write_text(json.dumps(root), encoding="utf-8")
            info = load_schema(path)
            self.assertEqual((info.age_min, info.age_max), (None, None))

    @needs_host("docs/design/characters/_card.schema.json")
    def test_ignored_fields_are_dropped(self):
        self.assertIsNone(load_schema(SCHEMA, ["open"]).get("open"))

    @needs_jsonschema
    @needs_host("docs/design/characters/_card.schema.json")
    def test_a_new_enum_value_is_picked_up_without_code_changes(self):
        root = json.loads(SCHEMA.read_text(encoding="utf-8"))
        root["$defs"]["hairColour"]["enum"].insert(0, "fixture-shade")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "schema.json"
            path.write_text(json.dumps(root), encoding="utf-8")
            result = build(VALID, path)
        self.assertIn("fixture-shade", result["views"]["all/base"]["coverage"]["stats.hair_colour"]["gaps"])


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class ParserTests(unittest.TestCase):
    def setUp(self):
        self.records = load_cast(VALID, SCHEMA)

    def test_one_record_per_card_plus_forms(self):
        self.assertEqual([r.id for r in select(self.records)], ["alder", "birch", "cedar", "dune", "ember"])
        self.assertEqual([r.id for r in self.records if r.is_form], ["alder/storm", "ember/second"])

    def test_form_is_an_overlay_on_the_base(self):
        form = next(r for r in self.records if r.id == "alder/storm")
        self.assertEqual(form.value("stats.eye_colour"), "red")
        self.assertEqual(form.value("stats.hair_colour"), "black")
        self.assertEqual(next(r for r in self.records if r.id == "alder").value("stats.eye_colour"), "brown")

    def test_null_and_absent_are_different_states(self):
        cedar = next(r for r in self.records if r.id == "cedar")
        self.assertEqual(cedar.state("stats.hair_colour"), ("tbd", None))
        self.assertEqual(cedar.state("abilities.element"), ("unset", None))

    def test_invalid_cards_are_refused_with_the_reasons(self):
        with self.assertRaises(InvalidCards) as ctx:
            load_cast(INVALID, SCHEMA)
        self.assertTrue(any("personality" in p for p in ctx.exception.problems))
        self.assertTrue(any("age" in p for p in ctx.exception.problems))


class ApparentAgeParseTests(unittest.TestCase):
    def test_eighteen_nineteen_band_and_decade_labels(self):
        self.assertEqual(compute._apparent_to_age("18-19", {}), 18)
        self.assertEqual(compute._apparent_to_age("18–19", {}), 18)
        self.assertEqual(compute._apparent_to_age("early-20s", {"early": 2, "default": 5}), 22)
        self.assertEqual(compute._apparent_to_age("40s", {"default": 5}), 45)
        self.assertIsNone(compute._apparent_to_age(None, {}))


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class ComputeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.result = build(VALID, SCHEMA)
        cls.view = cls.result["views"]["all/base"]

    def test_views_cover_every_category_and_forms_setting(self):
        self.assertEqual(set(self.result["views"]), {f"{c}/{f}" for c in ("all", "playable", "staff", "boss") for f in ("base", "forms")})
        self.assertEqual(self.result["views"]["all/forms"]["n"], 7)
        self.assertEqual(self.result["views"]["staff/base"]["n"], 2)

    def test_counts_keep_tbd_as_a_bucket_and_split_by_category(self):
        hair = self.view["counts"]["stats.hair_colour"]
        black = next(v for v in hair["values"] if v["value"] == "black")
        self.assertEqual((black["count"], black["by_category"]), (2, {"playable": 2}))
        self.assertEqual((hair["tbd"]["value"], hair["tbd"]["count"], hair["tbd"]["ids"]), (TBD, 1, ["cedar"]))
        self.assertEqual(hair["decided"], 4)
        self.assertEqual(sum(v["count"] for v in hair["values"]) + hair["tbd"]["count"], 5)

    def test_forms_change_the_counts_only_when_included(self):
        eyes = self.result["views"]["all/forms"]["counts"]["stats.eye_colour"]
        self.assertEqual(next(v for v in eyes["values"] if v["value"] == "red")["count"], 1)
        self.assertEqual(next(v for v in self.view["counts"]["stats.eye_colour"]["values"] if v["value"] == "red")["count"], 0)

    def test_age_bands_stats_and_apparent_age(self):
        age = self.view["age"]
        self.assertEqual(age["bands"][0]["label"], "18–19")
        self.assertEqual(age["bands"][-1]["hi"], 65)
        self.assertEqual(age["estimated_ids"], ["cedar"])
        self.assertEqual(next(b for b in age["bands"] if b["lo"] == 45)["count"], 2)  # 45, and "40s" read as 45
        self.assertEqual(age["by_category"]["playable"], {"n": 2, "mean": 27.5, "median": 27.5, "min": 24, "max": 31})
        self.assertIn("35–39", age["empty_bands"])

    def test_true_age_falls_back_then_uses_overflow_bands(self):
        true = self.view["true_age"]
        self.assertEqual(true["field"], "true_age")
        self.assertEqual(true["bands"][0]["label"], "18–19")
        self.assertEqual([b["label"] for b in true["bands"] if b["lo"] >= 61],
                         ["61–99", "100–199", "200–499", "500+"])
        self.assertEqual(next(b for b in true["bands"] if b["label"] == "100–199")["ids"], ["cedar"])
        self.assertNotIn("cedar", true["estimated_ids"])
        # Birch has no true_age, so 31 from age; cedar 140 from true_age, not the 40s stand-in.
        self.assertEqual(true["by_category"]["playable"], {"n": 2, "mean": 27.5, "median": 27.5, "min": 24, "max": 31})
        self.assertGreaterEqual(true["overall"]["max"], 140)

    def test_gaps_and_crowding(self):
        cov = self.view["coverage"]["stats.hair_colour"]
        self.assertNotIn("black", cov["gaps"])
        self.assertIn(raw_enum("hair_colour")[-1], cov["gaps"])
        self.assertEqual([c["value"] for c in cov["crowded"]], ["black"])
        self.assertNotIn("status", self.view["coverage"])

    def test_gap_ignore_values_are_not_gaps(self):
        ignore = set(load_config()["coverage"]["gap_ignore_values"])
        for cov in self.view["coverage"].values():
            self.assertFalse(ignore & set(cov["gaps"]))

    def test_entropy(self):
        self.assertEqual(compute.entropy([5, 0, 0], 3), 0)
        self.assertEqual(compute.entropy([2, 2, 2], 3), 1.0)
        self.assertIsNone(compute.entropy([0, 0], 2))
        scores = [d["score"] for d in self.view["diversity"] if d["score"] is not None]
        self.assertEqual(scores, sorted(scores))

    def test_lookalikes_flag_the_twins_who_share_a_place(self):
        look = self.view["lookalikes"]
        top = look["closest"][0]
        self.assertEqual((top["a"], top["b"]), ("alder", "birch"))
        self.assertGreater(top["score"], 0.8)
        self.assertTrue(top["flagged"])
        self.assertEqual(top["contexts"], ["same wing", "same location", "same squad", "paired"])
        self.assertEqual(look["flagged"], [top])
        i, j = look["ids"].index("alder"), look["ids"].index("cedar")
        self.assertIsNone(look["matrix"][i][j])  # too many TBD fields to score
        self.assertGreater(look["skipped"], 0)

    def test_forms_of_one_character_are_not_compared_with_each_other(self):
        pairs = self.result["views"]["all/forms"]["lookalikes"]["pairs"]
        self.assertFalse(any({p["a"], p["b"]} == {"alder", "alder/storm"} for p in pairs))

    def test_palette_clash_by_place(self):
        clashes = self.view["palettes"]["clashes"]
        self.assertEqual(len(clashes), 1)
        self.assertEqual((clashes[0]["a"], clashes[0]["b"], clashes[0]["shared_named"]), ("alder", "birch", ["jet black"]))
        self.assertEqual(sorted(clashes[0]["where"]), ["location: North Hall", "wing: command"])

    def test_romance_graph(self):
        rom = self.view["romance"]
        self.assertEqual([(e["a"], e["b"], e["gate"], e["mirrored"]) for e in rom["edges"]], [("alder", "birch", "First Light", True)])
        self.assertEqual(rom["unpaired"], ["cedar", "dune", "ember"])

    def test_one_sided_pairs_are_reported(self):
        def rec(cid, pairs):
            return Record(cid, cid, cid, cid, "npc", {"romance": {"pairs": pairs}}, cid + ".md")
        rom = relations.romance([rec("a", [{"with": "b", "gate": "G"}, {"with": "ghost", "gate": None}]), rec("b", [])])
        self.assertEqual(rom["one_sided"], [{"from": "a", "to": "b", "gate": "G"}])
        self.assertEqual(rom["missing_targets"], [{"from": "a", "to": "ghost", "gate": None}])

    def test_tbd_report_ranks_what_blocks_most(self):
        tbd = self.view["tbd"]
        self.assertEqual(tbd["characters"][0]["id"], "cedar")
        self.assertIn("stats.hair_colour", tbd["characters"][0]["null"])
        self.assertNotIn("alias", tbd["characters"][0]["null"])
        scores = [f["score"] for f in tbd["fields"]]
        self.assertEqual(scores, sorted(scores, reverse=True))
        self.assertEqual(tbd["total"], sum(c["count"] for c in tbd["characters"]))

    def test_open_entries_count_as_undecided(self):
        schema = load_schema(SCHEMA)
        rec = Record("x", "x", "x", "x", "npc", {"age": 30, "open": ["stats.build"], "stats": {"build": "slim"}}, "x.md")
        out = compute.tbd_report([rec], schema, {}, {})
        self.assertEqual(out["characters"][0]["open_with_value"], ["stats.build"])

    def test_design_next_suggests_unused_values_and_never_crowded_ones(self):
        cfg = load_config()
        cfg["design_next"]["top"] = 99
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "config.yaml"
            path.write_text(json.dumps(cfg), encoding="utf-8")  # JSON is valid YAML
            nxt = build(VALID, SCHEMA, path)["views"]["all/base"]["design_next"]
        gains = [t["gain"] for t in nxt["take"]]
        self.assertEqual(gains, sorted(gains, reverse=True))
        hair = next(t for t in nxt["take"] if t["path"] == "stats.hair_colour")
        self.assertTrue(hair["unused"])
        self.assertNotIn("black", hair["values"])
        self.assertIn({"path": "stats.hair_colour", "value": "black", "count": 2, "share": 0.5, "why": "share"}, nxt["avoid"])
        self.assertIn("35–39", nxt["empty_age_bands"])

    def test_occupied_age_bands_are_not_apparent_age_gaps(self):
        """Dune is 52: the chart has 50–54, so '50s' must not be reported as empty."""
        occupied = {b["label"] for b in self.view["age"]["bands"] if b["count"]}
        self.assertIn("50–54", occupied)
        gaps = self.view["coverage"]["apparent_age"]["gaps"]
        self.assertFalse(occupied & set(gaps))
        self.assertNotIn("40s", gaps)
        self.assertNotIn("50s", gaps)
        nxt = self.view["design_next"]
        self.assertFalse(occupied & set(nxt["empty_age_bands"]))
        take_vals = [v for t in nxt["take"] if t["path"] == "apparent_age" for v in t["values"]]
        self.assertNotIn("40s", take_vals)
        self.assertNotIn("50s", take_vals)

    def test_cast_map_clusters_associations_rarity(self):
        v = self.view
        self.assertEqual(sorted(p["id"] for p in v["map"]["points"]), sorted(v["lookalikes"]["ids"]))
        self.assertEqual(sorted(v["clusters"]["order"]), sorted(v["lookalikes"]["ids"]))
        self.assertEqual(v["clusters"]["groups"], [["alder", "birch"]])
        self.assertEqual(len(v["clusters"]["merges"]), 4)
        self.assertTrue(all(0 <= a["v"] <= 1 for a in v["associations"]))
        self.assertEqual(len(v["rarity"]), 5)

    def test_map_puts_similar_characters_closer(self):
        m = [[None, 0.9, 0.1], [0.9, None, 0.1], [0.1, 0.1, None]]
        pts = {p["id"]: (p["x"], p["y"]) for p in explore.cast_map(m, ["a", "b", "c"])["points"]}

        def dist(p, q):
            return ((pts[p][0] - pts[q][0]) ** 2 + (pts[p][1] - pts[q][1]) ** 2) ** 0.5

        self.assertLess(dist("a", "b"), dist("a", "c"))


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class OutputTests(unittest.TestCase):
    def test_summary_has_every_part(self):
        text = summary.render(build(VALID, SCHEMA), "all/base")
        for heading in ("## Age", "## True age", "## Top gaps", "## Top crowding", "## Closest look-alikes", "## TBD", "## What to design next"):
            self.assertIn(heading, text)
        self.assertIn("Fixture Alder / Fixture Birch", text)
        self.assertEqual(summary.age_ranges(["18–19", "40–44", "45–49"]), ["18–19", "40–49"])

    def test_html_is_self_contained(self):
        html = report.render(build(VALID, SCHEMA))
        self.assertNotIn("/*DATA*/", html)
        self.assertNotIn("/*JS*/", html)
        self.assertNotIn("https://", html)
        self.assertEqual(html.count("http://"), 1)  # the SVG namespace string, which is never fetched
        self.assertNotIn("<script src", html)
        self.assertNotIn("<link", html)

    def test_cli_writes_json_and_html(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()):
            code = main(["--cards", str(VALID), "--schema", str(SCHEMA), "--out", tmp])
            data = json.loads((Path(tmp) / "character_stats.json").read_text(encoding="utf-8"))
            self.assertTrue((Path(tmp) / "character_stats.html").exists())
        self.assertEqual(code, 0)
        self.assertIn("# Character statistics (all/base)", out.getvalue())
        self.assertEqual(data["meta"]["cards"], 5)

    def test_cli_refuses_invalid_cards(self):
        with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
            code = main(["--cards", str(INVALID), "--schema", str(SCHEMA), "--out", tmp])
            self.assertFalse((Path(tmp) / "character_stats.json").exists())
        self.assertEqual(code, 2)
        self.assertIn("Refusing to compute", err.getvalue())


class CliDefaultPathTests(unittest.TestCase):
    """Default card lookup uses the host checkout; no live server is required."""

    def _fake_build(self, captured):
        def build(cards, schema, config=None):
            captured["cards"] = Path(cards)
            captured["schema"] = Path(schema)
            return {"views": {"all/base": {}}, "meta": {"categories": []}}
        return build

    def test_help_lists_repo_and_exits_zero(self):
        with self.assertRaises(SystemExit) as ctx, contextlib.redirect_stdout(io.StringIO()) as out:
            main(["--help"])
        self.assertEqual(ctx.exception.code, 0)
        self.assertIn("--repo", out.getvalue())
        self.assertIn("--cards", out.getvalue())

    def test_default_cards_come_from_the_host_repo(self):
        captured = {}
        host = default_repo()
        with tempfile.TemporaryDirectory() as tmp, patch("src.dashboard.cast.build.build", self._fake_build(captured)), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            code = main(["--no-html", "--quiet", "--out", tmp])
        self.assertEqual(code, 0)
        self.assertEqual(captured["cards"], host / "docs/design/characters")
        self.assertEqual(captured["schema"], host / "docs/design/characters/_card.schema.json")
        app_cards = Path(__file__).resolve().parents[2] / "docs/design/characters"
        if not app_cards.is_dir() and (host / "docs/design/characters/_card.schema.json").is_file():
            self.assertNotEqual(captured["cards"].resolve(), app_cards.resolve())

    def test_repo_flag_sets_the_default_cards_folder(self):
        captured = {}
        with tempfile.TemporaryDirectory() as tmp, patch("src.dashboard.cast.build.build", self._fake_build(captured)), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            fake = Path(tmp) / "host"
            code = main(["--repo", str(fake), "--no-html", "--quiet", "--out", tmp])
        self.assertEqual(code, 0)
        self.assertEqual(captured["cards"], fake / "docs/design/characters")
        self.assertEqual(captured["schema"], fake / "docs/design/characters/_card.schema.json")

    def test_explicit_cards_override_repo(self):
        captured = {}
        with tempfile.TemporaryDirectory() as tmp, patch("src.dashboard.cast.build.build", self._fake_build(captured)), \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            code = main(["--repo", tmp, "--cards", str(VALID), "--schema", str(SCHEMA),
                         "--no-html", "--quiet", "--out", tmp])
        self.assertEqual(code, 0)
        self.assertEqual(captured["cards"], VALID)
        self.assertEqual(captured["schema"], SCHEMA)


class MetricBugTests(unittest.TestCase):
    """Synthetic records only: these run when jsonschema is not installed."""

    def _rec(self, cid, **data):
        return Record(cid, cid, cid, cid, "npc", data, cid + ".md")

    def test_occupied_bands_are_never_apparent_age_gaps(self):
        schema = SchemaInfo("t", [Field("apparent_age", "enum",
                                        ("early-20s", "mid-20s", "late-20s", "30s", "40s", "50s"))], 18, 60)
        records = [
            self._rec("a", age=42, apparent_age="mid-20s"),
            self._rec("b", age=47),
            self._rec("c", age=51),
            self._rec("d", age=28, apparent_age="late-20s"),
        ]
        age_cfg = {"band_width": 5, "apparent_offsets": {"early": 2, "mid": 5, "late": 8, "default": 5}}
        age = compute.ages(records, schema, age_cfg)
        occupied = {b["label"] for b in age["bands"] if b["count"]}
        self.assertTrue({"40–44", "45–49", "50–54"} <= occupied)
        cov_cfg = {"max_share": 0.34, "max_count": 5, "min_decided": 4, "gap_ignore_values": []}
        cover = compute.age_band_coverage(age, cov_cfg, "apparent_age")
        self.assertFalse(occupied & set(cover["gaps"]))
        self.assertNotIn("40s", cover["gaps"])
        self.assertNotIn("50s", cover["gaps"])
        counts = {f.path: compute.field_counts(records, f) for f in schema.fields}
        nxt = compute.design_next(counts, schema, {"apparent_age": cover}, age,
                                  {"top": 12, "min_age": 20, "exclude_fields": []}, cov_cfg)
        self.assertFalse(occupied & set(nxt["empty_age_bands"]))
        self.assertNotIn("40s", nxt["empty_age_bands"])
        self.assertNotIn("50s", nxt["empty_age_bands"])
        take_vals = [v for t in nxt["take"] if t["path"] == "apparent_age" for v in t["values"]]
        self.assertNotIn("40s", take_vals)
        self.assertNotIn("50s", take_vals)

    def test_true_age_wins_over_stated_age_and_apparent_age(self):
        schema = SchemaInfo("t", [], 18, 60)
        records = [self._rec("a", age=24, true_age=42, apparent_age="mid-20s")]
        cfg = {"band_width": 5, "apparent_offsets": {"default": 5}}
        look = compute.ages(records, schema, cfg)
        self.assertEqual(next(b for b in look["bands"] if b["lo"] == 20)["count"], 1)
        self.assertEqual(next(b for b in look["bands"] if b["lo"] == 40)["count"], 0)
        true = compute.ages(records, schema, cfg, field="true_age")
        self.assertEqual(next(b for b in true["bands"] if b["lo"] == 40)["count"], 1)
        self.assertEqual(next(b for b in true["bands"] if b["lo"] == 20)["count"], 0)
        self.assertEqual(true["estimated_ids"], [])

    def test_multi_value_diversity_is_per_tag_not_the_set(self):
        fld = Field("preferences.romance_tags", "tags", ())
        records = [
            self._rec("a", preferences={"romance_tags": ["shared", "alpha"]}),
            self._rec("b", preferences={"romance_tags": ["shared", "beta"]}),
            self._rec("c", preferences={"romance_tags": ["shared", "gamma"]}),
            self._rec("d", preferences={"romance_tags": ["shared", "delta"]}),
        ]
        counts = compute.field_counts(records, fld)
        values = {v["value"]: v["count"] for v in counts["values"]}
        self.assertEqual(values["shared"], 4)
        self.assertEqual(values["alpha"], 1)
        self.assertNotIn(("shared", "alpha"), values)
        score = compute.diversity(counts, fld)["score"]
        self.assertIsNotNone(score)
        self.assertLess(score, 1.0)
        # Combined-set scoring would be four unique lists and entropy 1.00.
        self.assertEqual(compute.entropy([1, 1, 1, 1]), 1.0)

    def test_features_and_traits_are_counted_per_tag(self):
        features = Field("stats.features", "multi", ("glasses", "scars", "horns", "wings"))
        traits = Field("personality.traits", "tags", ())
        records = [
            self._rec("a", stats={"features": ["glasses", "scars"]},
                      personality={"traits": ["calm", "exact"]}),
            self._rec("b", stats={"features": ["glasses"]},
                      personality={"traits": ["calm", "gruff"]}),
        ]
        feat = {v["value"]: v["count"] for v in compute.field_counts(records, features)["values"]}
        self.assertEqual((feat["glasses"], feat["scars"], feat["horns"]), (2, 1, 0))
        tr = {v["value"]: v["count"] for v in compute.field_counts(records, traits)["values"]}
        self.assertEqual((tr["calm"], tr["exact"], tr["gruff"]), (2, 1, 1))
        self.assertLess(compute.diversity(compute.field_counts(records, features), features)["score"], 1.0)

    def test_duplicate_tags_on_one_card_count_once(self):
        fld = Field("preferences.romance_tags", "tags", ())
        records = [self._rec("a", preferences={"romance_tags": ["lantern", "lantern"]})]
        values = {v["value"]: v["count"] for v in compute.field_counts(records, fld)["values"]}
        self.assertEqual(values["lantern"], 1)


if __name__ == "__main__":
    unittest.main()
