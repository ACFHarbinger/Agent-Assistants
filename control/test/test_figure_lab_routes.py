"""The /figure-lab/* routes: model confinement, the landmark and proposal store, the trait map and subjects.

A synthetic repo (three invented cards, a small card schema, fake .glb files) and a temporary
studio store (ROGUE_PLAY_DATA). Most tests need neither PyYAML nor jsonschema: the card reader's
functions are fed records directly, or the reader is replaced by a stand-in. ``LiveReaderTests``
runs the real reader subprocess and skips where jsonschema is not installed.
"""

from __future__ import annotations

import importlib.util
import json
import os
import sys
import tempfile
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from datetime import UTC, datetime
from pathlib import Path
from unittest.mock import patch

from src.dashboard.cast.parser import Record
from src.dashboard.cast.schema import load_schema
from src.dashboard.figure_lab import routes, service, store
from src.server import routes as table

FIXTURES = Path(__file__).resolve().parent / "fixtures/figure_lab"

needs_jsonschema = unittest.skipUnless(importlib.util.find_spec("jsonschema"),
                                       "jsonschema is not installed for this interpreter")

# Enum orders are deliberately not alphabetical: the trait map must keep the schema's order.
SCHEMA = {
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "title": "probe card",
    "type": "object",
    "required": ["id", "name", "category", "stats"],
    "properties": {
        "id": {"$ref": "#/$defs/id"},
        "name": {"type": "string"},
        "category": {"enum": ["playable", "staff", "boss"]},
        "stats": {"$ref": "#/$defs/stats"},
        "forms": {"type": "array", "items": {
            "type": "object", "required": ["id", "kind"],
            "properties": {"id": {"$ref": "#/$defs/id"}, "name": {"type": ["string", "null"]},
                           "kind": {"enum": ["persona", "state"]},
                           "stats": {"$ref": "#/$defs/stats"}}}},
        "art": {"type": "object", "properties": {
            "locks": {"type": "array", "items": {
                "type": "object", "required": ["path"],
                "properties": {"form": {"type": ["string", "null"]},
                               "expression": {"type": ["string", "null"]},
                               "path": {"type": "string"},
                               "sha256": {"type": ["string", "null"]}}}}}},
    },
    "$defs": {
        "id": {"type": "string", "pattern": "^[a-z][a-z0-9_]*$"},
        "stats": {"type": "object", "properties": {
            "height_cm": {"type": ["integer", "null"]},
            "height_class": {"enum": ["tall", "short", "average", None]},
            "build": {"enum": ["stocky", "athletic", "slim", None]},
            "bust": {"enum": ["medium", "small", "large", "n/a", None]},
        }},
    },
}

CARDS = {
    "playable/testa-probe.md": """---
id: testa
name: "Testa Probe"
category: playable
stats:
  height_cm: 172
  height_class: tall
  build: athletic
  bust: large
forms:
  - id: storm
    kind: state
    stats:
      height_cm: 180
art:
  locks:
    - {path: game/art/concepts/probe/testa.png}
    - {path: game/art/concepts/probe/testa_storm.png, form: storm, expression: null}
---

# Testa Probe
""",
    "staff/probe-b.md": """---
id: probe_b
name: "Probe B"
category: staff
stats:
  height_cm: null
  height_class: short
  build: athletic
  bust: null
---
""",
    "staff/probe-c.md": """---
id: probe_c
name: "Probe C"
category: staff
stats:
  height_cm: 165
  height_class: null
  build: slim
  bust: small
---
""",
}

GLB = b"glTF\x02\x00\x00\x00fake-model-bytes"
PROFILE = {"height_scale": 1.0, "falloff": 0.07,
           "band_at": {"bust": 0.72, "waist": 0.62, "hips": 0.52},
           "bands": {"bust": {"width": 1.0, "depth": 1.0}, "waist": {"width": 0.97, "depth": 1.0},
                     "hips": {"width": 1.04, "depth": 1.0}}}
LANDMARKS = {"id": "testa", "asset": "concept:base:0:front", "view": "front",
             "frame": {"centre_x": 512, "floor_y": 1790, "crown_y": 140},
             "bands": {"bust": 0.72, "waist": 0.62, "hips": 0.52},
             "placed": ["crown", "floor", "waist"]}


def _temp(case: unittest.TestCase) -> Path:
    tmp = tempfile.TemporaryDirectory()
    case.addCleanup(tmp.cleanup)
    return Path(tmp.name).resolve()


def _patch(case: unittest.TestCase, patcher):
    value = patcher.start()
    case.addCleanup(patcher.stop)
    return value


def make_repo(repo: Path) -> Path:
    cards = repo / routes.CARDS_REL
    cards.mkdir(parents=True)
    (cards / "_card.schema.json").write_text(json.dumps(SCHEMA), encoding="utf-8")
    for rel, text in CARDS.items():
        (cards / rel).parent.mkdir(parents=True, exist_ok=True)
        (cards / rel).write_text(text, encoding="utf-8")
    models = repo / routes.MODELS_REL
    (models / "testa/tripo").mkdir(parents=True)
    (models / "testa/tripo/testa_tripo.glb").write_bytes(GLB)
    (models / "testa/kimi").mkdir(parents=True)
    (models / "testa/kimi/testa-neutral.glb").write_bytes(GLB + b"-kimi")
    (models / "probe_b/tripo").mkdir(parents=True)
    (models / "probe_b/tripo/other.glb").write_bytes(b"glTF-probe-b")
    return repo


class StoreCase(unittest.TestCase):
    """A synthetic repo as the host and a temporary studio store."""

    def setUp(self):
        self.repo = make_repo(_temp(self))
        self.data = _temp(self)
        _patch(self, patch.dict(os.environ, {"ROGUE_PLAY_DATA": str(self.data)}))
        _patch(self, patch.object(routes, "repo_root", return_value=self.repo))

    def call(self, method: str, path: str, query: dict | None = None, body: dict | None = None,
             account: dict | None = None):
        """Through the real route table, as the server calls it."""
        q = {k: [v] for k, v in (query or {}).items()}
        found = table.handle(method, path, q, body, b"", None, account=account)
        self.assertIsNotNone(found, f"{method} {path} is not claimed")
        return found

    def ok(self, status: int, method: str, path: str, **kw):
        found, body, ctype = self.call(method, path, **kw)
        self.assertEqual(found, status, body)
        return body, ctype

    def refused(self, status: int, method: str, path: str, **kw) -> str:
        found, body, ctype = self.call(method, path, **kw)
        self.assertEqual(found, status, body)
        self.assertIn("application/json", ctype)
        self.assertIsInstance(body["error"], str)
        return body["error"]


class WiringTests(unittest.TestCase):
    ROWS = (("GET", "/figure-lab/subjects"), ("GET", "/figure-lab/model"),
            ("GET", "/figure-lab/landmarks"), ("POST", "/figure-lab/landmarks"),
            ("GET", "/figure-lab/proposals"), ("POST", "/figure-lab/proposals"),
            ("GET", "/figure-lab/traitmap"))

    def test_the_routes_are_claimed_and_open_to_any_account_like_cast(self):
        for method, path in self.ROWS:
            with self.subTest(route=f"{method} {path}"):
                self.assertTrue(table.claims(method, path))
                self.assertFalse(table.overseer_route(method, path))
                row, _ = table.find(method, path)
                self.assertEqual(row.role, table.find("GET", "/cast/meta")[0].role)

    def test_other_methods_and_paths_are_not_claimed(self):
        for method, path in (("POST", "/figure-lab/subjects"), ("POST", "/figure-lab/model"),
                             ("DELETE", "/figure-lab/proposals"), ("GET", "/figure-lab/art"),
                             ("GET", "/figure-lab/model/x")):
            self.assertFalse(table.claims(method, path), f"{method} {path}")


class ModelTests(StoreCase):
    def get(self, **query):
        return self.call("GET", "/figure-lab/model", query=query)

    def test_a_listed_glb_is_served_as_bytes(self):
        self.assertEqual(self.get(id="testa", maker="tripo", file="testa_tripo.glb"),
                         (200, GLB, "model/gltf-binary"))

    def test_traversal_and_bad_names_are_404(self):
        outside = self.repo / "secret.glb"
        outside.write_bytes(b"secret")
        for query in ({"id": "testa", "maker": "tripo", "file": "../../probe_b/tripo/other.glb"},
                      {"id": "testa", "maker": "..", "file": "testa_tripo.glb"},
                      {"id": "..", "maker": "testa", "file": "tripo"},
                      {"id": "testa", "maker": "tripo", "file": str(outside)},
                      {"id": "testa", "maker": "tripo/../kimi", "file": "testa-neutral.glb"},
                      {"id": "testa%2F..", "maker": "tripo", "file": "testa_tripo.glb"},
                      {"id": "testa", "maker": "tripo"}, {"maker": "tripo", "file": "testa_tripo.glb"},
                      {"id": "testa", "maker": "tripo", "file": "gone.glb"}):
            with self.subTest(query=query):
                found, body, _ = self.get(**query)
                self.assertEqual(found, 404, body)
                self.assertIn("error", body)

    def test_wrong_extensions_are_404(self):
        folder = self.repo / routes.MODELS_REL / "testa/tripo"
        (folder / "notes.txt").write_text("x")
        (folder / "mesh.bin").write_bytes(GLB)
        (folder / "mesh.GLB").write_bytes(GLB)
        (folder / "dir.glb").mkdir()
        (folder / "disguised.glb").symlink_to(folder / "mesh.bin")  # a .glb name over a .bin file
        for file in ("notes.txt", "mesh.bin", "mesh.GLB", "dir.glb", "disguised.glb", "testa_tripo"):
            with self.subTest(file=file):
                self.assertEqual(self.get(id="testa", maker="tripo", file=file)[0], 404)

    def test_links_are_resolved_and_checked_again(self):
        folder = self.repo / routes.MODELS_REL / "testa/tripo"
        outside = self.repo / "secret.glb"
        outside.write_bytes(b"secret")
        # Still under characters/, but another character's folder.
        (folder / "borrowed.glb").symlink_to(self.repo / routes.MODELS_REL / "probe_b/tripo/other.glb")
        (folder / "escape.glb").symlink_to(outside)
        (folder / "same.glb").symlink_to(folder / "testa_tripo.glb")  # stays inside: served
        (self.repo / routes.MODELS_REL / "linked").symlink_to(self.repo / routes.MODELS_REL / "testa")
        (self.repo / routes.MODELS_REL / "testa/elsewhere").symlink_to(self.repo, target_is_directory=True)
        for query in ({"file": "borrowed.glb"}, {"file": "escape.glb"},
                      {"maker": "elsewhere", "file": "secret.glb"}):
            with self.subTest(query=query):
                self.assertEqual(self.get(**{"id": "testa", "maker": "tripo", **query})[0], 404)
        self.assertEqual(self.get(id="testa", maker="tripo", file="same.glb")[0], 200)
        # A character folder that is a link to another one is not that character's.
        self.assertEqual(self.get(id="linked", maker="tripo", file="testa_tripo.glb")[0], 404)
        listed = {(m["maker"], m["file"]) for m in routes.list_models(self.repo, "testa")}
        self.assertEqual(listed, {("kimi", "testa-neutral.glb"), ("tripo", "same.glb"),
                                  ("tripo", "testa_tripo.glb")})

    def test_models_are_listed_with_url_and_size(self):
        rows = routes.list_models(self.repo, "testa")
        self.assertEqual(rows, [
            {"maker": "kimi", "file": "testa-neutral.glb", "bytes": len(GLB) + 5,
             "url": "/figure-lab/model?id=testa&maker=kimi&file=testa-neutral.glb"},
            {"maker": "tripo", "file": "testa_tripo.glb", "bytes": len(GLB),
             "url": "/figure-lab/model?id=testa&maker=tripo&file=testa_tripo.glb"}])
        self.assertEqual(routes.list_models(self.repo, "probe_c"), [])
        self.assertEqual(routes.list_models(self.repo, "../x"), [])


class LandmarkTests(StoreCase):
    def test_post_then_get(self):
        moment = datetime(2026, 12, 16, 18, 30, tzinfo=UTC)
        with patch.object(store, "now", return_value=moment):
            saved, _ = self.ok(200, "POST", "/figure-lab/landmarks",
                               body={**LANDMARKS, "updated": "1999-01-01T00:00:00Z"})
        self.assertEqual(saved, {**LANDMARKS, "updated": "2026-12-16T18:30:00Z"})
        path = self.data / "studio/landmarks/testa/concept__base__0__front.json"
        self.assertEqual(json.loads(path.read_text()), saved)
        self.assertEqual([p.name for p in path.parent.iterdir()], [path.name])  # no temp file left
        got, _ = self.ok(200, "GET", "/figure-lab/landmarks",
                         query={"id": "testa", "asset": "concept:base:0:front"})
        self.assertEqual(got, saved)

    def test_a_model_asset_and_the_optional_fields(self):
        body = {"id": "testa", "asset": "model:tripo:testa_tripo.glb", "view": "side",
                "frame": {"centre_x": 0, "floor_y": 0, "crown_y": 1.0},
                "sha256": "a" * 64, "image_size": {"width": 1536, "height": 2048},
                "source": "game/art/models/characters/testa/tripo/testa_tripo.glb",
                "tool_version": "figure-lab 1", "heel_offset": 0.02, "yaw": -30, "pose": "a-pose",
                "notes": "hair counted out"}
        saved, _ = self.ok(200, "POST", "/figure-lab/landmarks", body=body)
        self.assertEqual({k: saved[k] for k in body}, body)
        self.assertEqual((saved["bands"], saved["placed"]), ({}, []))
        self.assertTrue((self.data / "studio/landmarks/testa/model__tripo__testa_tripo.glb.json").is_file())

    def test_missing_landmarks_are_404(self):
        self.refused(404, "GET", "/figure-lab/landmarks", query={"id": "testa", "asset": "concept:base:1:front"})
        self.refused(404, "GET", "/figure-lab/landmarks", query={"id": "nobody", "asset": "concept:base:0:front"})

    def test_bad_queries_are_400(self):
        for query in ({"id": "testa"}, {"asset": "concept:base:0:front"},
                      {"id": "../testa", "asset": "concept:base:0:front"},
                      {"id": "testa", "asset": "concept:base:0:../../x"},
                      {"id": "testa", "asset": "model:tripo:../x.glb"},
                      {"id": "testa", "asset": "concept:base:0:top"}):
            with self.subTest(query=query):
                self.refused(400, "GET", "/figure-lab/landmarks", query=query)

    def test_bad_bodies_are_refused_and_nothing_is_written(self):
        bad = {
            "unknown key": {**LANDMARKS, "extra": 1},
            "no frame": {k: v for k, v in LANDMARKS.items() if k != "frame"},
            "view differs from the key": {**LANDMARKS, "view": "side"},
            "floor above crown": {**LANDMARKS, "frame": {"centre_x": 1, "floor_y": 100, "crown_y": 900}},
            "not a number": {**LANDMARKS, "frame": {"centre_x": float("nan"), "floor_y": 9, "crown_y": 1}},
            "a boolean": {**LANDMARKS, "frame": {"centre_x": True, "floor_y": 9, "crown_y": 1}},
            "band out of range": {**LANDMARKS, "bands": {"waist": 1.2}},
            "unknown band": {**LANDMARKS, "bands": {"knees": 0.3}},
            "placed repeats": {**LANDMARKS, "placed": ["crown", "crown"]},
            "bad id": {**LANDMARKS, "id": "Testa/../x"},
            "bad asset": {**LANDMARKS, "asset": "concept:base:0:front/x"},
            "yaw out of range": {**LANDMARKS, "yaw": 400},
            "bad sha": {**LANDMARKS, "sha256": "xyz"},
            "absolute source": {**LANDMARKS, "source": "/home/x.png"},
            "source climbs": {**LANDMARKS, "source": "game/../../x.png"},
        }
        for name, body in bad.items():
            with self.subTest(name=name):
                self.refused(400, "POST", "/figure-lab/landmarks", body=body)
        self.refused(400, "POST", "/figure-lab/landmarks", body={})
        self.refused(404, "POST", "/figure-lab/landmarks", body={**LANDMARKS, "id": "nobody"})
        self.assertFalse((self.data / "studio").exists())

    def test_store_subfolder_and_file_symlinks_cannot_escape(self):
        outside = _temp(self)
        (self.data / "studio/landmarks").mkdir(parents=True, exist_ok=True)
        os.symlink(outside, self.data / "studio/landmarks/testa")
        msg = self.refused(400, "POST", "/figure-lab/landmarks", body=LANDMARKS)
        self.assertIn("leaves the studio store", msg)
        self.refused(400, "GET", "/figure-lab/landmarks",
                     query={"id": "testa", "asset": "concept:base:0:front"})
        self.assertEqual(list(outside.iterdir()), [])

        # A file symlink inside a real subfolder cannot read or overwrite outside the store either.
        (self.data / "studio/landmarks/testa").unlink()
        (self.data / "studio/landmarks/testa").mkdir()
        secret = outside / "secret.json"
        secret.write_text(json.dumps(LANDMARKS), encoding="utf-8")
        os.symlink(secret, self.data / "studio/landmarks/testa/concept__base__0__front.json")
        self.refused(400, "GET", "/figure-lab/landmarks",
                     query={"id": "testa", "asset": "concept:base:0:front"})
        self.refused(400, "POST", "/figure-lab/landmarks", body=LANDMARKS)
        self.assertEqual(json.loads(secret.read_text(encoding="utf-8")), LANDMARKS)

    def test_m2_landmark_fields_and_stale_hash(self):
        body = {**LANDMARKS, "sha256": "a" * 64, "form": "base", "pose": "front",
                "station_source": "marked", "confidence": "good", "root": "repo",
                "source": "game/art/concepts/probe/testa.png"}
        saved, _ = self.ok(200, "POST", "/figure-lab/landmarks", body=body)
        self.assertEqual(saved["form"], "base")
        self.assertEqual(saved["station_source"], "marked")
        fresh, _ = self.ok(200, "GET", "/figure-lab/landmarks",
                           query={"id": "testa", "asset": "concept:base:0:front", "sha256": "a" * 64})
        self.assertNotIn("stale", fresh)
        stale, _ = self.ok(200, "GET", "/figure-lab/landmarks",
                           query={"id": "testa", "asset": "concept:base:0:front", "sha256": "b" * 64})
        self.assertTrue(stale["stale"])
        self.assertIn("stale marks", stale["stale_reason"])

    def test_landmark_fixture_round_trips(self):
        body = json.loads((FIXTURES / "landmarks.json").read_text(encoding="utf-8"))
        checked = store.check_landmarks(body)
        self.assertEqual({k: checked[k] for k in body}, body)
        saved, _ = self.ok(200, "POST", "/figure-lab/landmarks", body=body)
        self.assertEqual({k: saved[k] for k in body}, body)
        got, _ = self.ok(200, "GET", "/figure-lab/landmarks",
                         query={"id": body["id"], "asset": body["asset"]})
        self.assertEqual(got, saved)


class ProposalTests(StoreCase):
    MOMENT = datetime(2026, 12, 16, 18, 30, 5, tzinfo=UTC)

    def create(self, **extra):
        with patch.object(store, "now", return_value=self.MOMENT):
            body, _ = self.ok(201, "POST", "/figure-lab/proposals",
                              body={"id": "testa", "asset": "concept:base:0:front", "note": "softer hips",
                                    "profile": PROFILE,
                                    "before": {"waist": {"width_cm": 70.1, "confidence": "good"}},
                                    "after": {"waist": {"width_cm": 68.0, "confidence": "good"},
                                              "ratios": {"waist_to_hips": 0.71},
                                              "scale_basis": "card_height"},
                                    **extra},
                              account={"name": "probe-agent", "role": "partner"})
        return body

    def test_a_replay_shot_is_stored_and_checked(self):
        shot = {"camera_preset": "front",
                "station_fractions": {"bust": 0.72, "waist": 0.62, "hips": 0.52},
                "excluded_spans": ["arms"], "crop": "full",
                "image_sha256": "c" * 64, "mesh_sha256": "d" * 64}
        body = self.create(shot=shot)
        self.assertEqual(body["shot"]["camera_preset"], "front")
        self.assertEqual(store.replay_proposal(body, "c" * 64, "d" * 64)["can_replay"], True)
        lost = store.replay_proposal(body, "e" * 64, "d" * 64)
        self.assertFalse(lost["can_replay"])
        self.assertIn("cannot be replayed", lost["reason"])

    def test_the_server_sets_created_and_forces_draft(self):
        body = self.create(state="accepted", created="1999-01-01T00:00:00Z")
        self.assertEqual((body["state"], body["created"]), ("draft", "2026-12-16T18:30:05Z"))
        self.assertEqual((body["proposal"], body["by"], body["note"]),
                         ("20261216T183005Z-1", "probe-agent", "softer hips"))
        self.assertEqual(body["profile"], PROFILE)
        stored = self.data / "studio/proposals/testa/20261216T183005Z-1.json"
        self.assertEqual(json.loads(stored.read_text()), body)

    def test_a_handoff_note_is_a_proposal_and_does_not_write_the_card(self):
        card = self.repo / routes.CARDS_REL / "playable/testa-probe.md"
        before = card.read_bytes()
        body = self.create(note="handoff proposal: hips width 1.00 -> 1.04; card is not written")
        self.assertEqual(body["state"], "draft")
        self.assertIn("card is not written", body["note"])
        self.assertEqual(card.read_bytes(), before)

    def test_two_in_one_second_get_their_own_files_and_are_listed_in_order(self):
        first, second = self.create(note="one"), self.create(note="two")
        self.assertEqual((first["proposal"], second["proposal"]), ("20261216T183005Z-1", "20261216T183005Z-2"))
        folder = self.data / "studio/proposals/testa"
        self.assertEqual(sorted(p.name for p in folder.iterdir()),
                         ["20261216T183005Z-1.json", "20261216T183005Z-2.json"])  # no temp file left
        listed, _ = self.ok(200, "GET", "/figure-lab/proposals", query={"id": "testa"})
        self.assertEqual([p["note"] for p in listed["proposals"]], ["one", "two"])
        self.assertEqual(self.ok(200, "GET", "/figure-lab/proposals", query={"id": "probe_b"})[0],
                         {"proposals": []})
        self.refused(400, "GET", "/figure-lab/proposals", query={})
        self.refused(400, "GET", "/figure-lab/proposals", query={"id": "../testa"})

    def test_only_draft_to_submitted_is_reachable(self):
        name = self.create()["proposal"]
        for state in ("accepted", "rejected"):
            self.refused(403, "POST", "/figure-lab/proposals",
                         body={"id": "testa", "proposal": name, "state": state})
            self.refused(403, "POST", "/figure-lab/proposals",
                         body={"id": "testa", "proposal": name, "state": state},
                         account={"name": "probe-agent", "role": "partner"})
        self.refused(409, "POST", "/figure-lab/proposals",
                     body={"id": "testa", "proposal": name, "state": "draft"})
        submitted, _ = self.ok(200, "POST", "/figure-lab/proposals",
                               body={"id": "testa", "proposal": name, "state": "submitted"})
        self.assertEqual(submitted["state"], "submitted")
        self.assertIn("submitted", submitted)
        stored = json.loads((self.data / f"studio/proposals/testa/{name}.json").read_text())
        self.assertEqual(stored, submitted)
        self.refused(409, "POST", "/figure-lab/proposals",
                     body={"id": "testa", "proposal": name, "state": "submitted"})
        accepted, _ = self.ok(200, "POST", "/figure-lab/proposals",
                              body={"id": "testa", "proposal": name, "state": "accepted"},
                              account={"name": "overseer", "role": "overseer"})
        self.assertEqual(accepted["state"], "accepted")
        self.assertFalse(accepted["card_diff"]["wrote_card"])
        self.assertIn("not written", accepted["card_diff"]["note"])
        self.refused(404, "POST", "/figure-lab/proposals",
                     body={"id": "testa", "proposal": "20261216T183005Z-9", "state": "submitted"})
        for body in ({"id": "testa", "proposal": "../x", "state": "submitted"},
                     {"id": "testa", "proposal": name, "state": "done"},
                     {"id": "testa", "proposal": name, "state": "submitted", "note": "x"},
                     {"id": "testa", "proposal": name}):
            self.refused(400, "POST", "/figure-lab/proposals", body=body)

    def test_a_hand_edited_state_that_is_not_ours_is_409_not_a_crash(self):
        name = self.create()["proposal"]
        path = self.data / f"studio/proposals/testa/{name}.json"
        for bad in (["draft"], {"s": "draft"}, None, "done", 3):
            with self.subTest(state=bad):
                record = json.loads(path.read_text())
                record["state"] = bad
                path.write_text(json.dumps(record))
                self.refused(409, "POST", "/figure-lab/proposals",
                             body={"id": "testa", "proposal": name, "state": "submitted"})
                self.assertEqual(json.loads(path.read_text())["state"], bad)  # left as it was

    def test_a_store_without_hard_links_is_500_and_leaves_no_file(self):
        with patch.object(store.os, "link", side_effect=OSError(1, "Operation not permitted")):
            message = self.refused(500, "POST", "/figure-lab/proposals",
                                   body={"id": "testa", "asset": "concept:base:0:front", "profile": PROFILE})
        self.assertIn("cannot publish", message)
        self.assertEqual(list((self.data / "studio/proposals/testa").iterdir()), [])

    def test_cm_with_a_scale_basis_stands_and_ratios_alone_need_none(self):
        base = {"id": "testa", "asset": "concept:base:0:front", "profile": PROFILE}
        for before in ({"waist": {"width_cm": 70, "scale_basis": "card_height"}},
                       {"waist": {"depth_cm": 20}, "scale_basis": "model_metres"},
                       {"waist": {"width_cm": None, "width_units": 0.2}, "scale_basis": "none"},
                       {"waist": {"width_units": 0.2, "scale_basis": "none"}, "ratios": {"waist_to_hips": 0.7}}):
            with self.subTest(before=before):
                self.ok(201, "POST", "/figure-lab/proposals", body={**base, "before": before})

    def test_the_lifecycle_table_matches_the_states(self):
        self.assertEqual(set(store.PROPOSAL_TRANSITIONS), set(store.STATES))
        self.assertEqual(store.ROUTE_TRANSITIONS, {("draft", "submitted")})
        for start, end in store.ROUTE_TRANSITIONS:
            self.assertIn(end, store.PROPOSAL_TRANSITIONS[start])

    def test_bad_proposals_are_refused_and_nothing_is_written(self):
        base = {"id": "testa", "asset": "concept:base:0:front", "profile": PROFILE}
        wide = {**PROFILE, "bands": {**PROFILE["bands"], "hips": {"width": 5, "depth": 1}}}
        bad = {
            "no profile": {k: v for k, v in base.items() if k != "profile"},
            "band out of range": {**base, "profile": wide},
            "band missing": {**base, "profile": {**PROFILE, "bands": {"bust": {"width": 1, "depth": 1}}}},
            "infinite height": {**base, "profile": {**PROFILE, "height_scale": float("inf")}},
            "unknown key": {**base, "verdict": "approved"},
            "bad confidence": {**base, "before": {"waist": {"confidence": "certain"}}},
            "bad reading": {**base, "after": {"waist": {"width_cm": -3}}},
            "unknown reading key": {**base, "after": {"waist": {"target_cm": 60}}},
            "note too long": {**base, "note": "x" * 3000},
            "bad asset": {**base, "asset": "concept:base:x:front"},
            "cm without a scale (band)": {**base, "after": {"waist": {"width_cm": 60, "scale_basis": "none"}}},
            "cm without a scale (block)": {**base, "before": {"hips": {"depth_cm": 25}, "scale_basis": "none"}},
            "bad block basis": {**base, "before": {"scale_basis": "pixels"}},
        }
        for name, body in bad.items():
            with self.subTest(name=name):
                self.refused(400, "POST", "/figure-lab/proposals", body=body)
        self.refused(404, "POST", "/figure-lab/proposals", body={**base, "id": "nobody"})
        self.assertFalse((self.data / "studio").exists())

    def test_store_subfolder_and_file_symlinks_cannot_escape(self):
        outside = _temp(self)
        (self.data / "studio/proposals").mkdir(parents=True, exist_ok=True)
        os.symlink(outside, self.data / "studio/proposals/testa")
        base = {"id": "testa", "asset": "concept:base:0:front", "profile": PROFILE}
        msg = self.refused(400, "POST", "/figure-lab/proposals", body=base)
        self.assertIn("leaves the studio store", msg)
        self.refused(400, "GET", "/figure-lab/proposals", query={"id": "testa"})
        self.refused(400, "POST", "/figure-lab/proposals",
                     body={"id": "testa", "proposal": "20261216T183005Z-1", "state": "submitted"})
        self.assertEqual(list(outside.iterdir()), [])

        # A file symlink inside a real subfolder must not leak through list or submit.
        (self.data / "studio/proposals/testa").unlink()
        (self.data / "studio/proposals/testa").mkdir()
        secret = outside / "secret.json"
        secret_payload = {"state": "draft", "secret": "outside"}
        secret.write_text(json.dumps(secret_payload), encoding="utf-8")
        os.symlink(secret, self.data / "studio/proposals/testa/20261216T183005Z-1.json")
        listed, _ = self.ok(200, "GET", "/figure-lab/proposals", query={"id": "testa"})
        self.assertEqual(listed, {"proposals": []})
        msg = self.refused(400, "POST", "/figure-lab/proposals",
                           body={"id": "testa", "proposal": "20261216T183005Z-1", "state": "submitted"})
        self.assertIn("leaves the studio store", msg)
        self.assertEqual(json.loads(secret.read_text(encoding="utf-8")), secret_payload)

    def test_twenty_concurrent_creates_in_one_second_have_no_race_or_loss(self):
        count = 20
        barrier = threading.Barrier(count)

        def worker(idx: int) -> dict:
            body = {"id": "testa", "asset": "concept:base:0:front",
                    "note": f"worker-{idx}", "profile": PROFILE}
            barrier.wait(timeout=5)
            return store.create_proposal(body, lambda: {"testa"}, by="stress-agent")

        with patch.object(store, "now", return_value=self.MOMENT), ThreadPoolExecutor(max_workers=count) as pool:
            futures = [pool.submit(worker, i) for i in range(count)]
            results = [future.result(timeout=15) for future in futures]

        self.assertEqual(len(results), count)
        expected_names = [f"20261216T183005Z-{i}" for i in range(1, count + 1)]
        self.assertEqual(sorted(r["proposal"] for r in results), sorted(expected_names))
        self.assertEqual({r["note"] for r in results}, {f"worker-{i}" for i in range(count)})

        folder = self.data / "studio/proposals/testa"
        entries = sorted(p.name for p in folder.iterdir())
        self.assertEqual(entries, sorted(f"{name}.json" for name in expected_names))
        self.assertFalse(any(name.startswith(".") for name in entries))
        for name in expected_names:
            stored = json.loads((folder / f"{name}.json").read_text(encoding="utf-8"))
            self.assertEqual(stored["proposal"], name)
            self.assertEqual(stored["state"], "draft")

        listed, _ = self.ok(200, "GET", "/figure-lab/proposals", query={"id": "testa"})
        self.assertEqual([p["proposal"] for p in listed["proposals"]], expected_names)

    def test_2d_and_3d_proposal_fixtures_round_trip(self):
        fixture_names = ("proposal_2d.json", "proposal_2d_none.json",
                         "proposal_3d.json", "proposal_3d_marked.json")
        for name in fixture_names:
            with self.subTest(fixture=name):
                body = json.loads((FIXTURES / name).read_text(encoding="utf-8"))
                checked = store.check_proposal(body)
                self.assertEqual(checked["id"], body["id"])
                self.assertEqual(checked["asset"], body["asset"])
                created, _ = self.ok(201, "POST", "/figure-lab/proposals", body=body)
                self.assertEqual(created["state"], "draft")
                self.assertEqual(created["before"], checked["before"])
                self.assertEqual(created["after"], checked["after"])
                self.assertEqual(created["profile"], checked["profile"])
                listed, _ = self.ok(200, "GET", "/figure-lab/proposals", query={"id": body["id"]})
                self.assertTrue(any(p["proposal"] == created["proposal"] for p in listed["proposals"]))


class CardIdTests(StoreCase):
    def test_ids_come_from_the_front_matter_of_each_card(self):
        (self.repo / routes.CARDS_REL / "_notes.md").write_text("---\nid: hidden\n---\n")
        (self.repo / routes.CARDS_REL / "staff/README.md").write_text("# id: readme\n")
        self.assertEqual(routes.card_ids(self.repo), {"testa", "probe_b", "probe_c"})
        self.assertEqual(routes.card_ids(self.repo / "nothing"), set())


def _records() -> list[Record]:
    """The same three cards as records, as the cast parser makes them."""
    testa = {"id": "testa", "name": "Testa Probe", "category": "playable",
             "stats": {"height_cm": 172, "height_class": "tall", "build": "athletic", "bust": "large"},
             "art": {"locks": [{"path": "game/art/concepts/probe/testa.png"},
                               {"path": "game/art/concepts/probe/testa_storm.png", "form": "storm",
                                "expression": None}]}}
    storm = {**testa, "stats": {**testa["stats"], "height_cm": 180}}
    probe_b = {"id": "probe_b", "name": "Probe B", "category": "staff",
               "stats": {"height_cm": None, "height_class": "short", "build": "athletic", "bust": None}}
    probe_c = {"id": "probe_c", "name": "Probe C", "category": "staff",
               "stats": {"height_cm": 165, "height_class": None, "build": "slim", "bust": "small"}}
    return [Record("probe_b", "probe_b", "Probe B", "Probe B", "staff", probe_b, "probe-b.md"),
            Record("probe_c", "probe_c", "Probe C", "Probe C", "staff", probe_c, "probe-c.md"),
            Record("testa", "testa", "Testa Probe", "Testa Probe", "playable", testa, "testa-probe.md"),
            Record("testa/storm", "testa", "Testa Probe", "Testa Probe (storm)", "playable", storm,
                   "testa-probe.md", "storm", "state")]


EXPECTED_TRAITMAP = {
    "x": {"field": "height_class", "values": ["tall", "short", "average"]},
    "y": {"field": "build", "values": ["stocky", "athletic", "slim"]},
    "split": {"field": "bust", "values": ["medium", "small", "large", "n/a"]},
    "cells": [{"x": "tall", "y": "athletic", "count": 1, "ids": ["testa"], "split": {"large": 1}},
              {"x": "short", "y": "athletic", "count": 1, "ids": ["probe_b"], "split": {"unknown": 1}}],
    "empty": [{"x": x, "y": y} for x in ("tall", "short", "average") for y in ("stocky", "athletic", "slim")
              if (x, y) not in {("tall", "athletic"), ("short", "athletic")}],
    "unknown": {"count": 1, "ids": ["probe_c"]},
}


class ReaderFunctionTests(unittest.TestCase):
    """The card reader's functions, fed records: no PyYAML or jsonschema needed."""

    def setUp(self):
        folder = _temp(self)
        (folder / "_card.schema.json").write_text(json.dumps(SCHEMA), encoding="utf-8")
        self.schema = load_schema(folder / "_card.schema.json")

    def test_traitmap_keeps_schema_order_and_lists_empty_cells_and_unknowns(self):
        got = service.traitmap(_records(), self.schema, "height_class", "build", "bust")
        self.assertEqual(got, EXPECTED_TRAITMAP)
        self.assertNotEqual(got["x"]["values"], sorted(got["x"]["values"]))
        self.assertNotEqual(got["y"]["values"], sorted(got["y"]["values"]))
        # The form is not a second character.
        self.assertEqual(sum(c["count"] for c in got["cells"]) + got["unknown"]["count"], 3)

    def test_a_tbd_word_is_unknown_and_never_placed(self):
        records = _records()
        records[0].data["stats"]["build"] = "TBD"
        got = service.traitmap(records, self.schema)
        self.assertEqual(got["unknown"], {"count": 2, "ids": ["probe_b", "probe_c"]})
        self.assertNotIn("split", got)
        self.assertTrue(all("split" not in c for c in got["cells"]))

    def test_axes_must_be_one_value_fields_of_the_schema(self):
        self.assertEqual(service.traitmap(_records(), self.schema, "stats.build", "height_class")["x"]["field"],
                         "build")
        for x, y in (("height_cm", "build"), ("hair", "build"), ("build", "build"), ("build", "")):
            with self.subTest(x=x, y=y), self.assertRaises(service.Refusal) as caught:
                service.traitmap(_records(), self.schema, x, y or None)
            self.assertEqual(caught.exception.status, 400)

    def test_subjects_carry_card_targets_concepts_and_forms(self):
        got = service.subjects(_records())["subjects"]
        self.assertEqual([s["id"] for s in got], ["probe_b", "probe_c", "testa"])
        testa = got[2]
        self.assertEqual(testa["targets"],
                         {"height_cm": 172, "height_class": "tall", "build": "athletic", "bust": "large"})
        self.assertEqual(testa["concepts"], [
            {"form": "base", "lock": 0, "expression": None, "path": "game/art/concepts/probe/testa.png",
             "sha256": None, "art_url": "/cast/art?id=testa&index=0"},
            {"form": "storm", "lock": 1, "expression": None, "path": "game/art/concepts/probe/testa_storm.png",
             "sha256": None, "art_url": "/cast/art?id=testa&index=1"}])
        self.assertEqual(testa["forms"], [{"id": "storm", "kind": "state", "label": "Testa Probe (storm)",
                                           "targets": {"height_cm": 180, "height_class": "tall",
                                                       "build": "athletic", "bust": "large"}}])
        self.assertEqual(got[0]["targets"],
                         {"height_cm": None, "height_class": "short", "build": "athletic", "bust": None})
        self.assertEqual(got[0]["concepts"], [])
        self.assertNotIn("models", testa)  # added by the route, not the reader


class ReaderRouteTests(StoreCase):
    """subjects and traitmap over a stand-in reader; the envelope of the real one."""

    def test_subjects_get_their_models_from_the_route(self):
        reader = {"subjects": [{"id": "testa", "concepts": []}, {"id": "probe_c", "concepts": []}]}
        asked = []
        _patch(self, patch.object(routes, "run", side_effect=lambda request: (asked.append(request) or
                                                                               (200, json.loads(json.dumps(reader))))))
        body, _ = self.ok(200, "GET", "/figure-lab/subjects")
        self.assertEqual(asked, [{"op": "subjects"}])
        self.assertEqual([m["file"] for m in body["subjects"][0]["models"]],
                         ["testa-neutral.glb", "testa_tripo.glb"])
        self.assertEqual(body["subjects"][1]["models"], [])

    def test_lineup_table_height_is_shown_beside_the_card(self):
        manifest = {"characters": [{"character": "Testa Probe", "body_crown_m": 1.80}]}
        path = self.repo / routes.LINEUP_REL
        path.write_text(json.dumps(manifest), encoding="utf-8")
        reader = {"subjects": [{"id": "testa", "name": "Testa Probe",
                                "targets": {"height_cm": 172}, "concepts": []}]}
        with patch.object(routes, "run", return_value=(200, reader)):
            body, _ = self.ok(200, "GET", "/figure-lab/subjects")
        testa = body["subjects"][0]
        self.assertEqual(testa["lineup_height_cm"], 180.0)
        self.assertEqual(testa["lineup_minus_card_cm"], 8.0)

    def test_traitmap_passes_its_axes_and_checks_their_names(self):
        asked = []
        _patch(self, patch.object(routes, "run", side_effect=lambda request: (asked.append(request) or (200, {}))))
        self.ok(200, "GET", "/figure-lab/traitmap")
        self.ok(200, "GET", "/figure-lab/traitmap", query={"x": "build", "y": "bust", "split": "height_class"})
        self.refused(400, "GET", "/figure-lab/traitmap", query={"x": "build; rm"})
        self.assertEqual(asked, [{"op": "traitmap", "x": "height_class", "y": "build"},
                                 {"op": "traitmap", "x": "build", "y": "bust", "split": "height_class"}])

    def run_with(self, stdout: str, code: int = 0, *, sleep: float = 0, timeout: float = 30):
        script = _temp(self) / "reader.py"
        script.write_text(f"import sys, time\ntime.sleep({sleep})\nsys.stdout.write({stdout!r})\n"
                          f"sys.exit({code})\n", encoding="utf-8")
        with patch("sys.stderr"):
            return routes.run({"op": "subjects"}, command=[sys.executable, str(script)], timeout=timeout)

    def test_the_readers_answer_becomes_status_and_body(self):
        self.assertEqual(self.run_with(json.dumps({"ok": True, "data": {"subjects": []}})),
                         (200, {"subjects": []}))
        self.assertEqual(self.run_with(json.dumps({"ok": False, "status": 422, "error": "1 problem(s)",
                                                   "problems": ["a.md: x"]})),
                         (422, {"error": "1 problem(s)", "problems": ["a.md: x"]}))
        self.assertEqual(self.run_with(json.dumps({"ok": False, "status": 400, "error": "no"})),
                         (400, {"error": "no"}))
        for status, body in (self.run_with("", 1), self.run_with("not json"),
                             self.run_with('{"ok": true}', 1)):
            self.assertEqual((status, body), (500, {"error": "the card reader failed"}))
        self.assertEqual(self.run_with("", sleep=5, timeout=0.2)[0], 504)

    def test_an_interpreter_without_the_dependencies_answers_503(self):
        # -S leaves site-packages off the path, as an interpreter without them would.
        status, body = routes.run({"op": "subjects"}, command=[sys.executable, "-S", "-m", routes.MODULE])
        self.assertEqual(status, 503, body)
        self.assertIn("not installed", body["error"])

    def test_a_checkout_without_cards_answers_503_not_500(self):
        _patch(self, patch.object(routes, "repo_root", return_value=_temp(self)))
        status, body = routes.run({"op": "traitmap"}, command=[sys.executable, "-m", routes.MODULE])
        self.assertEqual(status, 503, body)


@needs_jsonschema
class LiveReaderTests(StoreCase):
    """The real reader subprocess over the synthetic cards."""

    def test_subjects(self):
        body, _ = self.ok(200, "GET", "/figure-lab/subjects")
        got = {s["id"]: s for s in body["subjects"]}
        self.assertEqual(sorted(got), ["probe_b", "probe_c", "testa"])
        self.assertEqual(got["testa"]["targets"]["height_cm"], 172)
        self.assertEqual(got["probe_b"]["targets"]["bust"], None)
        self.assertEqual([c["art_url"] for c in got["testa"]["concepts"]],
                         ["/cast/art?id=testa&index=0", "/cast/art?id=testa&index=1"])
        self.assertEqual(got["testa"]["forms"][0]["targets"]["height_cm"], 180)
        self.assertEqual(len(got["testa"]["models"]), 2)
        self.assertEqual(got["probe_c"]["models"], [])

    def test_traitmap(self):
        body, _ = self.ok(200, "GET", "/figure-lab/traitmap", query={"split": "bust"})
        self.assertEqual(body, EXPECTED_TRAITMAP)
        self.refused(400, "GET", "/figure-lab/traitmap", query={"x": "height_cm"})

    def test_an_invalid_card_is_422_with_the_problems(self):
        card = self.repo / routes.CARDS_REL / "staff/probe-c.md"
        card.write_text(card.read_text().replace("build: slim", "build: wobbly"))
        found, body, _ = self.call("GET", "/figure-lab/subjects")
        self.assertEqual(found, 422, body)
        self.assertTrue(any(p.startswith("probe-c.md") for p in body["problems"]), body)


if __name__ == "__main__":
    unittest.main()
