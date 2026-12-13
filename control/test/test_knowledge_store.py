"""In-process Cozo tests for notes, cards, links, hyperedges and semantic search."""

from __future__ import annotations

import unittest

from src.shared.errors import JobError

try:
    from pycozo.client import Client  # noqa: F401
    from src.agents.workers.knowledge.engine import KnowledgeEngine
    from src.agents.workers.knowledge import cards, graph, notes, semantic
except ImportError:
    Client = None  # type: ignore[misc, assignment]


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class KnowledgeStoreTest(unittest.TestCase):
    def setUp(self) -> None:
        self.engine = KnowledgeEngine.open(":memory:")
        self.addCleanup(self.engine.close)

    def test_migrate_is_idempotent_and_reaches_latest(self) -> None:
        from src.knowledge.migrations import MIGRATIONS, latest_version

        self.assertEqual(self.engine.applied_version(), latest_version())
        self.assertEqual(self.engine.migrate(), latest_version())
        self.assertEqual(len(self.engine.completed_versions()), len(MIGRATIONS))
        names = self.engine.relation_names()
        self.assertIn("node", names)
        self.assertIn("edge", names)
        self.assertIn("note_search", names)
        self.assertIn("semantic_index", names)
        self.assertIn("review_card", names)
        self.assertTrue(all(":" not in name for name in names))

    def test_note_crud_and_fts(self) -> None:
        created = notes.create_note(self.engine, "Sparse gradients", "Adam fails on them.")
        self.assertEqual(created["title"], "Sparse gradients")
        self.assertEqual(created["body"], "Adam fails on them.")
        self.assertEqual(notes.get_note(self.engine, created["id"])["body"], "Adam fails on them.")
        listed = notes.list_notes(self.engine)
        self.assertEqual([n["id"] for n in listed], [created["id"]])
        updated = notes.update_note(self.engine, created["id"], body="Use RMSProp instead.")
        self.assertEqual(updated["body"], "Use RMSProp instead.")
        hits = notes.search_fts(self.engine, "RMSProp")
        self.assertEqual(hits[0]["id"], created["id"])
        notes.delete_note(self.engine, created["id"])
        with self.assertRaises(JobError) as caught:
            notes.get_note(self.engine, created["id"])
        self.assertEqual(caught.exception.status, 404)

    def test_card_crud(self) -> None:
        note = notes.create_note(self.engine, "Lemma", "A proof.")
        card = cards.create_card(self.engine, note["id"], "What is the lemma?", "A proof.")
        self.assertEqual(card["note_id"], note["id"])
        self.assertTrue(card["starred"])
        listed = cards.list_cards(self.engine, note["id"])
        self.assertEqual(len(listed), 1)
        cards.update_card(self.engine, card["id"], back="A short proof.", starred=False)
        self.assertFalse(cards.get_card(self.engine, card["id"])["starred"])
        cards.delete_card(self.engine, card["id"])
        self.assertEqual(cards.list_cards(self.engine, note["id"]), [])

    def test_typed_links_reject_cycles_and_self_loops(self) -> None:
        a = notes.create_note(self.engine, "A", "task a")
        b = notes.create_note(self.engine, "B", "task b")
        names = [t["name"] for t in graph.vocabulary(self.engine)]
        self.assertEqual(names[:6], ["CONCERNS", "related", "MIGHT_UNBLOCK", "PURSUES", "DEPENDS_ON", "CONTAINS"])
        related = graph.create_link(self.engine, a["id"], b["id"], "related")
        self.assertEqual(related["to_title"], "B")
        again = graph.create_link(self.engine, a["id"], b["id"], "related")
        self.assertEqual(again["id"], related["id"])
        listed = graph.list_links(self.engine, a["id"])
        self.assertEqual(len(listed["outgoing"]), 1)
        dep = graph.create_link(self.engine, a["id"], b["id"], "DEPENDS_ON")
        self.assertEqual(dep["edge_type"], "DEPENDS_ON")
        with self.assertRaises(JobError) as caught:
            graph.create_link(self.engine, b["id"], a["id"], "DEPENDS_ON")
        self.assertEqual(caught.exception.status, 409)
        with self.assertRaises(JobError):
            graph.create_link(self.engine, a["id"], a["id"], "related")
        graph.delete_link(self.engine, a["id"], b["id"], "related")
        self.assertIsNone(graph.find_edge(self.engine, a["id"], b["id"], "related"))

    def test_hyperedge_star_topology(self) -> None:
        a = notes.create_note(self.engine, "Alpha")
        b = notes.create_note(self.engine, "Beta")
        c = notes.create_note(self.engine, "Gamma")
        hub = graph.create_hyperedge(self.engine, [a["id"], b["id"], c["id"]], title="joint claim")
        self.assertEqual(hub["title"], "joint claim")
        self.assertEqual({m["id"] for m in hub["members"]}, {a["id"], b["id"], c["id"]})
        neighbourhood = graph.neighborhood(self.engine, a["id"], depth=2)
        self.assertIn(hub["id"], {n["id"] for n in neighbourhood["nodes"]})
        self.assertTrue(neighbourhood["hyperedges"])
        graph.delete_hyperedge(self.engine, hub["id"])
        with self.assertRaises(JobError):
            graph.get_hyperedge(self.engine, hub["id"])

    def test_semantic_search_and_similar_notes(self) -> None:
        sparse = notes.create_note(self.engine, "Sparse gradients", "Adam fails when gradients are sparse.")
        notes.create_note(self.engine, "Tidal energy", "The moon pulls the oceans.")
        rms = notes.create_note(self.engine, "RMSProp", "A fix for sparse gradients in deep nets.")
        hits = semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        ids = [h["id"] for h in hits]
        self.assertIn(sparse["id"], ids)
        self.assertIn(rms["id"], ids)
        similar = semantic.similar_notes(self.engine, sparse["id"], k=5)
        self.assertTrue(any(row["id"] == rms["id"] for row in similar))
        report = semantic.reindex(self.engine)
        self.assertEqual(report["indexed"], 3)
