"""Vault export syntax. Ports Second-Mind ``export/syntax.rs`` tests."""

from __future__ import annotations

import unittest

from src.agents.vault_export.syntax import (
    Fence,
    Image,
    WikiLink,
    block_anchor,
    callout,
    rewrite_inlines,
    split_frontmatter,
)


def collect(body: str):
    found = []

    def render(inline):
        found.append(inline)
        return ""

    rewrite_inlines(body, render)
    return found


class SyntaxTest(unittest.TestCase):
    def test_parses_wikilink_forms_and_skips_code(self) -> None:
        found = collect(
            "See [[Note#Part|shown]] and ![[pic.png]] and [[#^abc]].\n"
            "`[[no]]`\n```\n[[no]]\n```\n![a b](<img/x y.png>)\n"
        )
        self.assertEqual(len(found), 4)
        first = found[0].wiki
        self.assertIsInstance(first, WikiLink)
        self.assertEqual(first.target, "Note")
        self.assertEqual(first.heading, "Part")
        self.assertEqual(first.alias, "shown")
        self.assertFalse(first.embed)
        embed = found[1].wiki
        self.assertTrue(embed.embed)
        self.assertEqual(embed.target, "pic.png")
        block = found[2].wiki
        self.assertEqual(block.target, "")
        self.assertEqual(block.block, "abc")
        image = found[3].image
        self.assertIsInstance(image, Image)
        self.assertEqual(image.url, "img/x y.png")
        self.assertEqual(image.alt, "a b")

    def test_unchanged_text_round_trips(self) -> None:
        body = "# T\n\nplain $x$ [link](u) `[[c]]`\n"

        def boom(_inline):
            raise AssertionError("should not rewrite")

        self.assertEqual(rewrite_inlines(body, boom), body)

    def test_frontmatter_anchor_and_callout_helpers(self) -> None:
        self.assertEqual(
            split_frontmatter("---\nid: 1\n---\nbody"),
            ("---\nid: 1\n---\n", "body"),
        )
        self.assertEqual(split_frontmatter("body"), ("", "body"))
        self.assertEqual(block_anchor("Some text ^eq-1"), ("Some text", "eq-1"))
        self.assertEqual(block_anchor("^eq-1"), ("", "eq-1"))
        self.assertIsNone(block_anchor("x^2"))
        self.assertEqual(block_anchor("Starred ★ ^eq-2"), ("Starred", "eq-2"))
        self.assertEqual(block_anchor("★ ^eq-3"), ("", "eq-3"))
        self.assertEqual(block_anchor("Glued★ ^eq-4"), ("Glued★", "eq-4"))
        self.assertEqual(callout("> [!warning]- Mind it"), (">", "warning", "Mind it"))
        self.assertIsNone(callout("> plain"))

    def test_fence_tracks_lengths_and_closer(self) -> None:
        fence = Fence()
        self.assertTrue(fence.code_line("````md"))
        self.assertTrue(fence.code_line("```"))
        self.assertTrue(fence.is_open())
        self.assertEqual(fence.closer(), "````")
        self.assertTrue(fence.code_line("````"))
        self.assertFalse(fence.is_open())
        self.assertFalse(fence.code_line("text"))
