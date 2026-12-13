"""Markdown bundle, assets and LaTeX preprocess. Ports Second-Mind ``export`` tests."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from src.agents.vault_export.assets import (
    Assets,
    folder_name,
    relative_link,
    safe_file_name,
)
from src.agents.vault_export.latex import _Context, _note_label, write_project
from src.agents.vault_export.markdown import heading_slug, write_bundle
from src.agents.vault_export.notes import ExportNote, ExportScope, load_vault_notes, scope_notes


def _write_note(root: Path, rel: str, title: str, body: str, note_id: str | None = None) -> None:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    ident = note_id or title
    path.write_text(f"---\nid: {ident}\ntitle: {title}\n---\n{body}", encoding="utf-8")


class HelperTest(unittest.TestCase):
    def test_relative_links_climb_and_descend(self) -> None:
        self.assertEqual(relative_link("a.md", "b.md"), "b.md")
        self.assertEqual(relative_link("x/a.md", "b.md"), "../b.md")
        self.assertEqual(relative_link("x/a.md", "x/y/b.md"), "y/b.md")
        self.assertEqual(relative_link("x/y/a.md", "assets/p.png"), "../../assets/p.png")

    def test_heading_slugs_follow_github_rules(self) -> None:
        self.assertEqual(heading_slug("Part A: Intro!"), "part-a-intro")

    def test_folder_and_safe_names(self) -> None:
        self.assertEqual(folder_name("A / B"), "A - B")
        self.assertEqual(safe_file_name("My Plot.png"), "My-Plot.png")


class AssetsTest(unittest.TestCase):
    def test_assets_stay_inside_the_vault_and_get_unique_safe_names(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "img").mkdir()
            (root / "img" / "My Plot.png").write_bytes(b"a")
            (root / "My Plot.png").write_bytes(b"b")
            with tempfile.TemporaryDirectory() as outside_tmp:
                outside = Path(outside_tmp)
                (outside / "secret.png").write_bytes(b"s")
                assets = Assets(root)
                self.assertEqual(assets.plan("", "img/My%20Plot.png"), "assets/My-Plot.png")
                self.assertEqual(assets.plan("", "My Plot.png"), "assets/My-Plot-2.png")
                self.assertEqual(assets.plan("sub", "img/My Plot.png"), "assets/My-Plot.png")
                escape = f"../{outside.name}/secret.png"
                self.assertIsNone(assets.plan("", escape))
                self.assertIsNone(assets.plan("", "missing.png"))
                self.assertEqual(assets.count(), 2)


class BundleTest(unittest.TestCase):
    def test_bundle_rewrites_links_copies_assets_and_reports_drops(self) -> None:
        with tempfile.TemporaryDirectory() as vault_tmp, tempfile.TemporaryDirectory() as out_tmp:
            root = Path(vault_tmp)
            (root / "pics").mkdir()
            (root / "pics" / "plot one.png").write_bytes(b"png")
            _write_note(
                root,
                "sub/Target Note.md",
                "Target Note",
                "# Part A\nx ^b1\n",
                "11111111-1111-1111-1111-111111111111",
            )
            _write_note(
                root,
                "Source.md",
                "Source",
                "See [[Target Note#Part A|part]], [[Target Note#^b1]], [[Missing]].\n"
                "![[plot one.png|300]] ![[Target Note]] ![[gone.png]]\n"
                "![alt](pics/plot%20one.png) `[[code]]`\n$$\\int x$$\n",
                "22222222-2222-2222-2222-222222222222",
            )
            notes = load_vault_notes(root)
            report = write_bundle(notes, root, Path(out_tmp), "Bundle")
            self.assertEqual(report.notes, 2)
            self.assertEqual(report.assets, 1)
            folder = Path(report.path)
            source = next(n for n in notes if n.title == "Source")
            text = (folder / source.path).read_text(encoding="utf-8")
            self.assertTrue(text.startswith("---\nid: "), text)
            self.assertIn("[part](<sub/Target Note.md#part-a>)", text)
            self.assertIn("[Target Note](<sub/Target Note.md>)", text)
            self.assertIn("Missing.\n", text)
            self.assertIn("![](assets/plot-one.png)", text)
            self.assertIn("![alt](assets/plot-one.png)", text)
            self.assertIn("![[gone.png]]", text)
            self.assertIn("`[[code]]`", text)
            self.assertIn("$$\\int x$$", text)
            self.assertEqual((folder / "assets" / "plot-one.png").read_bytes(), b"png")
            target_text = (folder / "sub" / "Target Note.md").read_text(encoding="utf-8")
            self.assertIn("x ^b1", target_text)
            details = [d.detail for d in report.dropped]
            self.assertEqual(len(details), 4, details)
            self.assertTrue(any("[[Missing]]" in d for d in details))
            self.assertTrue(any("^b1" in d for d in details))
            self.assertTrue(any("![[Target Note]]" in d for d in details))
            self.assertTrue(any("![[gone.png]]" in d for d in details))
            again = write_bundle(notes, root, Path(out_tmp), "Bundle")
            self.assertNotEqual(again.path, report.path)

    def test_project_scope_filters_by_note_ids(self) -> None:
        notes = [
            ExportNote("a", "Mine", "a.md", "x"),
            ExportNote("b", "Pointed", "b.md", "y"),
            ExportNote("c", "Other", "c.md", "z"),
        ]
        scoped = scope_notes(notes, ExportScope("project", note_ids=("a", "b")))
        self.assertEqual([n.title for n in scoped], ["Mine", "Pointed"])
        self.assertEqual(len(scope_notes(notes, ExportScope("vault"))), 3)


class LatexPreprocessTest(unittest.TestCase):
    def test_preprocessing_rewrites_vault_syntax_for_pandoc(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "pixel.png").write_bytes(b"png")
            (root / "diagram.svg").write_text("<svg/>")
            _write_note(
                root,
                "Euler.md",
                "Euler & Friends",
                "# Identity\n\nWe have $e^{i\\pi} + 1 = 0$ and\n\n$$\n"
                "\\int_0^1 x\\,dx = \\tfrac12\n$$\n\nKey claim ^claim-1\n\n"
                "Starred claim ★ ^claim-2\n\n> [!note] Remember\n> Callout body.\n\n"
                "![[pixel.png]]\n\n```\n[[not a link]] ^nope\n```\n",
                "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa",
            )
            _write_note(
                root,
                "Reader.md",
                "Reader",
                "See [[Euler & Friends#^claim-1|the claim]] and [[Euler & Friends#Identity]].\n\n"
                "Also [[Nowhere]] and ![[diagram.svg]].\n\n- [ ] open task\n",
                "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb",
            )
            notes = load_vault_notes(root)
            context = _Context(notes, root, True)
            euler = context.prepare(notes[0])
            label = _note_label(notes[0])
            self.assertTrue(euler.startswith(f"# Euler \\& Friends {{#{label}}}"), euler)
            self.assertIn("## Identity", euler)
            self.assertIn(f"Key claim []{{#{label}-claim-1}}", euler)
            self.assertIn(f"Starred claim []{{#{label}-claim-2}}", euler)
            self.assertNotIn("\u2605", euler)
            self.assertIn("> **Note: Remember**\n>\n> Callout body.", euler)
            self.assertIn("![](assets/pixel.png)", euler)
            self.assertIn("[[not a link]] ^nope", euler)
            self.assertIn("$e^{i\\pi} + 1 = 0$", euler)
            reader = context.prepare(notes[1])
            self.assertIn(f"[the claim](#{label}-claim-1)", reader)
            self.assertIn(f"(#{label})", reader)
            self.assertIn("Also Nowhere and diagram\\.svg", reader)
            details = [d.detail for d in context.dropped]
            self.assertEqual(len(details), 3, details)
            self.assertTrue(any("[[Nowhere]]" in d for d in details))
            self.assertTrue(any("diagram.svg" in d for d in details))
            self.assertTrue(any("#Identity" in d for d in details))

    def test_missing_pandoc_is_reported_plainly(self) -> None:
        with tempfile.TemporaryDirectory() as vault_tmp, tempfile.TemporaryDirectory() as out_tmp:
            root = Path(vault_tmp)
            _write_note(root, "a.md", "A", "body\n", "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa")
            notes = load_vault_notes(root)
            with self.assertRaises(Exception) as caught:
                write_project(notes, "T", root, Path(out_tmp), "X", True, pandoc=None)
            error = str(caught.exception)
            self.assertIn("pandoc", error)
            self.assertIn("Markdown export still works", error)
            self.assertEqual(list(Path(out_tmp).iterdir()), [])
