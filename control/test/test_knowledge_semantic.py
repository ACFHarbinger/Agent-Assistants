"""FakeEmbedder default, missing-model fallback, MiniLM opt-in, and mix refusal."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.knowledge.embeddings import DIM, FAKE_MODEL_ID, MINILM_MODEL_ID, cosine, fake_vector
from src.shared.errors import JobError

try:
    from pycozo.client import Client
    from src.agents.workers.knowledge import notes, semantic
    from src.agents.workers.knowledge.embedder import (
        current_embedder,
        current_model_id,
        discover_model_dir,
        reset_cache,
    )
    from src.agents.workers.knowledge.engine import KnowledgeEngine
except ImportError:
    Client = None  # type: ignore[misc, assignment]

SCRATCH = Path.home() / "RoguePlay-Data" / "agent-scratch" / "grok-sm-embed"
RUST_CACHE = Path.home() / ".coding-assistants" / "models" / "fastembed"


def _minilm_dir() -> Path | None:
    explicit = (
        os.environ.get("CA_KNOWLEDGE_MODEL_DIR", "").strip()
        or os.environ.get("CA_MEMORY_MODEL_DIR", "").strip()
    )
    candidates = [Path(explicit)] if explicit else []
    candidates.append(RUST_CACHE)
    for candidate in candidates:
        from src.agents.workers.knowledge.embedder import snapshot_dir

        if snapshot_dir(candidate) is not None:
            return candidate
    return None


def _minilm_ready() -> str | None:
    if Client is None:
        return "pycozo / cozo-embedded is not installed"
    try:
        import numpy  # noqa: F401
        import onnxruntime  # noqa: F401
        import tokenizers  # noqa: F401
    except ImportError:
        return "numpy/onnxruntime/tokenizers missing; MiniLM live case skipped"
    if _minilm_dir() is None:
        return "cached MiniLM model not found; set CA_MEMORY_MODEL_DIR"
    return None


class FakeEmbedderDefaultTest(unittest.TestCase):
    def test_worker_embedder_defaults_to_fake_hashed_words(self) -> None:
        from src.agents.workers.knowledge import embedder

        with patch.dict(os.environ, {"CA_KNOWLEDGE_EMBEDDER": "", "CA_KNOWLEDGE_MODEL_DIR": ""}):
            embedder.reset_cache()
            chosen = embedder.current_embedder()
            self.assertEqual(chosen.model_id, FAKE_MODEL_ID)
            vector = chosen.embed("sparse gradients")
            self.assertEqual(len(vector), DIM)
            self.assertEqual(vector, fake_vector("sparse gradients"))


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class KnowledgeSemanticIndexTest(unittest.TestCase):
    def setUp(self) -> None:
        SCRATCH.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(prefix="knowledge-semantic-", dir=str(SCRATCH))
        self.addCleanup(self.temp.cleanup)
        env = {
            "CA_HOME": self.temp.name,
            "CA_KNOWLEDGE_EMBEDDER": "",
            "CA_KNOWLEDGE_MODEL_DIR": "",
        }
        patcher = patch.dict(os.environ, env)
        patcher.start()
        self.addCleanup(patcher.stop)
        reset_cache()
        self.addCleanup(reset_cache)
        self.engine = KnowledgeEngine.open(":memory:")
        self.addCleanup(self.engine.close)

    def test_default_index_and_search_use_fake_embedder(self) -> None:
        self.assertEqual(current_model_id(), FAKE_MODEL_ID)
        note = notes.create_note(self.engine, "Sparse gradients", "Adam fails on them.")
        rows = self.engine.rows(
            "?[model, embedding] := *semantic_index{id, anchor: '', model, embedding}"
        )
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["model"], FAKE_MODEL_ID)
        self.assertEqual(len(rows[0]["embedding"]), DIM)
        hits = semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertEqual(hits[0]["id"], note["id"])
        report = semantic.coverage(self.engine)
        self.assertEqual(report["model"], FAKE_MODEL_ID)

    def test_missing_model_falls_back_to_fake_embedder(self) -> None:
        missing = Path(self.temp.name) / "no-model"
        missing.mkdir()
        with patch.dict(
            os.environ,
            {"CA_KNOWLEDGE_EMBEDDER": "minilm", "CA_KNOWLEDGE_MODEL_DIR": str(missing)},
        ):
            reset_cache()
            self.assertIsNone(discover_model_dir())
            self.assertEqual(current_model_id(), FAKE_MODEL_ID)
            note = notes.create_note(self.engine, "Tidal energy", "The moon pulls the oceans.")
            rows = self.engine.rows("?[model] := *semantic_index{id, anchor: '', model}")
            self.assertEqual(rows[0]["model"], FAKE_MODEL_ID)
            hits = semantic.search_semantic(self.engine, "tidal energy", limit=5)
            self.assertEqual(hits[0]["id"], note["id"])

    def test_mixed_model_rows_are_refused_until_reindex(self) -> None:
        notes.create_note(self.engine, "Sparse gradients", "Adam fails on them.")
        stored = self.engine.rows(
            "?[id, anchor, kind, digest, indexed_at, embedding] := "
            "*semantic_index{id, anchor, kind, digest, indexed_at, embedding}"
        )
        self.assertTrue(stored)
        row = stored[0]
        self.engine.run(
            "?[id, anchor, kind, digest, model, indexed_at, embedding] := "
            "id = $id, anchor = $anchor, kind = $kind, digest = $digest, model = $model, "
            "indexed_at = $at, embedding = $vec "
            ":put semantic_index { id, anchor => kind, digest, model, indexed_at, embedding }",
            {
                "id": row["id"],
                "anchor": row["anchor"],
                "kind": row["kind"],
                "digest": row["digest"],
                "model": MINILM_MODEL_ID,
                "at": row["indexed_at"],
                "vec": row["embedding"],
            },
        )
        with self.assertRaises(JobError) as caught:
            semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertEqual(caught.exception.status, 409)
        self.assertIn("reindex required", str(caught.exception))
        with self.assertRaises(JobError) as similar:
            semantic.similar_notes(self.engine, notes.list_notes(self.engine)[0]["id"], k=5)
        self.assertEqual(similar.exception.status, 409)
        before = notes.list_notes(self.engine)
        with self.assertRaises(JobError) as created:
            notes.create_note(self.engine, "Tidal energy", "The moon pulls the oceans.")
        self.assertEqual(created.exception.status, 409)
        self.assertEqual(
            [row["title"] for row in notes.list_notes(self.engine)],
            [row["title"] for row in before],
        )
        original = before[0]
        with self.assertRaises(JobError) as updated:
            notes.update_note(self.engine, original["id"], body="Adam fails badly on them.")
        self.assertEqual(updated.exception.status, 409)
        self.assertEqual(notes.get_note(self.engine, original["id"])["body"], original["body"])
        with self.assertRaises(JobError) as empty:
            semantic.search_semantic(self.engine, "", limit=5)
        self.assertEqual(empty.exception.status, 409)
        report = semantic.reindex(self.engine)
        self.assertEqual(report["model"], FAKE_MODEL_ID)
        hits = semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertTrue(hits)


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
@unittest.skipIf(_minilm_ready() is not None, _minilm_ready() or "")
class MiniLMOptInTest(unittest.TestCase):
    def setUp(self) -> None:
        SCRATCH.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(prefix="knowledge-minilm-", dir=str(SCRATCH))
        self.addCleanup(self.temp.cleanup)
        model_dir = _minilm_dir()
        assert model_dir is not None
        env = {
            "CA_HOME": self.temp.name,
            "CA_KNOWLEDGE_EMBEDDER": "minilm",
            "CA_KNOWLEDGE_MODEL_DIR": str(model_dir),
            "CUDA_VISIBLE_DEVICES": "",
            "HF_HUB_OFFLINE": "1",
        }
        patcher = patch.dict(os.environ, env)
        patcher.start()
        self.addCleanup(patcher.stop)
        reset_cache()
        self.addCleanup(reset_cache)
        self.engine = KnowledgeEngine.open(":memory:")
        self.addCleanup(self.engine.close)

    def test_opt_in_indexes_and_searches_with_minilm(self) -> None:
        self.assertEqual(current_model_id(), MINILM_MODEL_ID)
        chosen = current_embedder()
        vector = chosen.embed("sparse gradients")
        self.assertEqual(len(vector), DIM)
        self.assertLess(cosine(vector, fake_vector("sparse gradients")), 0.99)
        providers = chosen._inner.session.get_providers()  # type: ignore[attr-defined]
        self.assertEqual(providers, ["CPUExecutionProvider"])
        sparse = notes.create_note(
            self.engine, "Sparse gradients", "Adam fails when gradients are sparse."
        )
        notes.create_note(self.engine, "Tidal energy", "The moon pulls the oceans.")
        rows = self.engine.rows("?[model] := *semantic_index{id, anchor: '', model}")
        self.assertTrue(rows)
        self.assertTrue(all(row["model"] == MINILM_MODEL_ID for row in rows))
        hits = semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertEqual(hits[0]["id"], sparse["id"])
        report = semantic.reindex(self.engine)
        self.assertEqual(report["model"], MINILM_MODEL_ID)

    def test_minilm_query_refuses_fake_embedder_rows_until_reindex(self) -> None:
        with patch.dict(os.environ, {"CA_KNOWLEDGE_EMBEDDER": ""}):
            reset_cache()
            notes.create_note(self.engine, "Sparse gradients", "Adam fails on them.")
        reset_cache()
        self.assertEqual(current_model_id(), MINILM_MODEL_ID)
        with self.assertRaises(JobError) as caught:
            semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertEqual(caught.exception.status, 409)
        before = notes.list_notes(self.engine)
        with self.assertRaises(JobError) as created:
            notes.create_note(self.engine, "Tidal energy", "The moon pulls the oceans.")
        self.assertEqual(created.exception.status, 409)
        self.assertEqual(len(notes.list_notes(self.engine)), len(before))
        report = semantic.reindex(self.engine)
        self.assertEqual(report["model"], MINILM_MODEL_ID)
        hits = semantic.search_semantic(self.engine, "sparse gradients", limit=5)
        self.assertTrue(hits)
