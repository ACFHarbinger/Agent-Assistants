"""Gallery: read-only, sandboxed, hides blind-pack secrets."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from src.dashboard.review import gallery
from src.shared.errors import JobError


class GalleryTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self._old = os.environ.get("ROGUE_PLAY_PACKS")
        os.environ["ROGUE_PLAY_PACKS"] = self._tmp.name
        self.addCleanup(lambda: os.environ.pop("ROGUE_PLAY_PACKS", None) if self._old is None else os.environ.__setitem__("ROGUE_PLAY_PACKS", self._old))
        root = Path(self._tmp.name)
        (root / "a").mkdir()
        (root / "a" / "x.png").write_bytes(b"\x89PNGdata")
        (root / "a" / "note.txt").write_text("no")
        (root / "pack" / "PRIVATE").mkdir(parents=True)
        (root / "pack" / "PRIVATE" / "mapping.csv").write_text("secret")
        (root / "pack" / "reviews").mkdir()
        (root / "pack" / "reviews" / "me.json").write_text("{}")
        (root / "pack" / "public").mkdir()
        (root / "pack" / "public" / "pair_01.png").write_bytes(b"\x89PNG")

    def test_listing_hides_private_and_non_images(self):
        top = gallery.list_dir("")
        self.assertEqual(top["dirs"], ["a", "pack"])
        self.assertEqual([img["name"] for img in gallery.list_dir("a")["images"]], ["x.png"])
        pack = gallery.list_dir("pack")
        self.assertEqual(pack["dirs"], ["public"])

    def test_sandbox_and_hidden_paths_refused(self):
        for bad in ("../x", "a/../../x", "pack/PRIVATE", "pack/reviews", "pack/PRIVATE/mapping.csv", "/etc"):
            with self.assertRaises(JobError):
                gallery.list_dir(bad)
        for bad in ("pack/PRIVATE/mapping.csv", "pack/reviews/me.json", "a/note.txt", "../a/x.png", "a/missing.png"):
            with self.assertRaises(JobError):
                gallery.image_file(bad)

    def test_image_bytes_and_type(self):
        data, ctype = gallery.image_file("a/x.png")
        self.assertEqual((data[:4], ctype), (b"\x89PNG", "image/png"))


class GalleryMergeTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self._old = os.environ.get("ROGUE_PLAY_PACKS")
        os.environ.pop("ROGUE_PLAY_PACKS", None)
        self.addCleanup(
            lambda: os.environ.pop("ROGUE_PLAY_PACKS", None)
            if self._old is None
            else os.environ.__setitem__("ROGUE_PLAY_PACKS", self._old)
        )
        base = Path(self._tmp.name)
        self.trees = {}
        for ident in ("tree-a", "tree-b"):
            root = base / ident
            folder = root / "game" / "build" / "art_samples" / "pack"
            folder.mkdir(parents=True)
            self.trees[ident] = root

    def _fill(self, ident: str, prefix: str, count: int) -> None:
        folder = self.trees[ident] / "game" / "build" / "art_samples" / "pack"
        for i in range(count):
            (folder / f"{prefix}{i:04d}.png").write_bytes(b"\x89PNG")

    def test_merged_listing_reports_truncation_before_the_slice(self):
        self._fill("tree-a", "a", 250)
        self._fill("tree-b", "b", 250)
        with patch.object(gallery.worktrees, "read_paths",
                          return_value=[("tree-a", self.trees["tree-a"]),
                                        ("tree-b", self.trees["tree-b"])]), \
                patch.object(gallery.worktrees, "path_for", side_effect=self.trees.__getitem__):
            listing = gallery.list_dir("pack")
        self.assertEqual(len(listing["images"]), gallery._MAX)
        self.assertTrue(listing["truncated"])
        self.assertIsNone(listing["worktree"])

    def test_omitted_worktree_opens_the_read_tree_not_the_write_tree(self):
        read_root = self.trees["tree-a"] / "game" / "build" / "art_samples" / "pack"
        write_root = self.trees["tree-b"] / "game" / "build" / "art_samples" / "pack"
        (read_root / "hero.png").write_bytes(b"READPNG")
        (write_root / "hero.png").write_bytes(b"WRITEPNG")
        with patch.object(gallery.worktrees, "read_paths",
                          return_value=[("tree-a", self.trees["tree-a"])]), \
                patch.object(gallery.worktrees, "path_for", side_effect=self.trees.__getitem__), \
                patch.object(gallery.worktrees, "write_path", return_value=self.trees["tree-b"]):
            listing = gallery.list_dir("pack")
            data, _ = gallery.image_file("pack/hero.png")
        self.assertEqual([img["name"] for img in listing["images"]], ["hero.png"])
        self.assertEqual(data, b"READPNG")

    def test_named_worktree_outside_the_read_set_is_rejected_unless_known(self):
        (self.trees["tree-a"] / "game" / "build" / "art_samples" / "pack" / "hero.png").write_bytes(b"READPNG")
        (self.trees["tree-b"] / "game" / "build" / "art_samples" / "pack" / "hero.png").write_bytes(b"ASKEDPNG")

        def path_for(ident: str):
            if ident not in self.trees:
                raise JobError("unknown worktree", 404)
            return self.trees[ident]

        with patch.object(gallery.worktrees, "read_paths",
                          return_value=[("tree-a", self.trees["tree-a"])]), \
                patch.object(gallery.worktrees, "path_for", side_effect=path_for):
            with self.assertRaises(JobError) as missing:
                gallery.image_file("pack/hero.png", "no-such-tree")
            self.assertEqual(missing.exception.status, 404)
            data, _ = gallery.image_file("pack/hero.png", "tree-b")
        self.assertEqual(data, b"ASKEDPNG")


if __name__ == "__main__":
    unittest.main()
