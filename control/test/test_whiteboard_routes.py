"""HTTP contract for ``/ca/whiteboard``: list, layout sidecar, relations, search, export."""

from __future__ import annotations

import base64
import json
import unittest

from src.agents import routes as contract
from src.agents.routes import whiteboard as wb
from src.server import accounts
from support import ServerCase


class RouteTableTest(unittest.TestCase):
    def test_roles_and_literal_paths_before_id(self) -> None:
        roles = [(r.method, r.path, r.role) for r in wb.ROUTES]
        self.assertEqual(roles[0], ("GET", "/ca/whiteboard", contract.ANY))
        paths = [r.path for r in wb.ROUTES]
        self.assertLess(paths.index("/ca/whiteboard/search"), paths.index("/ca/whiteboard/{id}"))
        self.assertIn(("POST", "/ca/whiteboard/{id}/export", contract.OVERSEER), roles)


class WhiteboardOverHttpTest(ServerCase):
    def test_create_list_layout_and_relations(self) -> None:
        self.start()
        status, _, created = self.call("POST", "/ca/whiteboard", {"title": " Morning Board "})
        self.assertEqual(status, 200)
        self.assertEqual(created["title"], "Morning Board")
        self.assertEqual(created["supertags"], ["Whiteboard"])
        board_id = created["id"]
        status, _, boards = self.call("GET", "/ca/whiteboard")
        self.assertEqual(status, 200)
        self.assertEqual([row["id"] for row in boards], [board_id])

        layout = {
            "version": 1,
            "cards": [{
                "id": "shape:a", "noteId": board_id, "title": "Morning Board",
                "supertag": "Whiteboard", "preview": "", "anchor": "",
                "x": 12, "y": 24, "w": 264, "h": 116,
            }],
            "arrows": [],
        }
        self.assertEqual(self.call("PUT", f"/ca/whiteboard/{board_id}/layout", {"layout": layout})[0], 200)
        status, _, saved = self.call("GET", f"/ca/whiteboard/{board_id}/layout")
        self.assertEqual(status, 200)
        self.assertEqual(saved["layout"]["cards"][0]["x"], 12)

        status, _, patched = self.call("PATCH", f"/ca/whiteboard/{board_id}", {"concerns": ["proj-1"]})
        self.assertEqual((status, patched["concerns"]), (200, ["proj-1"]))

        status, _, note = self.call("PATCH", f"/ca/whiteboard/notes/{board_id}",
                                    {"related": ["other"], "body": "hello world"})
        self.assertEqual(status, 200)
        self.assertEqual(note["related"], ["other"])
        self.assertEqual(note["body"], "hello world")

        hits = self.call("GET", "/ca/whiteboard/search?query=morning")[2]
        self.assertEqual(hits[0]["id"], board_id)
        status, _, hyphen = self.call("GET", "/ca/whiteboard/search?query=proj-1")
        self.assertEqual(status, 200, hyphen)

        status, _, paper = self.call("GET", f"/ca/whiteboard/papers/{board_id}")
        self.assertEqual((status, paper["paper_path"]), (200, ""))

        svg = base64.b64encode(b"<svg/>").decode()
        status, _, exported = self.call("POST", f"/ca/whiteboard/{board_id}/export",
                                        {"format": "svg", "data": svg})
        self.assertEqual(status, 200)
        self.assertTrue(exported["path"].endswith(".svg"))

    def test_partner_cannot_export(self) -> None:
        accounts.bootstrap_overseer("cross")
        partner = accounts.save_account("pat", "partner")["token"]
        self.start()
        board_id = self.call("POST", "/ca/whiteboard", {"title": "B"}, token=partner)[2]["id"]
        self.assertEqual(
            self.call("POST", f"/ca/whiteboard/{board_id}/export",
                      {"format": "svg", "data": "YQ=="}, token=partner)[::2],
            (403, {"error": "overseer role required"}),
        )

    def test_refusals(self) -> None:
        self.start()
        self.assertEqual(self.call("POST", "/ca/whiteboard", {"title": "  "})[::2],
                         (400, {"error": "title must be a string"}))
        self.assertEqual(self.call("GET", "/ca/whiteboard/missing-id")[0], 404)
        board_id = self.call("POST", "/ca/whiteboard", {"title": "B"})[2]["id"]
        self.assertEqual(self.call("GET", "/ca/whiteboard/missing-id")[0], 404)
        self.assertEqual(self.call("GET", "/ca/whiteboard/notes/missing-id")[0], 404)
        self.assertEqual(self.call("GET", "/ca/whiteboard/missing-id/layout")[0], 404)
        self.assertEqual(
            self.call("PATCH", "/ca/whiteboard/missing-id", {"title": "Nope"})[0], 404
        )
        self.assertEqual(
            self.call("PUT", f"/ca/whiteboard/{board_id}/layout", {})[::2],
            (400, {"error": "layout is required"}),
        )
        self.assertEqual(
            self.call("PUT", f"/ca/whiteboard/{board_id}/layout", {"layout": "not json"})[::2],
            (400, {"error": "whiteboard layout is not JSON"}),
        )


if __name__ == "__main__":
    unittest.main()
