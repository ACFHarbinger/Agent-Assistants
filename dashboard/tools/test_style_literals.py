#!/usr/bin/env python3
"""Tests for style_literals.py on small pieces of C++ and on a scratch tree.

Usage: python3 test_style_literals.py [-v]
"""

from __future__ import annotations

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True  # no tools/__pycache__ in the source tree
sys.path.insert(0, str(Path(__file__).resolve().parent))

import style_literals as style  # noqa: E402


def found(text: str) -> list[tuple[str, int, str]]:
    return [(f.code, f.row, f.text) for f in style.scan_text(text)]


def codes(text: str) -> list[str]:
    return [f.code for f in style.scan_text(text)]


class ColourTest(unittest.TestCase):
    def test_hex_in_a_string_is_found_with_its_line(self) -> None:
        text = 'int a;\nlabel->setStyleSheet("color: #E5B254; background: #1c130f;");\n'
        self.assertEqual(found(text), [("color-hex", 2, "#E5B254"), ("color-hex", 2, "#1c130f")])

    def test_short_and_alpha_hex(self) -> None:
        self.assertEqual(codes('a("#fff"); b("border: 1px solid #333"); c("#80ff8800");'), ["color-hex"] * 3)

    def test_a_number_sign_that_is_no_colour(self) -> None:
        for text in ('status("see issue #544 and #12");', 'go("#/review?id=abc");', '#include "x.hpp"\n',
                     'log("commit #abcdef0 landed");', 'id("item#fed");', 'say("Note: fixed in #544");',
                     'open("page#abcdef");'):
            self.assertEqual(codes(text), [], text)

    def test_comments_are_not_code(self) -> None:
        text = '// was "#e5b254" and QColor(1, 2, 3)\n/* Qt::red\n "#ffffff" */ int x = 1;\n'
        self.assertEqual(codes(text), [])

    def test_a_raw_string_and_an_escaped_quote(self) -> None:
        text = 'auto a = R"css(QLabel { color: #aabbcc; })css";\nauto b = "say \\"hi\\" #ddeeff";\n'
        self.assertEqual(found(text), [("color-hex", 1, "#aabbcc"), ("color-hex", 2, "#ddeeff")])

    def test_a_string_holds_what_looks_like_a_comment_or_its_own_end(self) -> None:
        # A quote inside a raw string, an escaped quote, and "//" in either: all still one string.
        text = ('auto a = R"x(say "hi // #aabbcc)x";\n'
                'auto b = "a \\" // #ddeeff";\n'
                'auto c = R"(\n  color: #112233;\n)";\n')
        self.assertEqual(found(text), [("color-hex", 1, "#aabbcc"), ("color-hex", 2, "#ddeeff"),
                                       ("color-hex", 4, "#112233")])

    def test_numeric_colours(self) -> None:
        text = ("QColor a(12, 34, 56); auto b = QColor(1,2,3,40); auto c = qRgb(1, 2, 3);\n"
                "auto d = QColor::fromRgbF(0.1, 0.2, 0.3); QColor e{9, 9, 9}; auto f = QColor(0xff8800);\n"
                'g("background: rgba(0, 0, 0, 120); color: rgb(1,2,3)");\n')
        self.assertEqual(codes(text), ["color-rgb"] * 8)

    def test_a_colour_built_from_values_is_not_a_literal(self) -> None:
        text = "QColor a(r, g, b); auto b = QColor(base); auto c = theme_color(this, \"muted\"); QColor d;"
        self.assertEqual(codes(text), [])

    def test_named_qt_colours_but_not_transparent(self) -> None:
        text = "p.setPen(Qt::red); p.fillRect(r, Qt::darkGray); p.setBrush(Qt::transparent); Qt::AlignLeft;"
        self.assertEqual(found(text), [("color-named", 1, "Qt::red"), ("color-named", 1, "Qt::darkGray")])


class MetricTest(unittest.TestCase):
    def test_font_sizes(self) -> None:
        text = ('f.setPointSize(11); f.setPointSizeF(10.5); f.setPixelSize(13);\n'
                'w->setStyleSheet("font-size: 12px; font-weight: 600"); x("font-size:9pt");\n')
        self.assertEqual(codes(text), ["font-size"] * 5)

    def test_a_computed_font_size_is_not_a_literal(self) -> None:
        text = 'f.setPointSizeF(base * 1.2); f.setPointSize(size); s = QString("font-size: %1px").arg(px);'
        self.assertEqual(codes(text), [])

    def test_spacing(self) -> None:
        text = ("lay->setContentsMargins(8, 8, 8, 8); lay->setSpacing(6); grid->setHorizontalSpacing(12);\n"
                'w->setStyleSheet("padding: 4px 8px; margin-top: 2px;");\n')
        self.assertEqual(codes(text), ["spacing"] * 5)

    def test_zero_and_computed_spacing_are_not_literals(self) -> None:
        text = ("lay->setContentsMargins(0, 0, 0, 0); lay->setSpacing(0); lay->setSpacing(gap);\n"
                'lay->setContentsMargins(m, m, m, m); s("padding: 0; margin: 0px");\n'
                "lay->setContentsMargins(pad2, 0, 0, 0); lay->setSpacing(gap4);\n")
        self.assertEqual(codes(text), [])

    def test_radius(self) -> None:
        self.assertEqual(codes('s("border-radius: 6px; border-top-left-radius: 4px; border-radius: 0px");'),
                         ["radius", "radius"])


class TreeTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.addCleanup(self.tmp.cleanup)
        files = {
            "src/core/theme.cpp": 'const char* bg = "#101010";\n',
            "src/ui/theme/theme_colors.hpp": 'inline QColor x(1, 2, 3);\n',
            "src/screens/atlas/a.cpp": 'x("#aabbcc");\ny("#aabbcc"); f.setPointSize(9);\n',
            "src/screens/atlas/map/b.hpp": "p.setPen(Qt::red);\n",
            "src/app/shell.cpp": "lay->setSpacing(6);\n",
            "src/app/notes.md": '"#ffffff"\n',
            "test/app/t.cpp": 'x("#ffffff");\n',
        }
        for name, text in files.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

    def run_tool(self, *args: str) -> tuple[int, str]:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = style.main(["--root", str(self.root), *args])
        return code, out.getvalue()

    def test_atlas_color_tables_and_wrappers_are_counted(self) -> None:
        path = self.root / "src/screens/atlas/common/atlas_data_colors.hpp"
        path.parent.mkdir(parents=True)
        path.write_text('DataColor fill{9, 8, 7}; auto ink = data_rgb(0x998877); QColor rim("#e5b254");')
        _, out = self.run_tool("--json")
        self.assertEqual([row["code"] for row in json.loads(out) if row["filename"].endswith(path.name)],
                         ["color-rgb", "color-rgb", "color-hex"])

    def test_json_lists_findings_outside_the_theme_files(self) -> None:
        code, out = self.run_tool("--json")
        self.assertEqual(code, 0)
        rows = json.loads(out)
        self.assertEqual([(r["filename"], r["code"], r["location"]["row"]) for r in rows], [
            ("src/app/shell.cpp", "spacing", 1),
            ("src/screens/atlas/a.cpp", "color-hex", 1),
            ("src/screens/atlas/a.cpp", "color-hex", 2),
            ("src/screens/atlas/a.cpp", "font-size", 2),
            ("src/screens/atlas/map/b.hpp", "color-named", 1),
        ])
        self.assertEqual(rows[1]["message"], "#aabbcc")

    def test_the_summary_counts_by_lane_and_code(self) -> None:
        code, out = self.run_tool()
        self.assertEqual(code, 0)
        self.assertRegex(out, r"atlas\s+2\s+0\s+1\s+1\s+0\s+0\s+4")
        self.assertRegex(out, r"app\s+0\s+0\s+0\s+0\s+1\s+0\s+1")
        self.assertRegex(out, r"total\s+2\s+0\s+1\s+1\s+1\s+0\s+5")
        self.assertIn("3 files", out)

    def test_only_one_lane_or_code(self) -> None:
        _, out = self.run_tool("--json", "--lane", "atlas", "--code", "color-hex")
        self.assertEqual(len(json.loads(out)), 2)
        _, out = self.run_tool("--json", "--lane", "app")
        self.assertEqual([r["code"] for r in json.loads(out)], ["spacing"])
        _, out = self.run_tool("--json", "--lane", "app", "--lane", "atlas", "--code", "font-size")
        self.assertEqual([r["filename"] for r in json.loads(out)], ["src/screens/atlas/a.cpp"])

    def test_a_missing_source_folder_is_an_error(self) -> None:
        with contextlib.redirect_stderr(io.StringIO()) as err:
            code = style.main(["--root", str(self.root / "nowhere")])
        self.assertEqual(code, 2)
        self.assertIn("no src folder", err.getvalue())


if __name__ == "__main__":
    unittest.main()
