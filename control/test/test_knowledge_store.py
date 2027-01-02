"""In-process Cozo tests for notes, cards, links, hyperedges and semantic search."""

from __future__ import annotations

import os
import tempfile
import unittest
import uuid
from pathlib import Path
from unittest.mock import patch

from src.shared.errors import JobError

try:
    from pycozo.client import Client
    from src.agents.workers.knowledge import cards, graph, notes, semantic
    from src.agents.workers.knowledge.engine import KnowledgeEngine
except ImportError:
    Client = None  # type: ignore[misc, assignment]


class OptionalLabIndexTest(unittest.TestCase):
    def test_missing_embedded_engine_reports_unavailable(self) -> None:
        from src.agents.workers.knowledge import engine

        with (
            patch.object(engine, "Client", side_effect=ImportError("missing embedded engine")),
            self.assertRaisesRegex(JobError, "CozoDB bindings unavailable") as caught,
        ):
            engine.KnowledgeEngine.open(":memory:")
        self.assertEqual(caught.exception.status, 503)

    def test_missing_bindings_do_not_fail_completed_saves(self) -> None:
        from src.knowledge.adapters import CozoLabIndex

        index = CozoLabIndex()
        with patch("src.knowledge.store.lab_upsert") as upsert:
            upsert.side_effect = JobError("CozoDB bindings unavailable: missing", 503)
            with self.assertLogs("src.knowledge.adapters", level="WARNING"):
                index.upsert_goal({"id": "goal"})
                index.upsert_proposal({"id": "proposal"})
                index.upsert_claim({"id": "claim"})
            upsert.side_effect = JobError("worker unavailable", 503)
            with self.assertRaisesRegex(JobError, "worker unavailable"):
                index.upsert_goal({"id": "goal"})


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class KnowledgeStoreTest(unittest.TestCase):
    def setUp(self) -> None:
        env = patch.dict(os.environ, {"CA_KNOWLEDGE_EMBEDDER": "", "CA_KNOWLEDGE_MODEL_DIR": ""})
        env.start()
        self.addCleanup(env.stop)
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

    def test_web_clip_and_lab_claim_schemas_are_migrated(self) -> None:
        self.assertIn("web_clip", self.engine.relation_names())
        fields = {}
        for tag in ("Claim", "WebClip"):
            rows = self.engine.rows(
                "?[field] := *supertag_field{supertag, field}, supertag = $tag",
                {"tag": tag},
            )
            fields[tag] = {row["field"] for row in rows}
        self.assertEqual(fields["Claim"], {"empirical", "formal", "faithfulness", "review"})
        self.assertEqual(fields["WebClip"], {"source_url", "captured_at", "title"})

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
        self.assertEqual(
            names[:6], ["CONCERNS", "related", "MIGHT_UNBLOCK", "PURSUES", "DEPENDS_ON", "CONTAINS"]
        )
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
        sparse = notes.create_note(
            self.engine, "Sparse gradients", "Adam fails when gradients are sparse."
        )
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
        self.assertEqual(report["model"], "fake-hashed-words")
        coverage = semantic.coverage(self.engine)
        self.assertEqual(coverage["model"], "fake-hashed-words")
        self.assertEqual(coverage["indexed"], 3)


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class NativeAdapterTest(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.db = str(Path(self.temp.name) / "native.db")

    def test_vault_adoption_and_sync_preserve_native_notes(self) -> None:
        from src.agents.vault import adopt_obsidian, reconcile
        from src.knowledge import store as client
        from src.knowledge.adapters import CozoVaultStore

        with patch.dict(os.environ, {"CA_HOME": self.temp.name}):
            vault = CozoVaultStore()
            native = client.create_note("Native", "Only in the knowledge store")
            root = Path(self.temp.name) / "obsidian"
            root.mkdir()
            page = root / "Imported.md"
            page.write_text(f"---\nid: {native['id']}\n---\nImported body", encoding="utf-8")

            self.assertEqual(adopt_obsidian(root, vault).indexed, 1)
            self.assertEqual(vault.get_note(native["id"]).path, "Imported.md")
            self.assertEqual(client.get_note(native["id"]), native)

            other = client.create_note("Unrelated", "No file on disk")
            page.unlink()
            self.assertEqual(reconcile(vault).removed, 1)
            self.assertEqual(vault.list_notes(), [])
            self.assertEqual(client.get_note(native["id"]), native)
            self.assertEqual(client.get_note(other["id"]), other)

    def test_vault_and_lab_protocols_roundtrip_through_worker(self) -> None:
        from src.agents.knowledge.types import CardSource, IndexedAnchor, NoteIndex, VaultConflict
        from src.knowledge import store as client
        from src.knowledge.adapters import CozoLabIndex, CozoVaultStore

        vault = CozoVaultStore(db=self.db)
        note_id = str(uuid.uuid4())
        note = NoteIndex(
            id=note_id,
            title="Lemma",
            path="notes/lemma.md",
            created_at=1.0,
            updated_at=2.0,
            search_text="a searchable proof",
        )
        vault.put_note(note)
        self.assertEqual(vault.get_note(note_id).search_text, "a searchable proof")
        self.assertEqual(vault.note_at_path("notes/lemma.md").id, note_id)
        self.assertEqual(vault.notes_with_title("Lemma")[0].id, note_id)
        self.assertEqual(vault.search_notes("searchable")[0].id, note_id)

        vault.set_setting("vault.root", "/vault")
        self.assertEqual(vault.get_setting("vault.root"), "/vault")
        vault.put_digest(note_id, "abc123")
        self.assertEqual(vault.get_digest(note_id), "abc123")
        vault.put_conflict(VaultConflict(note_id, "notes/lemma.md", "mine", "theirs"))
        self.assertEqual(vault.get_conflict(note_id).theirs, "theirs")
        self.assertEqual(len(vault.list_conflicts()), 1)

        anchors = [IndexedAnchor("block-1", "block", "proof excerpt", True, 12, "full text")]
        vault.put_anchors(note_id, anchors)
        loaded = vault.get_anchors(note_id)
        self.assertEqual(loaded[0].text, "full text")
        self.assertTrue(loaded[0].starred)
        self.assertEqual(loaded[0].offset, 12)

        card_id = str(uuid.uuid4())
        card = CardSource(
            id=card_id,
            note_id=note_id,
            slug="block-1",
            title="Lemma",
            text="full text",
            previous_slug="old-block",
            previous_title="Old lemma",
            previous_text="old text",
        )
        vault.put_card_source(card)
        self.assertEqual(vault.get_card_source(card_id).previous_text, "old text")
        self.assertEqual(vault.card_sources_for_note(note_id)[0].id, card_id)

        lab = CozoLabIndex(db=self.db)
        lab.upsert_goal({"id": "goal-1", "title": "Prove the lemma", "status": "active"})
        result = client.query(
            "?[payload] := *lab_goal{id, payload}, id = $id",
            {"id": "goal-1"},
            db=self.db,
        )
        self.assertIn("Prove the lemma", result["rows"][0][0])
        self.assertEqual(vault.search_notes("searchable", limit=0), [])
        for operation in (
            "put",
            "rm",
            "replace",
            "insert",
            "update",
            "delete",
            "create",
            "ensure",
            "ensure_not",
        ):
            with self.subTest(operation=operation), self.assertRaises(JobError) as caught:
                client.query(
                    f"?[id] := id = $id :{operation} lab_goal {{ id }}",
                    {"id": "goal-1"},
                    db=self.db,
                )
            self.assertEqual(caught.exception.status, 400)
        fts = client.query(
            "?[id, title, path, score] := "
            "~note_search:body { id, text | query: $q, k: $limit, bind_score: score }, "
            "*node{id, title, path @ 'NOW'} :order -score",
            {"q": "searchable", "limit": 1},
            db=self.db,
        )
        self.assertEqual(len(fts["rows"]), 1)
        with self.assertRaises(JobError) as caught:
            client.vault("digest_get", {}, db=self.db)
        self.assertEqual(caught.exception.status, 400)
        with self.assertRaises(JobError) as caught:
            client.vault("digest_get", {"id": "not-a-uuid"}, db=self.db)
        self.assertEqual(caught.exception.status, 400)
        with self.assertRaises(JobError) as caught:
            client.query("?[id] := *lab_goal{id}", [1], db=self.db)
        self.assertEqual(caught.exception.status, 400)

        vault.retract_note(note_id)
        self.assertIsNone(vault.get_note(note_id))
        self.assertEqual(vault.get_anchors(note_id), [])
        self.assertEqual(vault.card_sources_for_note(note_id), [])
        self.assertIsNone(vault.get_digest(note_id))
        vault.put_digest(note_id, "orphan")
        vault.retract_note(note_id)
        self.assertIsNone(vault.get_note(note_id))
        self.assertIsNone(vault.get_digest(note_id))
