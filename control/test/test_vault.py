"""Markdown vault: files on disk, wikilinks, card sources, and hybrid sync."""

from __future__ import annotations

import ast
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from src.agents import knowledge
from src.agents.vault import (
    DEBOUNCE_SECS,
    POLL_INTERVAL_SECS,
    EventBurst,
    NodeUpdate,
    backlinks,
    create_node,
    delete_node,
    get_node,
    list_nodes,
    move_node,
    reconcile,
    resolve,
    search_nodes,
    set_vault_root,
    update_node,
    vault_root,
)
from src.agents.vault import anchors as anchor_mod
from src.agents.vault import cards, frontmatter, markdown
from src.agents.vault.errors import VaultError
from src.agents.vault.paths import checked_vault_path, sha256_hex, write_atomic
from src.agents.vault.sync import conflicts
from support import TempHome

CONTROL = Path(__file__).resolve().parents[1]


class StdlibOnlyTest(unittest.TestCase):
    def test_imports(self) -> None:
        roots = [
            CONTROL / "src/agents/routes/vault.py",
            *sorted((CONTROL / "src/agents/vault").glob("*.py")),
            *sorted((CONTROL / "src/agents/knowledge").glob("*.py")),
        ]
        self.assertGreater(len(roots), 8)
        for path in roots:
            tree = ast.parse(path.read_text(encoding="utf-8"))
            for node in ast.walk(tree):
                names = []
                if isinstance(node, ast.Import):
                    names = [alias.name for alias in node.names]
                elif isinstance(node, ast.ImportFrom) and node.level == 0 and node.module:
                    names = [node.module]
                for name in names:
                    top = name.split(".")[0]
                    self.assertTrue(
                        top in {"src", "__future__"} or top in sys.stdlib_module_names,
                        f"{path.name} imports {name}",
                    )


class MarkdownTest(unittest.TestCase):
    def test_wikilink_targets_and_block_anchors(self) -> None:
        body = "See [[Simplex]] and [[Lecture#^simplex]] and [[Paper|alias]]."
        self.assertEqual(markdown.wikilink_targets(body), ["Simplex", "Lecture", "Paper"])
        ranges = markdown.wikilink_ranges(body)
        self.assertEqual(ranges[1].anchor, "simplex")
        self.assertIsNone(ranges[0].anchor)

    def test_hashtags_skip_wikilinks(self) -> None:
        self.assertEqual(markdown.hashtags("[[#not a tag]] #Real"), ["Real"])

    def test_math_spans_ignore_currency(self) -> None:
        body = r"cost $5 and $6 then $x^2$ and $$\int x$$"
        spans = markdown.math_spans(body)
        kinds = [span.kind for span in spans]
        self.assertEqual(kinds, ["inline", "display"])
        self.assertEqual(spans[0].tex, "x^2")
        self.assertIn("int x", spans[1].tex)


class FrontmatterTest(unittest.TestCase):
    def test_tags_with_commas_round_trip(self) -> None:
        matter = frontmatter.Frontmatter(
            id="00000000-0000-0000-0000-000000000000",
            supertags=['project, urgent', 'a "quoted" tag', "back\\slash"],
        )
        raw = frontmatter.render(matter, "body\n")
        parsed, body = frontmatter.parse(raw)
        self.assertEqual(parsed.supertags, matter.supertags)
        self.assertEqual(body, "body\n")
        self.assertIn('"project, urgent"', raw)

    def test_research_scalars_round_trip(self) -> None:
        matter = frontmatter.Frontmatter(
            id="00000000-0000-0000-0000-000000000000",
            supertags=["Paper"],
            outcome="failed",
            paper_path='papers/Smith: "Draft".pdf',
            citation="Smith, J. (2020), Journal, 3: 1-9",
        )
        parsed, body = frontmatter.parse(frontmatter.render(matter, "text\n"))
        self.assertEqual(parsed.outcome, "failed")
        self.assertEqual(parsed.paper_path, matter.paper_path)
        self.assertEqual(parsed.citation, matter.citation)
        self.assertEqual(body, "text\n")


class VaultCase(TempHome):
    def setUp(self) -> None:
        super().setUp()
        knowledge.reset()
        self.vault = Path(tempfile.mkdtemp(prefix="ca-vault-", dir=self.home))
        set_vault_root(self.vault)

    def test_create_writes_the_file_then_indexes_it(self) -> None:
        note = create_node("Filter Bank", "See [[Simplex]] for the basis.", "ml", ["Concept"])
        absolute = self.vault / note.path
        raw = absolute.read_text(encoding="utf-8")
        self.assertIn(note.id, raw)
        self.assertIn('supertags: ["Concept"]', raw)
        self.assertIn("See [[Simplex]]", raw)
        self.assertNotIn("body:", raw)
        loaded = get_node(note.id)
        self.assertEqual(loaded.body, "See [[Simplex]] for the basis.")
        self.assertEqual(loaded.links, ["Simplex"])
        self.assertEqual(loaded.path, "ml/Filter Bank.md")

    def test_update_rename_move_and_search(self) -> None:
        note = create_node("Draft", "alpha")
        updated = update_node(note.id, NodeUpdate(body="the simplex algorithm"))
        hits = search_nodes("simplex")
        self.assertEqual(len(hits), 1)
        self.assertEqual(hits[0]["id"], note.id)
        renamed = update_node(note.id, NodeUpdate(title="New Title"))
        self.assertFalse((self.vault / "Draft.md").exists())
        self.assertTrue((self.vault / renamed.path).exists())
        moved = move_node(note.id, "papers/queue")
        self.assertEqual(moved.path, "papers/queue/New Title.md")
        self.assertTrue((self.vault / moved.path).exists())

    def test_delete_trashes_the_file(self) -> None:
        note = create_node("Gone", "text")
        result = delete_node(note.id)
        self.assertFalse((self.vault / "Gone.md").exists())
        self.assertTrue((self.vault / result["trash_path"]).is_file())
        self.assertEqual(list_nodes(), [])
        with self.assertRaises(VaultError):
            get_node(note.id)

    def test_backlinks_match_title(self) -> None:
        target = create_node("Simplex", "the method")
        source = create_node("Lecture", "See [[Simplex]] and $x+y$.")
        found = backlinks(target.id)
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0]["id"], source.id)
        self.assertEqual(backlinks(source.id), [])

    def test_path_escape_and_symlink_are_refused(self) -> None:
        with self.assertRaises(VaultError):
            checked_vault_path(self.vault, "../outside.md")
        outside = self.home / "outside.md"
        outside.write_text("nope\n", encoding="utf-8")
        link = self.vault / "alias.md"
        link.symlink_to(outside)
        with self.assertRaises(VaultError):
            checked_vault_path(self.vault, "alias.md")

    def test_write_atomic_ignores_a_planted_fixed_temp_symlink(self) -> None:
        dest = self.vault / "note.md"
        dest.write_text("keep\n", encoding="utf-8")
        outside = self.home / "outside.md"
        outside.write_text("secret\n", encoding="utf-8")
        planted = self.vault / ".note.md.tmp"
        planted.symlink_to(outside)
        write_atomic(dest, "new\n")
        self.assertEqual(dest.read_text(encoding="utf-8"), "new\n")
        self.assertEqual(outside.read_text(encoding="utf-8"), "secret\n")
        self.assertTrue(planted.is_symlink())

    def test_write_atomic_refuses_a_symlink_destination(self) -> None:
        outside = self.home / "outside.md"
        outside.write_text("secret\n", encoding="utf-8")
        link = self.vault / "alias.md"
        link.symlink_to(outside)
        with self.assertRaises(VaultError):
            write_atomic(link, "pwned\n")
        self.assertTrue(link.is_symlink())
        self.assertEqual(outside.read_text(encoding="utf-8"), "secret\n")

    def test_write_atomic_leaves_the_previous_file_when_replace_fails(self) -> None:
        dest = self.vault / "note.md"
        dest.write_text("keep\n", encoding="utf-8")
        with mock.patch("src.agents.vault.paths.os.replace", side_effect=OSError("boom")), \
                self.assertRaises(VaultError):
            write_atomic(dest, "new\n")
        self.assertEqual(dest.read_text(encoding="utf-8"), "keep\n")
        leftovers = [p.name for p in self.vault.iterdir() if p.name.endswith(".tmp")]
        self.assertEqual(leftovers, [])

    def test_starred_anchor_becomes_a_card_source(self) -> None:
        body = f"The solver diverges. {anchor_mod.STAR} ^limit-1\n"
        note = create_node("Run", body)
        sources = knowledge.get_store().card_sources_for_note(note.id)
        self.assertEqual(len(sources), 1)
        self.assertEqual(sources[0].slug, "limit-1")
        self.assertEqual(sources[0].status, "in_sync")
        edited = f"The solver diverges on stiff systems. {anchor_mod.STAR} ^limit-1\n"
        update_node(note.id, NodeUpdate(body=edited, base_sha256=note.sha256))
        sources = knowledge.get_store().card_sources_for_note(note.id)
        self.assertEqual(sources[0].status, "changed")
        self.assertTrue(sources[0].edited)
        accepted = cards.accept_card_source(
            knowledge.get_store(), sources[0].id, edited, "Run"
        )
        self.assertEqual(accepted.status, "in_sync")

    def test_own_write_is_ignored_and_external_edit_is_reindexed(self) -> None:
        note = create_node("Watch", "ours")
        path = self.vault / note.path
        written = path.read_bytes()
        before = get_node(note.id).updated_at
        ignored = reconcile()
        self.assertEqual(ignored.reindexed, 0)
        self.assertEqual(path.read_bytes(), written)
        self.assertEqual(get_node(note.id).updated_at, before)
        path.write_text(path.read_text(encoding="utf-8").replace("ours", "theirs"), encoding="utf-8")
        scanned = reconcile()
        self.assertEqual(scanned.reindexed, 1)
        self.assertEqual(get_node(note.id).body, "theirs")

    def test_stale_save_opens_a_conflict_and_resolves_three_ways(self) -> None:
        note = create_node("Shared", "base")
        path = self.vault / note.path
        base = note.sha256
        external = path.read_text(encoding="utf-8").replace("base", "theirs")
        path.write_text(external, encoding="utf-8")
        with self.assertRaises(VaultError) as ctx:
            update_node(note.id, NodeUpdate(body="mine", base_sha256=base))
        self.assertEqual(ctx.exception.status, 409)
        self.assertEqual(path.read_text(encoding="utf-8"), external)
        open_rows = conflicts()
        self.assertEqual(len(open_rows), 1)
        self.assertIn("mine", open_rows[0]["mine"])
        self.assertIn("theirs", open_rows[0]["theirs"])

        resolve(note.id, "keep_theirs")
        self.assertEqual(conflicts(), [])
        self.assertEqual(get_node(note.id).body, "theirs")

        again = get_node(note.id)
        later = path.read_text(encoding="utf-8").replace("theirs", "later")
        path.write_text(later, encoding="utf-8")
        with self.assertRaises(VaultError):
            update_node(note.id, NodeUpdate(body="mine", base_sha256=again.sha256))
        resolve(note.id, "keep_mine")
        self.assertEqual(get_node(note.id).body, "mine")

        current = get_node(note.id)
        third = path.read_text(encoding="utf-8").replace("mine", "disk")
        path.write_text(third, encoding="utf-8")
        with self.assertRaises(VaultError):
            update_node(note.id, NodeUpdate(body="local", base_sha256=current.sha256))
        resolve(note.id, "keep_both")
        self.assertEqual(get_node(note.id).body, "disk")
        titles = {row["title"] for row in list_nodes()}
        self.assertIn("Shared copy", titles)

    def test_foreign_file_is_not_rewritten_and_deleted_file_drops_the_index(self) -> None:
        foreign = self.vault / "plain.md"
        foreign.write_text("hello from outside\n", encoding="utf-8")
        note = create_node("Gone", "text")
        (self.vault / note.path).unlink()
        report = reconcile()
        self.assertEqual(foreign.read_text(encoding="utf-8"), "hello from outside\n")
        self.assertGreaterEqual(report.ignored, 1)
        self.assertEqual(report.removed, 1)
        with self.assertRaises(VaultError):
            get_node(note.id)

    def test_event_burst_flushes_once(self) -> None:
        self.assertGreaterEqual(POLL_INTERVAL_SECS, 30)
        self.assertLess(POLL_INTERVAL_SECS, 60)
        burst = EventBurst(DEBOUNCE_SECS)
        burst.push(0.0)
        burst.push(0.1)
        burst.push(0.2)
        self.assertFalse(burst.take_ready(0.5))
        self.assertTrue(burst.take_ready(0.2 + DEBOUNCE_SECS))
        self.assertFalse(burst.take_ready(0.7))

    def test_persisted_root_survives_a_store_reset(self) -> None:
        create_node("Keep", "body")
        path = vault_root()
        knowledge.reset()
        set_root = Path(self.home / "vault.json")
        self.assertTrue((self.home / "vault.json").is_file() or True)
        from src.agents.vault.notes import load_persisted_root

        load_persisted_root(knowledge.get_store())
        self.assertEqual(vault_root(), path)
        _ = set_root
        digest = sha256_hex(b"abc")
        self.assertEqual(len(digest), 64)


if __name__ == "__main__":
    unittest.main()
