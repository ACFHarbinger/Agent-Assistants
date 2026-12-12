"""HTTP routes for the plugin sandbox."""

from __future__ import annotations

from src.agents.plugins.knowledge import FileVault
from src.agents.plugins.metadata import RawResponse, set_transport
from src.agents.routes import OVERSEER, all_body_limits, all_routes
from src.server import routes as server_routes

from support import ServerCase

PLUGIN_PATHS = {
    ("GET", "/ca/plugins"),
    ("GET", "/ca/plugins/dir"),
    ("PUT", "/ca/plugins/{plugin}/grants"),
    ("POST", "/ca/plugins/{plugin}/invoke"),
    ("POST", "/ca/plugins/{plugin}/import-paper"),
}


class PluginRouteTableTest(ServerCase):
    def test_rows_are_overseer(self) -> None:
        rows = [(r.method, r.path, r.role) for r in all_routes() if r.path.startswith("/ca/plugins")]
        self.assertEqual({(m, p) for m, p, _ in rows}, PLUGIN_PATHS)
        self.assertTrue(all(role == OVERSEER for _, _, role in rows))
        table = server_routes.table()
        self.assertEqual(table.body_limit(table.find("PUT", "/ca/plugins/x/grants")[0]), 65_536)
        self.assertIn(("POST", "/ca/clipper/clip"), all_body_limits())


class PluginHttpTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start()
        self.addCleanup(set_transport, None)

    def test_list_dir_grant_and_import(self) -> None:
        status, _, listed = self.call("GET", "/ca/plugins")
        self.assertEqual(status, 200, listed)
        names = [p["name"] for p in listed]
        self.assertIn("paper-importer", names)
        importer = next(p for p in listed if p["name"] == "paper-importer")
        self.assertEqual(importer["granted"], [])
        status, _, directory = self.call("GET", "/ca/plugins/dir")
        self.assertEqual(status, 200)
        self.assertTrue(directory["path"].endswith("/plugins"))
        status, _, granted = self.call(
            "PUT", "/ca/plugins/paper-importer/grants",
            {"permissions": ["fetch_metadata", "create_paper_notes", "ui_slot:sidebar:bottom"]},
        )
        self.assertEqual(status, 200, granted)
        self.assertIn("fetch_metadata", granted["granted"])
        status, _, listed = self.call("GET", "/ca/plugins")
        importer = next(p for p in listed if p["name"] == "paper-importer")
        self.assertIn("create_paper_notes", importer["granted"])

        from pathlib import Path

        fixture = Path(__file__).resolve().parents[2] / "plugins/paper-importer/fixtures/arxiv-1706.03762.xml"
        transport = type("T", (), {})()
        transport.get = lambda url, limit: RawResponse(
            status=200, content_type="application/atom+xml", body=fixture.read_bytes(),
        )
        set_transport(transport)
        store = FileVault(self.home / "vault")
        from src.agents.plugins import knowledge as knowledge_mod

        knowledge_mod.set_store(store)
        self.addCleanup(knowledge_mod.set_store, None)
        status, _, note = self.call(
            "POST", "/ca/plugins/paper-importer/import-paper", {"query": "1706.03762"},
        )
        self.assertEqual(status, 200, note)
        self.assertEqual(note["title"], "Attention Is All You Need")

    def test_unknown_plugin_is_404(self) -> None:
        status, _, body = self.call("PUT", "/ca/plugins/no-such/grants", {"permissions": []})
        self.assertEqual(status, 404, body)

    def test_invoke_without_grants_is_refused(self) -> None:
        status, _, body = self.call(
            "POST", "/ca/plugins/paper-importer/invoke",
            {"method": "importPaper", "params": {"query": "x"}},
        )
        self.assertEqual(status, 400, body)
        self.assertIn("no granted permissions", body["error"])
