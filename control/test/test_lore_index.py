"""The /lore/index contract: entities, graph, loud failures, fixture parity."""

from __future__ import annotations

import json
import os
import shutil
import tempfile
import unittest
import urllib.error
import urllib.request
from pathlib import Path
from unittest.mock import patch

from rp_host import HOST as REPO_ROOT, needs_host
from src.dashboard.lore import index as lore_index
from src.dashboard.lore.index import (
    LORE_BIBLE_REL,
    SQUAD2_DOC_REL,
    WORLD_MAP_REL,
    LoreIndexError,
    build_index,
    dumps,
)
from src.server import serve
from src.server.accounts import bootstrap_overseer

FIXTURE = Path(__file__).parent / "fixtures" / "lore_index_v0.json"

EXPECTED_CHARACTER_IDS = [
    "charlotte", "scarlett", "sabine", "seraphine",
    "aurora", "rin", "melisande", "yuzuki",
    "blake", "delilah", "elizabeth", "inori",
    "thalassa", "aster", "circlet_guard",
    "louise", "maelis", "kestra", "victoria",
    "vaelen", "nyxara",
    "rose", "verity", "michiko", "maerith", "mireille", "izumi", "tsuki",
    "cord_bound_bailiff", "client", "childhood_friend",
]
EXPECTED_REGION_IDS = [
    "feline_homeland", "human_homeland", "eastern_empire",
    "eastern_island_offshoot", "sovereign_sanctum",
    "species_meeting_ground", "twins_homeland",
    "iron_conservatory", "quicksilver_gallery", "annex",
    "serpent_highland_clans", "serpent_river_clans", "fungal_hive",
    "feathered_saurians", "reef_tide_folk", "volcanic_scar", "southern_land",
    "the_wall", "elf_remnant", "bog_folk", "asia_remnant_ruins",
]


def _strip_lines(value):
    if isinstance(value, dict):
        return {k: (None if k == "line" else _strip_lines(v)) for k, v in value.items()}
    if isinstance(value, list):
        return [_strip_lines(item) for item in value]
    return value


class LoreIndexShapeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = REPO_ROOT
        cls.index = build_index(cls.repo)

    def test_version_and_plate(self) -> None:
        self.assertEqual(self.index["index_version"], 0)
        plate = self.index["plate"]
        world_map = json.loads((self.repo / WORLD_MAP_REL).read_text(encoding="utf-8"))
        continent = world_map["continent"]
        self.assertEqual(plate["path"], continent["plate_path"])
        self.assertEqual(plate["size"], continent["plate_size"])
        self.assertEqual(plate["sha256"], continent["plate_sha256"])

    def test_roster(self) -> None:
        ids = [c["id"] for c in self.index["characters"]]
        self.assertEqual(ids, EXPECTED_CHARACTER_IDS)
        by_id = {c["id"]: c for c in self.index["characters"]}
        self.assertEqual(by_id["charlotte"]["kind"], "playable")
        self.assertEqual(by_id["charlotte"]["squad"], 1)
        self.assertEqual(by_id["thalassa"]["kind"], "boss")
        self.assertEqual(by_id["rose"]["kind"], "elite")
        self.assertEqual(by_id["izumi"]["kind"], "figure")
        self.assertEqual(by_id["client"]["kind"], "anonymous")
        self.assertEqual(by_id["client"]["confidence"], "open")
        self.assertEqual(by_id["childhood_friend"]["confidence"], "open")

    def test_every_character_has_brief_or_lore_source(self) -> None:
        for char in self.index["characters"]:
            self.assertTrue(char["aliases"], char["id"])
            self.assertTrue(char["brief"] or char["lore"],
                            f"{char['id']}: no source at all")
            for ref in (char["brief"], char["lore"], char["squad_source"]):
                if ref is None:
                    continue
                self.assertTrue(ref["file"].endswith(".md"))
                self.assertTrue(ref["anchor"].startswith("#"))
                self.assertTrue(ref["quote"])
                self.assertIsInstance(ref["line"], int)

    def test_bible_quotes_exist_at_computed_lines(self) -> None:
        lines = (self.repo / LORE_BIBLE_REL).read_text(encoding="utf-8").splitlines()
        for char in self.index["characters"]:
            for ref in (char["lore"],):
                if ref is None:
                    continue
                self.assertIn(ref["quote"], lines[ref["line"] - 1],
                              f"{char['id']}: quote not on computed line")

    def test_squad2_has_bible_section_and_squad_source(self) -> None:
        by_id = {c["id"]: c for c in self.index["characters"]}
        for cid in ("aurora", "rin", "melisande", "yuzuki"):
            lore = by_id[cid]["lore"]
            self.assertIsNotNone(lore, cid)
            self.assertEqual(lore["file"], LORE_BIBLE_REL, cid)
            self.assertTrue(lore["quote"], cid)
            self.assertIsNotNone(by_id[cid]["squad_source"], cid)
            self.assertEqual(by_id[cid]["squad_source"]["file"], SQUAD2_DOC_REL)

    @needs_host("docs/design/bibles/lore_bible.md")
    def test_blake_delilah_elizabeth_inori_copy_bible_headers_when_present(self) -> None:
        # Copy a §5 header only when the bible actually has one. A name that
        # appears only on the §7 map is not a lore header.
        lines = (self.repo / LORE_BIBLE_REL).read_text(encoding="utf-8").splitlines()
        headers = [line.strip() for line in lines if line.startswith("### ")]
        by_id = {c["id"]: c for c in self.index["characters"]}
        table = {row[0]: row for row in lore_index._CHARACTERS}
        for cid, token in (
            ("blake", "Blake Hale"),
            ("delilah", "Delilah Morrow"),
            ("elizabeth", "Elizabeth Ashford"),
            ("inori", "Inori Kagura"),
        ):
            found = [header for header in headers if token in header]
            if found:
                self.assertEqual(table[cid][5], found[0], cid)
                self.assertTrue(table[cid][6], cid)
                self.assertIsNotNone(by_id[cid]["lore"], cid)
                self.assertEqual(by_id[cid]["lore"]["file"], LORE_BIBLE_REL, cid)
            else:
                self.assertIsNone(table[cid][5], cid)
                self.assertIsNone(table[cid][6], cid)
                self.assertIsNone(by_id[cid]["lore"], cid)

    def test_regions_pass_through_with_split_confidence(self) -> None:
        ids = [r["id"] for r in self.index["regions"]]
        self.assertEqual(ids, EXPECTED_REGION_IDS)
        for region in self.index["regions"]:
            self.assertIn(region["placement_confidence"], ("overseer", "inferred"))
            self.assertIn(region["coord_confidence"], ("overseer_reviewed", "drafted"))
            self.assertEqual(len(region["world_uv"]), 2)
            for link in region["characters"]:
                self.assertIn(link["id"], EXPECTED_CHARACTER_IDS)

    def test_factions_are_inferred_with_known_members(self) -> None:
        factions = {f["id"]: f for f in self.index["factions"]}
        self.assertEqual(sorted(factions),
                         ["charlottes_squad", "conservatory_faction", "flesh_smiths"])
        for faction in factions.values():
            self.assertEqual(faction["confidence"], "inferred")
            for member in faction["members"]:
                self.assertIn(member, EXPECTED_CHARACTER_IDS)
        self.assertNotIn("circlet_guard", factions["conservatory_faction"]["members"])

    def test_alias_table_has_no_collisions(self) -> None:
        seen: dict[str, str] = {}
        for char in self.index["characters"]:
            for alias in char["aliases"]:
                key = alias.lower()
                self.assertNotIn(key, seen, f"alias {alias!r} maps to both "
                                 f"{seen.get(key)!r} and {char['id']!r}")
                seen[key] = char["id"]

    def test_graph_covers_section7(self) -> None:
        graph = self.index["graph"]
        self.assertEqual(graph["source_anchor"], "#7-relationship-map")
        # §7 is generated from the cast cards (host/src/cast/relation_map.py); the Annex staff are
        # cards but not lore entities, so their nodes and edges stay out of the atlas graph.
        self.assertEqual(len(graph["edges"]), 48)
        self.assertEqual(len(graph["nodes"]), 25)
        nodes = {n["mermaid_id"]: n for n in graph["nodes"]}
        self.assertEqual(nodes["x_iron_conservatory"]["id"], "conservatory_faction")
        self.assertEqual(nodes["x_sovereign_sanctum"]["id"], "sovereign_sanctum")
        self.assertEqual(nodes["x_scarlett_client"]["id"], "client")
        self.assertEqual(nodes["x_childhood_friend"]["id"], "childhood_friend")
        self.assertEqual(nodes["x_circlet_guard"]["id"], "circlet_guard")
        self.assertEqual(nodes["c_charlotte"]["id"], "charlotte")
        for cid in ("blake", "delilah", "elizabeth", "inori"):
            self.assertEqual(nodes[f"c_{cid}"]["id"], cid)
            entry = next(c for c in self.index["characters"] if c["id"] == cid)
            self.assertIsNone(entry["squad"])
            self.assertIsNotNone(entry["brief"])
        self.assertEqual(nodes["c_aster"]["id"], "aster")
        self.assertFalse([m for m in nodes if m in ("c_cinder", "c_delphine", "c_juniper", "c_rook",
                                                    "c_sloane", "c_tally")])
        known = set(EXPECTED_CHARACTER_IDS) | set(EXPECTED_REGION_IDS) | {
            "charlottes_squad", "conservatory_faction", "flesh_smiths"}
        for edge in graph["edges"]:
            self.assertIn(edge["from"], known)
            self.assertIn(edge["to"], known)
            self.assertIn(edge["style"], lore_index.EDGE_STYLES)
            self.assertTrue(edge["label"], f"{edge['id']}: unlabeled edge")
            self.assertIsInstance(edge["source"]["line"], int)
        keys = [e["key"] for e in graph["edges"]]
        self.assertEqual(len(keys), len(set(keys)))

    def test_every_edge_comes_from_the_generated_block(self) -> None:
        text = (self.repo / LORE_BIBLE_REL).read_text(encoding="utf-8").split("\n")
        begin = next(i for i, line in enumerate(text, 1) if line.strip() == "<!-- relation-map:begin -->")
        end = next(i for i, line in enumerate(text, 1) if line.strip() == "<!-- relation-map:end -->")
        self.assertLess(begin, end)
        for edge in self.index["graph"]["edges"]:
            line = edge["source"]["line"]
            self.assertTrue(begin < line < end, f"{edge['id']} sits at line {line}, outside the generated block")
            self.assertIn(edge["source"]["quote"].split("|")[0].strip().split(" ")[0], text[line - 1])

    def test_subgraphs(self) -> None:
        subgraphs = {s["id"]: s for s in self.index["graph"]["subgraphs"]}
        self.assertEqual(sorted(subgraphs), ["bosses", "elites", "playable", "squad2"])
        self.assertEqual(subgraphs["playable"]["label"], "Playable")
        self.assertEqual(subgraphs["playable"]["members"],
                         ["c_charlotte", "c_scarlett", "c_sabine", "c_seraphine",
                          "c_blake", "c_delilah", "c_elizabeth", "c_inori"])
        self.assertEqual(subgraphs["squad2"]["members"],
                         ["c_aurora", "c_rin", "c_melisande", "c_yuzuki"])

    def test_character_links_collected_from_world_map(self) -> None:
        by_id = {c["id"]: c for c in self.index["characters"]}
        sabine_links = by_id["sabine"]["links"]
        self.assertEqual(len(sabine_links), 1)
        self.assertEqual(sabine_links[0]["region_id"], "feline_homeland")
        self.assertEqual(sabine_links[0]["role"], "origin")
        thalassa_regions = {link["region_id"] for link in by_id["thalassa"]["links"]}
        self.assertEqual(thalassa_regions, {"iron_conservatory"})

    def test_retired_names_cite_canon_rule_5(self) -> None:
        # #305: retired fiction is listed with its slot and §1 source, and is
        # never a live alias.
        rows = {r["name"]: r for r in self.index["retired_names"]}
        self.assertEqual(sorted(rows), ["Lady Séraphine", "Quicksilver Mirror",
                                        "Starlit Weaver-Duelist", "Séraphine"])
        self.assertEqual(rows["Starlit Weaver-Duelist"]["former_of"], "charlotte")
        self.assertEqual(rows["Lady Séraphine"]["former_of"], "aster")
        aliases = {a.lower() for c in self.index["characters"] for a in c["aliases"]}
        for name, row in rows.items():
            self.assertNotIn(name.lower(), aliases)
            self.assertEqual(row["source"]["anchor"], "#1-canon-rules")
            self.assertIsInstance(row["source"]["line"], int)

    def test_deterministic_output(self) -> None:
        self.assertEqual(dumps(build_index(self.repo)), dumps(self.index))

    def test_served_shape_is_fixture_plus_lines(self) -> None:
        fixture_shape = build_index(self.repo, include_lines=False)
        self.assertEqual(_strip_lines(self.index), fixture_shape)
        for char in fixture_shape["characters"]:
            for ref in (char["brief"], char["lore"], char["squad_source"]):
                if ref is not None:
                    self.assertIsNone(ref["line"])


class MermaidDialectTests(unittest.TestCase):
    """§7 may be hand drawn or generated from the cast cards; both dialects parse to the same shape."""

    @staticmethod
    def _parse(*body: str) -> dict:
        lines = ["## 7. Relationship map", "", "```mermaid", *body, "```", "", "## 8. Next"]
        return lore_index._parse_mermaid(lines, include_lines=True)

    def test_hand_dialect(self) -> None:
        parsed = self._parse(
            "flowchart TB", "  subgraph playable [Playable]", "    Charlotte[Charlotte]", "    Sabine[Sabine]",
            "  end", '  Client["Scarlett\'s client\\nintentional mystery"]', "",
            "  Client -.->|hired; deliberately withheld| Charlotte",
            "  Sabine -->|Field notes gate;\\nromance optional| Charlotte",
            "  Sabine <-->|Marginalia gate| Charlotte", "  Charlotte ---|twins| Sabine")
        self.assertEqual(parsed["subgraphs"]["playable"], {"label": "Playable", "members": ["Charlotte", "Sabine"]})
        self.assertEqual(parsed["nodes"]["Client"]["display"], "Scarlett's client intentional mystery")
        self.assertEqual([e["style"] for e in parsed["edges"]], ["dashed", "solid", "bidirectional", "undirected"])
        self.assertEqual(parsed["edges"][1]["label"], "Field notes gate; romance optional")

    def test_generated_dialect(self) -> None:
        parsed = self._parse(
            "flowchart LR", '  subgraph g_playable ["Playable"]', '    c_charlotte["Charlotte"]', '    c_sabine["Sabine"]',
            "  end", '  x_scarlett_client["Scarlett\'s client\\nintentional mystery"]', "",
            '  c_sabine <-.->|"Credited gate"| c_charlotte',
            '  c_sabine <-->|"A #quot;quoted#quot; #124; bar #35;1 and #96;tick#96;"| c_charlotte',
            '  c_sabine ---->|"long"| c_charlotte',
            '  c_sabine -...->|"long dashed"| c_charlotte',
            '  c_sabine -.-|"plain dashed"| c_charlotte',
            '  c_sabine -----|"long plain"| c_charlotte',
            '  c_sabine ~~~ c_charlotte')
        self.assertEqual(parsed["subgraphs"], {"playable": {"label": "Playable",
                                                           "members": ["c_charlotte", "c_sabine"]}})
        self.assertEqual([e["style"] for e in parsed["edges"]],
                         ["dashed", "bidirectional", "solid", "dashed", "dashed", "undirected"])
        self.assertEqual(parsed["edges"][1]["label"], 'A "quoted" | bar #1 and `tick`')
        self.assertEqual(parsed["nodes"]["c_charlotte"]["display"], "Charlotte")
        self.assertEqual(parsed["nodes"]["c_charlotte"]["subgraph"], "playable")

    def test_a_line_in_neither_dialect_still_fails(self) -> None:
        with self.assertRaisesRegex(LoreIndexError, "unparsed line"):
            self._parse("flowchart TB", "  Charlotte ==> Sabine")

    def test_prefixes_come_off_ids_not_off_names(self) -> None:
        kinds = {"charlotte": "playable", "client": "anonymous", "conservatory_faction": "faction"}
        resolve = lore_index.parse._resolve_node
        self.assertEqual(resolve("c_charlotte", "x", kinds), "charlotte")
        self.assertEqual(resolve("x_scarlett_client", "x", kinds), "client")
        self.assertEqual(resolve("x_iron_conservatory", "x", kinds), "conservatory_faction")
        self.assertEqual(resolve("Charlotte", "Charlotte", kinds), "charlotte")
        self.assertIsNone(resolve("c_nobody", "Nobody", kinds))

    def test_section7_blake_hale_resolves_to_the_playable_roster(self) -> None:
        # Live §7 draws Blake Hale as c_blake. The old roster stopped at Yuzuki,
        # so that node resolved to no known entity even though the card exists.
        kinds = {row[0]: row[2] for row in lore_index._CHARACTERS}
        resolve = lore_index.parse._resolve_node
        for cid, display in (
            ("blake", "Blake Hale"),
            ("delilah", "Delilah Morrow"),
            ("elizabeth", "Elizabeth Ashford"),
            ("inori", "Inori Kagura"),
        ):
            self.assertIn(cid, kinds, cid)
            self.assertEqual(resolve(f"c_{cid}", display, kinds), cid)
            self.assertEqual(resolve(display, display, kinds), cid)


class CommittedFixtureTests(unittest.TestCase):
    @needs_host("docs/design/bibles/lore_bible.md")
    def test_committed_fixture_matches_build(self) -> None:
        path = FIXTURE
        self.assertTrue(path.is_file(), f"fixture missing: {FIXTURE}")
        committed = json.loads(path.read_text(encoding="utf-8"))
        self.assertEqual(committed, build_index(REPO_ROOT, include_lines=False))

    @needs_host("docs/design/bibles/lore_bible.md")
    def test_committed_fixture_is_cleanly_formatted(self) -> None:
        path = FIXTURE
        self.assertEqual(path.read_text(encoding="utf-8"),
                         dumps(build_index(REPO_ROOT, include_lines=False)))


class LoudFailureTests(unittest.TestCase):
    """Mutation tests: a broken doc must fail the build, never serve stale."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.repo = Path(self._tmp.name)
        src = REPO_ROOT
        for rel in (WORLD_MAP_REL, LORE_BIBLE_REL, SQUAD2_DOC_REL):
            dst = self.repo / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src / rel, dst)
        shutil.copytree(src / "docs/design/characters",
                        self.repo / "docs/design/characters",
                        dirs_exist_ok=True)

    def _without_portraits(self) -> None:
        """Skip the portrait lookup (it needs the art files), so a build in the temp repo reaches the §7 graph."""
        from src.dashboard.lore import portraits as lore_portraits
        patcher = patch.object(lore_portraits, "portrait_map",
                               lambda repo, ids: {cid: None for cid in ids})
        patcher.start()
        self.addCleanup(patcher.stop)

    @needs_host("game/data/world_map/world_map.json")
    def test_duplicate_display_name_fails(self) -> None:
        # #322: the cast sheet showed the Cord-Bound Bailiff twice.
        from unittest import mock
        from src.dashboard.lore import index as lore_index
        from src.dashboard.lore import portraits as lore_portraits
        dup = ("bailiff_twin", "Cord-Bound Bailiff", "figure", None, None, None, None, "doc")
        portraits = dict(lore_portraits.PORTRAITS)
        portraits["bailiff_twin"] = portraits["cord_bound_bailiff"]
        with mock.patch.object(lore_index.parse, "_CHARACTERS", lore_index._CHARACTERS + (dup,)), \
                mock.patch.object(lore_portraits, "PORTRAITS", portraits):
            with self.assertRaisesRegex(LoreIndexError, "duplicate display name"):
                lore_index.build_index(REPO_ROOT)

    @needs_host("game/data/world_map/world_map.json")
    def test_bailiff_is_one_entity_with_alias(self) -> None:
        from src.dashboard.lore import index as lore_index
        index = lore_index.build_index(REPO_ROOT)
        rows = [c for c in index["characters"] if c["name"] == "Cord-Bound Bailiff"]
        self.assertEqual([c["id"] for c in rows], ["cord_bound_bailiff"])
        self.assertIn("Bailiff", rows[0]["aliases"])
        self.assertEqual(rows[0]["lore"]["anchor"], "#64-other-named-figures")

    def _mutate(self, rel: str, old: str, new: str) -> None:
        path = self.repo / rel
        text = path.read_text(encoding="utf-8")
        self.assertIn(old, text)
        path.write_text(text.replace(old, new, 1), encoding="utf-8")

    def _break_fence_close(self, text: str) -> str:
        lines = text.splitlines(keepends=True)
        start = next(i for i, line in enumerate(lines) if line.strip() == "```mermaid")
        close = next(i for i in range(start + 1, len(lines)) if lines[i].strip() == "```")
        lines[close] = lines[close].replace("```", "x", 1)
        return "".join(lines)

    @needs_host("game/data/world_map/world_map.json")
    def test_broken_mermaid_fence_fails(self) -> None:
        path = self.repo / LORE_BIBLE_REL
        path.write_text(self._break_fence_close(path.read_text(encoding="utf-8")),
                        encoding="utf-8")
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_renamed_relationship_section_fails(self) -> None:
        self._mutate(LORE_BIBLE_REL, "## 7. Relationship map", "## 7. Renamed map")
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_unknown_character_on_pin_fails(self) -> None:
        self._mutate(WORLD_MAP_REL, '"id": "sabine"', '"id": "sabine_who"')
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_missing_brief_fails(self) -> None:
        (self.repo / "docs/design/characters/playable/charlotte.md").unlink()
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_removed_quote_fails(self) -> None:
        self._mutate(LORE_BIBLE_REL, "Rose Halo's former star student",
                     "a rewritten identity line")
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_removed_retired_rule_fails(self) -> None:
        self._mutate(LORE_BIBLE_REL, "Boss 2's Lady Séraphine / Quicksilver Mirror",
                     "Boss 2's old names")
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)

    @needs_host("game/data/world_map/world_map.json")
    def test_unresolvable_graph_node_fails(self) -> None:
        self._without_portraits()
        path = self.repo / LORE_BIBLE_REL
        text = path.read_text(encoding="utf-8")
        self.assertIn('x_scarlett_client["Scarlett\'s client', text)
        text = text.replace('x_scarlett_client["Scarlett\'s client', 'x_stranger["Some unknown person')
        text = text.replace("x_scarlett_client", "x_stranger")
        path.write_text(text, encoding="utf-8")
        with self.assertRaisesRegex(LoreIndexError, "resolves to no known entity"):
            build_index(self.repo)

    @needs_host("docs/design/bibles/lore_bible.md", "game/data/world_map/world_map.json")
    def test_unresolvable_card_outside_the_staff_group_fails(self) -> None:
        # Only the Annex staff group is left out of the atlas; a card elsewhere that is no lore entity is loud.
        self._without_portraits()
        path = self.repo / LORE_BIBLE_REL
        text = path.read_text(encoding="utf-8")
        self.assertIn('c_michiko["Empress Michiko Kawashima"]', text)
        text = text.replace('c_michiko["Empress Michiko Kawashima"]', 'c_nobody["Nobody Known"]')
        text = text.replace("c_michiko", "c_nobody")
        path.write_text(text, encoding="utf-8")
        with self.assertRaisesRegex(LoreIndexError, "resolves to no known entity"):
            build_index(self.repo)

    @needs_host("docs/design/bibles/lore_bible.md", "game/data/world_map/world_map.json")
    def test_staff_nodes_and_their_edges_stay_out_of_the_atlas(self) -> None:
        self._without_portraits()
        full = (self.repo / LORE_BIBLE_REL).read_text(encoding="utf-8")
        self.assertIn("c_delphine", full)  # the generated map does draw the staff pairs
        graph = build_index(self.repo)["graph"]
        text = json.dumps(graph)
        for card in ("cinder", "delphine", "juniper", "rook", "sloane", "tally"):
            self.assertNotIn(f"c_{card}", text)
        self.assertNotIn("staff", [s["id"] for s in graph["subgraphs"]])

    @needs_host("game/data/world_map/world_map.json")
    def test_removed_plate_sha_fails(self) -> None:
        path = self.repo / WORLD_MAP_REL
        data = json.loads(path.read_text(encoding="utf-8"))
        del data["continent"]["plate_sha256"]
        path.write_text(json.dumps(data), encoding="utf-8")
        with self.assertRaises(LoreIndexError):
            build_index(self.repo)


class EndpointTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        env = patch.dict(os.environ, {
            "CA_HOME": tmp.name + "/ca",
            "ROGUE_PLAY_HOT": tmp.name + "/hot",
            "ROGUE_PLAY_DATA": tmp.name,
        })
        env.start()
        self.addCleanup(env.stop)
        self.token = bootstrap_overseer("test-overseer")
        self.server = serve("127.0.0.1", 0)
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        host, port = self.server.server_address[:2]
        self.base = f"http://{host}:{port}"

    def _get(self, path: str) -> tuple[int, dict]:
        request = urllib.request.Request(self.base + path, method="GET")
        request.add_header("Authorization", "Bearer " + self.token)
        try:
            with urllib.request.urlopen(request) as response:
                return response.status, json.loads(response.read().decode())
        except urllib.error.HTTPError as exc:
            try:
                return exc.code, json.loads(exc.read().decode())
            finally:
                exc.close()

    @needs_host("docs/design/bibles/lore_bible.md")
    def test_lore_index_serves_computed_lines(self) -> None:
        status, body = self._get("/lore/index")
        self.assertEqual(status, 200)
        self.assertEqual(body["index_version"], 0)
        charlotte = next(c for c in body["characters"] if c["id"] == "charlotte")
        self.assertIsInstance(charlotte["lore"]["line"], int)
        self.assertEqual(len(body["graph"]["edges"]), 48)

    @needs_host("docs/design/bibles/lore_bible.md")
    def test_fixture_shape_still_matches(self) -> None:
        status, body = self._get("/lore/index")
        self.assertEqual(status, 200)
        fixture = json.loads(FIXTURE.read_text(encoding="utf-8"))
        self.assertEqual(_strip_lines(body), fixture)


if __name__ == "__main__":
    unittest.main()
