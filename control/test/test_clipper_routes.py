"""HTTP routes for the web clipper."""

from __future__ import annotations

from pathlib import Path

from src.agents.clipper.token import load_or_create_token
from src.agents.plugins.knowledge import current_store, set_store
from src.agents.routes import OPEN, OVERSEER, all_routes
from src.server import accounts
from src.server import routes as server_routes

from support import ServerCase

ARTICLE = "<article><p>Readable article body for the clipper listener.</p></article>"


class ClipperTableTest(ServerCase):
    def test_rows_roles_and_body_limit(self) -> None:
        rows = {(r.method, r.path): r for r in all_routes() if r.path.startswith("/ca/clipper")}
        self.assertEqual(rows["GET", "/ca/clipper/status"].role, OVERSEER)
        self.assertEqual(rows["POST", "/ca/clipper/clip"].role, OPEN)
        table = server_routes.table()
        self.assertGreaterEqual(table.body_limit(rows["POST", "/ca/clipper/clip"]), 1_500_000)


class ClipperHttpTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        set_store(None)
        self.addCleanup(set_store, None)
        self.start()
        self.token = load_or_create_token()

    def test_status_needs_overseer_and_returns_the_token(self) -> None:
        status, _, body = self.call("GET", "/ca/clipper/status")
        self.assertEqual(status, 200, body)
        self.assertEqual(body["path"], "/ca/clipper/clip")
        self.assertEqual(body["host"], "127.0.0.1")
        self.assertEqual(body["token"], self.token)
        self.assertGreaterEqual(len(body["token"]), 32)

    def test_preview_does_not_write_and_commit_does(self) -> None:
        body = {
            "url": "https://example.com/a",
            "title": "Example",
            "html": ARTICLE,
            "commit": False,
        }
        status, _, preview = self.call(
            "POST",
            "/ca/clipper/clip",
            body,
            token=self.token,
        )
        self.assertEqual(status, 200, preview)
        self.assertIn("Readable article body", preview["markdown"])
        self.assertIsNone(preview["path"])
        self.assertFalse((self.home / "vault" / "clips").exists())

        body = {
            "url": "https://example.com/a",
            "title": "Example",
            "html": "<article><p>Readable article body for the clipper listener.</p>"
            '<img src="a.png"></article>',
            "commit": True,
        }
        status, _, filed = self.call("POST", "/ca/clipper/clip", body, token=self.token)
        self.assertEqual(status, 200, filed)
        self.assertTrue(filed["path"].startswith("clips/"))
        self.assertIn("1 image could not be captured", filed["warnings"])
        note = current_store().get_node(filed["id"])
        self.assertEqual(note["supertags"], ["WebClip"])
        self.assertEqual(note["web_clip"]["source_url"], "https://example.com/a")
        vault_file = self.home / "vault" / filed["path"]
        if vault_file.is_file():
            raw = vault_file.read_text(encoding="utf-8")
            self.assertIn('supertags: ["WebClip"]', raw)
            self.assertIn('source_url: "https://example.com/a"', raw)
        schema = Path(__file__).resolve().parents[2] / "schemas" / "029_web_clip.cozo"
        self.assertTrue(schema.is_file())
        self.assertIn(":create web_clip", schema.read_text(encoding="utf-8"))

    def test_missing_token_is_401(self) -> None:
        status, _, body = self.call(
            "POST",
            "/ca/clipper/clip",
            {"url": "https://example.com/a", "html": ARTICLE},
        )
        self.assertEqual(status, 401, body)

    def test_wrong_token_is_401(self) -> None:
        status, _, body = self.call(
            "POST",
            "/ca/clipper/clip",
            {"url": "https://example.com/a", "html": ARTICLE},
            token="ab" * 32,
        )
        self.assertEqual(status, 401, body)

    def test_partner_cannot_read_status(self) -> None:
        accounts.bootstrap_overseer("cross")
        partner = accounts.save_account("pat", "partner")["token"]
        status, _, _ = self.call("GET", "/ca/clipper/status", token=partner)
        self.assertEqual(status, 403)
        # The clip endpoint is OPEN and uses the clipper token, not the account.
        status, _, body = self.call(
            "POST",
            "/ca/clipper/clip",
            {"url": "https://example.com/a", "html": ARTICLE},
            token=self.token,
        )
        self.assertEqual(status, 200, body)
