"""Stdlib tests for the Second-Mind Cozo schema catalog (no pycozo)."""

from __future__ import annotations

import unittest

from src.knowledge import migrations


class CatalogTest(unittest.TestCase):
    def test_versions_are_strictly_increasing_and_match_file_names(self) -> None:
        prev = 0
        for version, name in migrations.MIGRATIONS:
            self.assertGreater(version, prev)
            prev = version
            self.assertTrue(name.startswith(f"{version:03}_"))
            self.assertTrue(migrations.schema_path(name).is_file())
        self.assertEqual(migrations.latest_version(), migrations.MIGRATIONS[-1][0])

    def test_splits_statements_on_blank_lines_and_drops_comments(self) -> None:
        script = "# header\n\n:create a { id: Int }\n\n# note\n::index create a:i { id }\n"
        parts = migrations.statements(script)
        self.assertEqual(len(parts), 2)
        self.assertTrue(parts[0].startswith(":create a"))
        self.assertTrue(parts[1].startswith("::index create"))

    def test_keeps_a_query_and_its_write_clause_together(self) -> None:
        script = ":create a { id: Int => v: Int }\n\n?[id, v] <- [[1, 2]]\n:put a { id => v }\n"
        parts = migrations.statements(script)
        self.assertEqual(len(parts), 2)
        self.assertIn(":put a", parts[1])

    def test_every_migration_has_at_least_one_statement(self) -> None:
        for _, name in migrations.MIGRATIONS:
            parts = migrations.statements(migrations.load_script(name))
            self.assertGreater(len(parts), 0, name)

    def test_semantic_index_migration_declares_hnsw(self) -> None:
        script = migrations.load_script("028_semantic_index")
        self.assertIn("::hnsw create semantic_index:vec", script)
        self.assertIn("::hnsw create semantic_index:notes", script)
        self.assertIn("<F32; 384>", script)
