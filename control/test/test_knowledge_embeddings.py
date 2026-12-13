"""Stdlib tests for the hashed-word embedder (Second-Mind FakeEmbedder)."""

from __future__ import annotations

import unittest

from src.knowledge.embeddings import DIM, cosine, fake_vector, note_text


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
