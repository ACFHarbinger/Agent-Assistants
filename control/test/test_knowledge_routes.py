"""HTTP routes for the Cozo knowledge store."""

from __future__ import annotations

import unittest

from src.agents.routes import ANY, OVERSEER
from src.agents.routes import knowledge as family
from src.knowledge import store
from support import ServerCase

try:
    from pycozo.client import Client  # noqa: F401
except ImportError:
    Client = None  # type: ignore[misc, assignment]


class RowTest(unittest.TestCase):
    def test_collection_rows_come_before_id_rows(self) -> None:
        rows = [(row.method, row.path) for row in family.ROUTES]
        self.assertIn(("GET", "/ca/knowledge/graph"), rows)
        self.assertIn(("GET", "/ca/knowledge/search/semantic"), rows)
        self.assertIn(("POST", "/ca/knowledge/reindex"), rows)
        first_id = min(i for i, (_, path) in enumerate(rows) if "{id}" in path)
        self.assertLess(rows.index(("GET", "/ca/knowledge/graph")), first_id)
        reindex = family.ROUTES[rows.index(("POST", "/ca/knowledge/reindex"))]
        self.assertEqual(reindex.role, OVERSEER)
        self.assertEqual(family.ROUTES[rows.index(("GET", "/ca/knowledge/graph"))].role, ANY)


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class KnowledgeRouteTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.db = str(self.home / "knowledge" / "store.db")
        self.start()

    def call_db(self, method: str, path: str, body=None):
        # First call starts the knowledge worker and applies 25 Cozo migrations.
        return self.call(method, path, body, timeout=60.0)

    def test_note_link_graph_and_semantic_round_trip(self) -> None:
        status, _, payload = self.call_db("GET", "/ca/knowledge/status")
        self.assertEqual(status, 200, payload)
        self.assertEqual(payload["engine"], "cozo")
        self.assertIn("node", payload["relations"])

        status, _, a = self.call_db("POST", "/ca/knowledge/notes", {
            "title": "Sparse gradients", "body": "Adam fails on sparse gradients.",
        })
        self.assertEqual(status, 200, a)
        status, _, b = self.call_db("POST", "/ca/knowledge/notes", {
            "title": "RMSProp", "body": "Fixes sparse gradient noise.",
        })
        self.assertEqual(status, 200, b)

        status, _, edge = self.call_db("POST", "/ca/knowledge/links", {
            "from_id": a["id"], "to_id": b["id"], "edge_type": "related",
        })
        self.assertEqual(status, 200, edge)
        self.assertEqual(edge["edge_type"], "related")

        status, _, neighbourhood = self.call_db(
            "GET", f"/ca/knowledge/graph?node_id={a['id']}&depth=1")
        self.assertEqual(status, 200, neighbourhood)
        self.assertEqual({n["id"] for n in neighbourhood["nodes"]}, {a["id"], b["id"]})
        self.assertEqual(len(neighbourhood["edges"]), 1)

        status, _, hits = self.call_db("GET", "/ca/knowledge/search?query=Adam")
        self.assertEqual(status, 200, hits)
        self.assertEqual(hits[0]["id"], a["id"])

        status, _, semantic = self.call_db(
            "GET", "/ca/knowledge/search/semantic?query=sparse%20gradients&limit=5")
        self.assertEqual(status, 200, semantic)
        self.assertTrue({h["id"] for h in semantic} >= {a["id"], b["id"]})

        status, _, similar = self.call_db("GET", f"/ca/knowledge/notes/{a['id']}/similar?k=5")
        self.assertEqual(status, 200, similar)
        self.assertTrue(any(row["id"] == b["id"] for row in similar))

        status, _, card = self.call_db("POST", "/ca/knowledge/cards", {
            "note_id": a["id"], "front": "When does Adam fail?", "back": "Sparse gradients.",
        })
        self.assertEqual(status, 200, card)
        status, _, cards = self.call_db("GET", f"/ca/knowledge/cards?note_id={a['id']}")
        self.assertEqual(status, 200, cards)
        self.assertEqual(len(cards), 1)

        status, _, hub = self.call_db("POST", "/ca/knowledge/hyperedges", {
            "member_ids": [a["id"], b["id"]], "title": "optimizer pair",
        })
        self.assertEqual(status, 200, hub)
        self.assertEqual(len(hub["members"]), 2)

        status, _, _ = self.call_db("DELETE", f"/ca/knowledge/links/{edge['id']}")
        self.assertEqual(status, 200)

        listed = store.list_notes()
        self.assertGreaterEqual(len(listed), 2)
