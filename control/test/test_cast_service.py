"""Tests for health, composition, design and the JSON service, over a temporary repo of fixture cards."""
import contextlib
import hashlib
import importlib.util
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.cast import design, service
from src.dashboard.cast.build import load_config
from src.dashboard.cast.parser import load_cast, select
from src.dashboard.cast.schema import load_schema
from src.dashboard.cast.validate_cards import check as validate

HERE = Path(__file__).resolve().parent
from rp_host import HOST, needs_host  # noqa: E402  (the card schema is the host's)

SCHEMA = HOST / "docs/design/characters/_card.schema.json"
APP_ROOT = Path(__file__).resolve().parents[2]
FIXTURES = HERE / "fixtures/cast"
ART = "game/art/concepts/fixture/alder.png"
needs_jsonschema = unittest.skipUnless(
    importlib.util.find_spec("jsonschema"),
    "jsonschema is not installed here; `just validation::character-stats-test` runs this")
# name -> (text in alder.md, its replacement): typos and wrong types an author can make
MALFORMED = {
    "unclosed quote": ('role: "fixture role"', 'role: "fixture role'),
    "tab indent": ('  build: "slim"', '\tbuild: "slim"'),
    "impossible date": ("voice: []", "voice: []\nx-date: 2026-13-45"),
    "id is a list": ("id: alder", "id: [alder]"),
    "forms is text": ("forms:\n  - id: storm", "forms: nope\nx-forms:\n  - id: storm"),
    "form is text": ("forms:\n  - id: storm", "forms:\n  - nope\n  - id: storm"),
    "form id is a list": ("  - id: storm", "  - id: [storm]"),
    "art is text": ("art:\n  status", "art: nope\nx-art:\n  status"),
    "locks is text": ("  locks:\n", "  locks: nope\n  x-locks:\n"),
    "lock is text": ("  locks:\n", "  locks:\n    - nope\n"),
    "romance is text": ("romance:\n", "romance: nope\nx-romance:\n"),
    "pair is text": ("pairs: [{", "pairs: [nope, {"),
    "pair target is a list": ("with: birch", "with: [birch]"),
    "key is not text": ("voice: []", "voice: []\non: 1"),
    "date where text belongs": ('role: "fixture role"', "role: 2026-01-02"),
    # YAML that JSON cannot carry; x- keys let it past the schema
    "value holds itself": ("voice: []", "voice: []\nx-loop: &a [*a]"),
    "aliases expand without end": ("voice: []", "voice: []\nx-a: &a [1, 1, 1, 1, 1, 1, 1, 1, 1]\n" + "\n".join(
        f"x-{c}: &{c} [{', '.join(['*' + p] * 9)}]" for p, c in zip("abcdefg", "bcdefgh"))),
    "half a surrogate pair": ("voice: []", 'voice: []\nx-s: "\\ud800"'),
    "surrogate in a checked field": ("category: ", 'category: "\\ud800" #'),
    "not a number": ("stats:\n", "stats:\n  head_heights: .nan\n"),
    "number too long to print": ("voice: []", "voice: []\nx-n: 0x" + "f" * 5000),
}


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class FixtureRepo(unittest.TestCase):
    """A repo with the fixture cards, one locked image and two wings."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.repo = Path(tmp.name)
        self.cards = self.repo / "docs/design/characters"
        shutil.copytree(FIXTURES / "valid", self.cards)
        shutil.copy(SCHEMA, self.cards / "_card.schema.json")
        image = self.repo / ART
        image.parent.mkdir(parents=True)
        image.write_bytes(b"pixels")
        alder = self.cards / "alder.md"
        digest = hashlib.sha256(b"pixels").hexdigest()
        alder.write_text(alder.read_text().replace(
            "\n---\n\n# Fixture Alder",
            f'\nart:\n  status: in-progress\n  concept_dir: game/art/concepts/fixture\n'
            f'  expressions: [neutral]\n  locks:\n    - {{path: {ART}, sha256: "{digest}"}}\n---\n\n# Fixture Alder'))
        self.set_wings({"command": ["alder"], "armoury": ["dune", "stranger"]})

    def set_wings(self, residents):
        path = self.repo / "game/data/hub/annex_wings.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps({"wings": [{"id": w, "name": w.title(),
                                               "levels": [{"level": 1, "residents_added": who}]}
                                              for w, who in residents.items()]}))

    def ask(self, op, **extra):
        return service.handle({"op": op, **extra}, self.repo)

    def data(self, op, **extra):
        answer = self.ask(op, **extra)
        self.assertTrue(answer["ok"], answer)
        return answer["data"]

    def edit_alder(self, old, new):
        card = self.cards / "alder.md"
        text = card.read_text()
        self.assertIn(old, text)
        card.write_text(text.replace(old, new, 1))

    def codes(self):
        return {(i["id"], i["code"]) for i in self.data("health")["issues"]}


class HealthTests(FixtureRepo):
    def test_a_sound_repo_has_no_issues(self):
        health = self.data("health")
        self.assertEqual(health["issues"], [])
        self.assertEqual((health["locks"], health["locks_ok"]), (1, 1))
        alder = next(a for a in health["art"] if a["id"] == "alder")
        self.assertNotIn("neutral", alder["expressions_missing"])
        self.assertIn("teasing", alder["expressions_missing"])

    def test_changed_then_missing_locked_art_is_an_error(self):
        (self.repo / ART).write_bytes(b"repainted")
        self.assertIn(("alder", "lock_changed"), self.codes())
        (self.repo / ART).unlink()
        self.assertIn(("alder", "lock_missing"), self.codes())
        self.assertEqual(self.data("health")["errors"], 1)

    def test_a_lock_may_not_leave_the_concept_folder(self):
        alder = self.cards / "alder.md"
        alder.write_text(alder.read_text().replace(ART, "game/art/concepts/../../../secret.png"))
        self.assertIn(("alder", "lock_outside"), self.codes())

    def test_a_disagreeing_wing_is_a_warning(self):
        self.set_wings({"command": [], "armoury": ["alder"]})
        codes = self.codes()
        self.assertIn(("alder", "wing_disagrees"), codes)


class CompositionTests(FixtureRepo):
    def test_squads_list_what_nobody_covers_and_wings_list_residents_without_cards(self):
        data = self.data("composition")
        squad = data["squads"][0]
        role = next(f for f in squad["fields"] if f["path"] == "abilities.combat_role")
        self.assertIn("alder", role["held"]["striker"])
        self.assertNotIn("striker", role["missing"])
        self.assertNotIn("non-combat", role["missing"])
        armoury = next(w for w in data["wings"] if w["id"] == "armoury")
        self.assertEqual(armoury["residents_without_card"], ["stranger"])


class DesignTests(FixtureRepo):
    def cast(self):
        cfg = load_config()
        schema = load_schema(self.cards / "_card.schema.json", cfg["ignore_fields"])
        records = select(load_cast(self.cards, self.cards / "_card.schema.json"))
        return design.Cast(records, schema, cfg)

    def test_a_copy_of_a_character_is_its_nearest_neighbour(self):
        cast = self.cast()
        alder = next(r for r in cast.records if r.id == "alder")
        traits = {f.path: alder.value(f.path) for f in cast.schema.fields
                  if f.path.startswith("stats.") and f.kind != "tags" and alder.value(f.path) is not None}
        found = self.data("whatif", traits=traits)["neighbours"][0]
        self.assertEqual((found["id"], found["score"] > 0.8), ("alder", True))

    def test_suggestions_keep_what_is_fixed_and_are_repeatable(self):
        fixed = {"stats.hair_colour": "silver"}
        first = self.data("suggest", fixed=fixed, count=3, seed=4)["suggestions"]
        self.assertEqual(first, self.data("suggest", fixed=fixed, count=3, seed=4)["suggestions"])
        self.assertEqual(len(first), 3)
        for sheet in first:
            self.assertEqual(sheet["traits"]["stats.hair_colour"], "silver")

    def test_suggested_apparent_ages_start_at_the_configured_floor(self):
        cast = self.cast()
        allowed = list(cast.schema.values("apparent_age"))
        floor = allowed.index(cast.cfg["suggest"]["min_apparent_age"])
        for seed in range(5):
            for sheet in design.suggest(cast, count=4, seed=seed):
                self.assertGreaterEqual(allowed.index(sheet["traits"]["apparent_age"]), floor)

    def test_age_bands_below_the_floor_are_not_proposed(self):
        view = self.data("view")["view"]
        self.assertIn("18–19", view["age"]["empty_bands"])
        self.assertNotIn("18–19", view["design_next"]["empty_age_bands"])

    def test_the_stub_of_a_suggestion_is_a_valid_card(self):
        schema = self.cards / "_card.schema.json"
        for category in ("playable", "staff"):
            traits = self.data("suggest", seed=2, count=1)["suggestions"][0]["traits"]
            markdown = self.data("stub", traits=traits, category=category)["markdown"]
            target = self.repo / "drafts" / f"{category}.md"
            target.parent.mkdir(exist_ok=True)
            target.write_text(markdown)
            self.assertEqual(validate(str(schema), [str(target)])[1], [])


class DefaultRepoTests(unittest.TestCase):
    """Default --repo is the host checkout; HTTP already passes --repo, so no server is needed."""

    def test_default_repo_is_the_host_checkout(self):
        from common.paths import repo_root

        host = service.default_repo()
        self.assertEqual(host.resolve(), repo_root().resolve())
        self.assertEqual(service.REPO.resolve(), host.resolve())
        aa_cards = APP_ROOT / "docs/design/characters"
        host_schema = host / "docs/design/characters/_card.schema.json"
        if not aa_cards.is_dir() and host_schema.is_file():
            self.assertNotEqual(host.resolve(), APP_ROOT.resolve())

    def test_cli_without_repo_reads_the_host(self):
        seen = {}

        def fake_respond(request, repo=None):
            seen["repo"] = Path(repo)
            seen["op"] = request.get("op")
            return {"ok": True, "contract": 1, "op": request.get("op"), "data": {}}, 0

        with patch.object(service, "respond", fake_respond), \
                patch.object(sys, "stdin", io.StringIO('{"op": "meta"}')), \
                contextlib.redirect_stdout(io.StringIO()):
            code = service.main([])
        self.assertEqual(code, 0)
        self.assertEqual(seen["op"], "meta")
        self.assertEqual(seen["repo"].resolve(), service.default_repo().resolve())

    def test_cli_repo_flag_overrides_the_default(self):
        seen = {}

        def fake_respond(request, repo=None):
            seen["repo"] = Path(repo)
            return {"ok": True, "contract": 1, "op": request.get("op"), "data": {}}, 0

        with tempfile.TemporaryDirectory() as tmp, \
                patch.object(service, "respond", fake_respond), \
                patch.object(sys, "stdin", io.StringIO('{"op": "meta"}')), \
                contextlib.redirect_stdout(io.StringIO()):
            code = service.main(["--repo", tmp])
        self.assertEqual(code, 0)
        self.assertEqual(seen["repo"].resolve(), Path(tmp).resolve())

    def test_handle_without_repo_uses_the_host_default(self):
        seen = {}

        class Capture:
            def __init__(self, repo):
                seen["repo"] = Path(repo)

        with patch.object(service, "_Context", Capture), \
                patch.dict(service.OPS, {"meta": lambda ctx, request: {}}):
            answer = service.handle({"op": "meta"})
        self.assertTrue(answer["ok"], answer)
        self.assertEqual(seen["repo"].resolve(), service.default_repo().resolve())


class ServiceTests(FixtureRepo):
    def test_every_answer_is_json_and_versioned(self):
        for op in ("meta", "view", "health", "composition"):
            answer = self.ask(op)
            self.assertEqual((answer["ok"], answer["contract"]), (True, 1), op)
            json.dumps(answer)

    def test_a_profile_has_neighbours_art_and_forms(self):
        profile = self.data("profile", id="alder")
        self.assertEqual(profile["art"]["locks"][0]["state"], "ok")
        self.assertEqual([f["id"] for f in profile["forms"]], ["alder/storm"])
        self.assertTrue(profile["neighbours"])
        self.assertTrue(self.data("profile", id="alder/storm")["neighbours"])

    def test_bad_requests_say_what_is_wrong(self):
        for request in ({"op": "nope"}, {"op": "profile", "id": "nobody"}, {"op": "view", "category": "ghost"},
                        {"op": "whatif", "traits": {"stats.build": "enormous"}},
                        {"op": "whatif", "traits": {"personality.traits": ["x"]}},
                        {"op": "suggest", "count": "many"}, {"op": "stub", "category": "ghost"}):
            answer = service.handle(request, self.repo)
            self.assertEqual((answer["ok"], answer["error"]), (False, "bad_request"), request)

    def test_an_invalid_card_is_reported_not_computed(self):
        shutil.copy(FIXTURES / "invalid/flint.md", self.cards / "flint.md")
        answer = self.ask("view")
        self.assertEqual((answer["ok"], answer["error"]), (False, "invalid_cards"))
        self.assertTrue(answer["problems"])

    def test_a_malformed_card_is_invalid_cards_naming_the_file(self):
        original = (self.cards / "alder.md").read_text()
        for name, (old, new) in MALFORMED.items():
            with self.subTest(name):
                (self.cards / "alder.md").write_text(original)
                self.edit_alder(old, new)
                answer = self.ask("view")
                self.assertEqual(answer.get("error"), "invalid_cards", answer)
                self.assertTrue(any(p.startswith("alder.md: ") for p in answer["problems"]),
                                answer["problems"])
                json.dumps(answer, ensure_ascii=False, allow_nan=False).encode("utf-8")

    def test_a_card_whose_file_name_is_not_utf8_is_invalid_cards(self):
        (self.cards / "ember.md").rename(self.cards / os.fsdecode(b"emb\xffr.md"))
        answer = self.ask("view")
        self.assertEqual(answer.get("error"), "invalid_cards", answer)
        self.assertTrue(any(p.startswith("emb\\udcffr.md: ") for p in answer["problems"]), answer["problems"])
        json.dumps(answer, ensure_ascii=False).encode("utf-8")

    def test_a_yaml_error_gives_the_line_in_the_card(self):
        self.edit_alder('role: "fixture role"', 'role: ]')
        line = (self.cards / "alder.md").read_text().splitlines().index("role: ]") + 1
        self.assertIn(f"alder.md: cannot be loaded: line {line}, column 7", self.ask("meta")["problems"][0])

    def test_a_failed_html_write_leaves_the_old_file_whole(self):
        path = Path(self.data("html")["path"])
        before = path.read_bytes()

        def half(target, text, **_):
            target.write_bytes(text[:100].encode())
            raise OSError("disk full")

        with patch.object(Path, "write_text", half), self.assertRaises(OSError):
            self.ask("html")
        self.assertEqual(path.read_bytes(), before)
        self.assertEqual([p.name for p in path.parent.iterdir()], [path.name])

    def test_html_is_written_under_temp(self):
        path = Path(self.data("html")["path"])
        self.assertTrue(path.is_relative_to(self.repo / "temp"))
        self.assertIn("<html", path.read_text(encoding="utf-8"))


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class CardSaveHashTests(unittest.TestCase):
    """A card save must name the hash it read; a missing or stale hash writes nothing."""

    REL = "docs/design/characters/playable/alder.md"

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.repo = Path(tmp.name)
        cards = self.repo / "docs/design/characters"
        playable = cards / "playable"
        playable.mkdir(parents=True)
        shutil.copy(SCHEMA, cards / "_card.schema.json")
        for src in (FIXTURES / "valid").glob("*.md"):
            shutil.copy(src, playable / src.name)
        self.card = playable / "alder.md"
        self.original = self.card.read_bytes()
        self.sha = hashlib.sha256(self.original).hexdigest()
        self.front_matter = service.handle({"op": "card", "path": self.REL}, self.repo)
        self.assertTrue(self.front_matter["ok"], self.front_matter)
        self.front_matter = dict(self.front_matter["data"]["front_matter"])
        self.front_matter["role"] = "saved role"

    def save(self, **extra):
        request = {"op": "card_save", "path": self.REL, "front_matter": self.front_matter, **extra}
        return service.handle(request, self.repo)

    def test_a_missing_hash_is_refused_and_the_card_is_unchanged(self):
        for extra in ({}, {"expected_sha256": None}, {"expected_sha256": ""},
                      {"expected_sha256": "   "}):
            with self.subTest(extra=extra):
                answer = self.save(**extra)
                self.assertEqual((answer["ok"], answer["error"]), (False, "bad_request"), answer)
                self.assertIn("expected_sha256", answer["message"])
                self.assertEqual(self.card.read_bytes(), self.original)

    def test_a_mismatched_hash_is_a_conflict_and_the_card_is_unchanged(self):
        answer = self.save(expected_sha256="0" * 64)
        self.assertEqual((answer["ok"], answer["error"]), (False, "conflict"), answer)
        self.assertEqual(answer["current_sha256"], self.sha)
        self.assertEqual(self.card.read_bytes(), self.original)

    def test_the_current_hash_lets_the_save_through(self):
        answer = self.save(expected_sha256=self.sha)
        self.assertTrue(answer["ok"], answer)
        self.assertTrue(answer["data"]["written"])
        self.assertNotEqual(self.card.read_bytes(), self.original)


if __name__ == "__main__":
    unittest.main()
