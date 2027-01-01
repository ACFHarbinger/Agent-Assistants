"""``/ca/vault`` over HTTP: notes, backlinks, conflicts, and card sources."""

from __future__ import annotations

import unittest
from importlib.util import find_spec
from pathlib import Path

from src.agents import knowledge
from src.agents.routes import ANY, OVERSEER
from src.agents.routes import vault as family
from src.agents.vault import anchors as anchor_mod

from support import ServerCase


class RouteRowsTest(unittest.TestCase):
    def test_roles(self) -> None:
        rows = {(row.method, row.path): row.role for row in family.ROUTES}
        self.assertEqual(rows[("GET", "/ca/vault")], ANY)
        self.assertEqual(rows[("POST", "/ca/vault")], OVERSEER)
        self.assertEqual(rows[("POST", "/ca/vault/notes")], OVERSEER)
        self.assertEqual(rows[("GET", "/ca/vault/notes/{id}/backlinks")], ANY)
        self.assertEqual(rows[("POST", "/ca/vault/obsidian")], OVERSEER)
        self.assertEqual(rows[("GET", "/ca/vault/mounts")], ANY)
        self.assertEqual(rows[("POST", "/ca/vault/import")], OVERSEER)
        self.assertTrue(all(role in (ANY, OVERSEER) for role in rows.values()))


class VaultHttpTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        knowledge.reset()
        self.start()
        self.folder = self.home / "notes"
        self.folder.mkdir()
        status, _headers, payload = self.call("POST", "/ca/vault", {"path": str(self.folder)})
        self.assertEqual(status, 200, payload)
        self.assertEqual(Path(payload["root"]), self.folder.resolve())

    def test_create_get_patch_backlinks_and_search(self) -> None:
        status, _, created = self.call(
            "POST",
            "/ca/vault/notes",
            {"title": "Simplex", "body": "the method", "supertags": ["Concept"]},
        )
        self.assertEqual(status, 200, created)
        target = created["id"]
        status, _, lecture = self.call(
            "POST",
            "/ca/vault/notes",
            {"title": "Lecture", "body": "See [[Simplex]] and $x+y$."},
        )
        self.assertEqual(status, 200, lecture)
        status, _, listed = self.call("GET", "/ca/vault/notes")
        self.assertEqual(status, 200)
        self.assertEqual(len(listed["notes"]), 2)
        status, _, loaded = self.call("GET", f"/ca/vault/notes/{target}")
        self.assertEqual(loaded["body"], "the method")
        status, _, links = self.call("GET", f"/ca/vault/notes/{target}/backlinks")
        self.assertEqual(status, 200)
        self.assertEqual(links["backlinks"][0]["id"], lecture["id"])
        status, _, hits = self.call("GET", "/ca/vault/search?query=simplex")
        self.assertGreaterEqual(len(hits["hits"]), 1)
        status, _, patched = self.call(
            "PATCH",
            f"/ca/vault/notes/{lecture['id']}",
            {"body": "See [[Simplex]] again.", "base_sha256": lecture["sha256"]},
        )
        self.assertEqual(status, 200, patched)
        self.assertIn("again", patched["body"])

    def test_conflict_is_409_then_keep_theirs(self) -> None:
        _, _, note = self.call("POST", "/ca/vault/notes", {"title": "Shared", "body": "base"})
        path = self.folder / note["path"]
        path.write_text(path.read_text(encoding="utf-8").replace("base", "theirs"), encoding="utf-8")
        status, _, payload = self.call(
            "PATCH",
            f"/ca/vault/notes/{note['id']}",
            {"body": "mine", "base_sha256": note["sha256"]},
        )
        self.assertEqual(status, 409, payload)
        status, _, open_rows = self.call("GET", "/ca/vault/conflicts")
        self.assertEqual(len(open_rows["conflicts"]), 1)
        other = self.home / "other"
        other.mkdir()
        for endpoint in ("/ca/vault", "/ca/vault/obsidian"):
            status, _, payload = self.call("POST", endpoint, {"path": str(other)})
            self.assertEqual(status, 409, payload)
            self.assertEqual(self.call("GET", "/ca/vault/conflicts")[2], open_rows)
            self.assertEqual(self.call("GET", "/ca/vault")[2]["root"], str(self.folder.resolve()))
        status, _, resolved = self.call(
            "POST",
            f"/ca/vault/conflicts/{note['id']}/resolve",
            {"choice": "keep_theirs"},
        )
        self.assertEqual(status, 200, resolved)
        _, _, loaded = self.call("GET", f"/ca/vault/notes/{note['id']}")
        self.assertEqual(loaded["body"], "theirs")

    def test_root_switch_retires_old_ids_before_writing_in_new_folder(self) -> None:
        self._check_root_switch()

    @unittest.skipUnless(find_spec("pycozo") and find_spec("cozo_embedded"), "Cozo unavailable")
    def test_root_switch_with_persistent_index(self) -> None:
        from src.knowledge.adapters import CozoVaultStore

        knowledge.set_store(CozoVaultStore())
        self.addCleanup(knowledge.reset)
        self._check_root_switch()

    def _check_root_switch(self) -> None:
        _, _, note = self.call("POST", "/ca/vault/notes", {"title": "Foo", "body": "first"})
        first = self.folder / note["path"]
        original = first.read_bytes()
        other = self.home / "other"
        other.mkdir()
        second = other / note["path"]
        second.write_text("unrelated markdown", encoding="utf-8")
        status, _, payload = self.call("POST", "/ca/vault", {"path": str(other)})
        self.assertEqual(status, 200, payload)

        url = f"/ca/vault/notes/{note['id']}"
        self.assertEqual(self.call("PATCH", url, {"body": "stale"})[0], 404)
        self.assertEqual(self.call("POST", url + "/move", {"directory": "new"})[0], 404)
        self.assertEqual(self.call("DELETE", url)[0], 404)
        self.assertEqual(second.read_text(encoding="utf-8"), "unrelated markdown")
        self.assertEqual(first.read_bytes(), original)

        status, _, payload = self.call("POST", "/ca/vault", {"path": str(self.folder)})
        self.assertEqual(status, 200, payload)
        self.assertEqual(self.call("GET", url)[2]["body"], "first")

    def test_card_sources_and_anchors(self) -> None:
        body = f"A limitation. {anchor_mod.STAR} ^lim-1\n"
        _, _, note = self.call("POST", "/ca/vault/notes", {"title": "Run", "body": body})
        status, _, anchors = self.call("GET", f"/ca/vault/notes/{note['id']}/anchors")
        self.assertEqual(status, 200)
        self.assertEqual(anchors["anchors"][0]["slug"], "lim-1")
        self.assertTrue(anchors["anchors"][0]["starred"])
        status, _, sources = self.call("GET", f"/ca/vault/notes/{note['id']}/card-sources")
        self.assertEqual(status, 200)
        self.assertEqual(sources["card_sources"][0]["slug"], "lim-1")
        card_id = sources["card_sources"][0]["id"]
        status, _, accepted = self.call("POST", f"/ca/vault/card-sources/{card_id}/accept", {})
        self.assertEqual(status, 200, accepted)
        self.assertEqual(accepted["status"], "in_sync")

    def test_move_delete_and_reconcile(self) -> None:
        _, _, note = self.call("POST", "/ca/vault/notes", {"title": "Draft", "body": "alpha"})
        status, _, moved = self.call(
            "POST", f"/ca/vault/notes/{note['id']}/move", {"directory": "inbox"}
        )
        self.assertEqual(status, 200, moved)
        self.assertEqual(moved["path"], "inbox/Draft.md")
        status, _, deleted = self.call("DELETE", f"/ca/vault/notes/{note['id']}")
        self.assertEqual(status, 200, deleted)
        self.assertTrue(deleted["trash_path"].startswith(".trash/"))
        status, _, report = self.call("POST", "/ca/vault/reconcile", {})
        self.assertEqual(status, 200, report)

    def test_empty_title_is_400(self) -> None:
        status, _, payload = self.call("POST", "/ca/vault/notes", {"title": "  ", "body": "x"})
        self.assertEqual(status, 400, payload)

    def test_missing_note_is_404(self) -> None:
        status, _, payload = self.call("GET", "/ca/vault/notes/nope")
        self.assertEqual(status, 404, payload)
        self.assertTrue(payload["error"].endswith(": nope"), payload)
        status, _, deleted = self.call("DELETE", "/ca/vault/notes/nope")
        self.assertEqual(status, 404, deleted)
        self.assertTrue(deleted["error"].endswith(": nope"), deleted)


if __name__ == "__main__":
    unittest.main()
