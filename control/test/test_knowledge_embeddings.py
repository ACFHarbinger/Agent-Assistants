"""Stdlib tests for the hashed-word embedder (Second-Mind FakeEmbedder)."""

from __future__ import annotations

import ast
import sys
import unittest
from pathlib import Path

from src.knowledge.embeddings import (
    DIM,
    FAKE_MODEL_ID,
    MINILM_MODEL_ID,
    cosine,
    fake_vector,
    note_text,
)


class FakeEmbedderTest(unittest.TestCase):
    def test_the_fake_is_deterministic_unit_length_and_word_based(self) -> None:
        a = fake_vector("Sparse gradients")
        b = fake_vector("sparse GRADIENTS")
        c = fake_vector("tidal energy")
        empty = fake_vector("")
        self.assertEqual(len(a), DIM)
        self.assertAlmostEqual(cosine(a, b), 1.0, places=5)
        self.assertLess(cosine(a, c), 0.5)
        self.assertAlmostEqual(sum(x * x for x in a), 1.0, places=5)
        self.assertTrue(all(x == 0.0 for x in empty))
        self.assertEqual(fake_vector("Sparse gradients"), a)

    def test_cosine_handles_zero_vectors(self) -> None:
        self.assertEqual(cosine([0.0, 0.0], [1.0, 0.0]), 0.0)
        self.assertAlmostEqual(cosine([1.0, 1.0], [2.0, 2.0]), 1.0, places=6)

    def test_note_text_drops_headings_and_limitation_tags(self) -> None:
        text = note_text("Paper", "## Summary\nA claim.\n#Limitation ^block-id The gap.")
        self.assertIn("Paper", text)
        self.assertNotIn("## Summary", text)
        self.assertIn("A claim.", text)
        self.assertIn("The gap.", text)
        self.assertNotIn("#Limitation", text)
        self.assertNotIn("^block-id", text)

    def test_default_model_ids_are_distinct(self) -> None:
        self.assertEqual(FAKE_MODEL_ID, "fake-hashed-words")
        self.assertEqual(MINILM_MODEL_ID, "all-MiniLM-L6-v2")
        self.assertNotEqual(FAKE_MODEL_ID, MINILM_MODEL_ID)
        self.assertEqual(DIM, 384)

    def test_control_embeddings_stay_stdlib(self) -> None:
        path = Path(__file__).resolve().parents[1] / "src" / "knowledge" / "embeddings.py"
        tree = ast.parse(path.read_text(encoding="utf-8"))
        imported: set[str] = set()
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                imported.update(alias.name.split(".", 1)[0] for alias in node.names)
            elif isinstance(node, ast.ImportFrom) and node.module:
                imported.add(node.module.split(".", 1)[0])
        allowed = sys.stdlib_module_names | {"__future__"}
        self.assertTrue(imported <= allowed, imported - allowed)
        self.assertNotIn("onnxruntime", path.read_text(encoding="utf-8"))
        self.assertNotIn("tokenizers", path.read_text(encoding="utf-8"))
