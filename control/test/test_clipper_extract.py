"""Web-clip HTML extraction. Port of Second-Mind ``vault/clip.rs`` tests."""

from __future__ import annotations

from src.agents.clipper.extract import ClipRequest, preview_clip
from src.agents.clipper.file import file_clip
from src.agents.plugins.cozo_store import CozoKnowledgeStore, knowledge_worker_available
from src.agents.plugins.knowledge import FileVault
from src.knowledge import store
from src.shared.errors import JobError

from support import TempHome


def request(html: str) -> ClipRequest:
    return ClipRequest(
        url="https://example.com/article",
        title="",
        html=html,
        truncated=False,
        captured_at="2026-12-05",
    )


class ExtractTest(TempHome):
    def test_article_text_is_kept_and_chrome_is_not(self) -> None:
        html = (
            "<html><head><title>Particle &amp; field</title><script>secretTokenValue()</script></head>"
            "<body><nav>Skip this navigation</nav>"
            "<article><h1>Hello</h1><p>Body text that is long enough to be the article region for the reader.</p>"
            '<img src="a.png"><img src="b.png" alt="plot"></article></body></html>'
        )
        outcome = preview_clip(request(html))
        self.assertEqual(outcome.title, "Particle & field")
        self.assertIn("# Hello", outcome.markdown)
        self.assertIn("Body text that is long enough", outcome.markdown)
        self.assertNotIn("secretTokenValue", outcome.markdown)
        self.assertNotIn("Skip this navigation", outcome.markdown)
        self.assertEqual(outcome.warnings, ["2 images could not be captured"])
        self.assertIn("> Clip quality: 2 images could not be captured", outcome.markdown)
        self.assertIsNone(outcome.path)

    def test_a_short_article_falls_back_to_the_page(self) -> None:
        html = "<article>Hi</article><p>The rest of the page is the readable content we keep.</p>"
        incoming = request(html)
        incoming.title = "Kept"
        outcome = preview_clip(incoming)
        self.assertIn("Hi", outcome.markdown)
        self.assertIn("The rest of the page is the readable content we keep.", outcome.markdown)
        self.assertEqual(outcome.warnings, [])

    def test_plain_text_is_clipped_and_an_empty_page_is_reported(self) -> None:
        plain_request = request("A paragraph worth keeping.")
        plain_request.title = "Kept"
        plain = preview_clip(plain_request)
        self.assertEqual(plain.markdown, "A paragraph worth keeping.\n")
        self.assertEqual(plain.warnings, [])
        empty = preview_clip(request("<html><body><script>only()</script></body></html>"))
        self.assertIn("no readable text could be extracted", empty.warnings)
        self.assertIn("the page had no title", empty.warnings)
        self.assertEqual(empty.title, "Web clip")

    def test_a_bad_url_is_refused(self) -> None:
        bad = request("<p>Hi there, this is long enough.</p>")
        bad.url = "javascript:alert(1)"
        with self.assertRaises(JobError):
            preview_clip(bad)

    def test_filing_writes_frontmatter(self) -> None:
        store = FileVault(self.home / "vault")
        incoming = request(
            "<article><h1>Hello</h1><p>Body text that is long enough to be the article region for the reader.</p>"
            '<img src="x.png"></article>'
        )
        incoming.title = "Hello"
        filed = file_clip(incoming, store)
        self.assertTrue(filed.path.startswith("clips/"))
        raw = (self.home / "vault" / filed.path).read_text(encoding="utf-8")
        self.assertIn('supertags: ["WebClip"]', raw)
        self.assertIn('title: "Hello"', raw)
        self.assertIn('source_url: "https://example.com/article"', raw)
        self.assertIn('captured_at: "2026-12-05"', raw)
        self.assertIn('clip_warnings: ["1 image could not be captured"]', raw)
        self.assertIn("# Hello", raw)
        index = (self.home / "vault" / "web_clips.json").read_text(encoding="utf-8")
        self.assertIn("https://example.com/article", index)
        self.assertIn(filed.id, index)

    def test_filing_through_the_native_store_when_the_worker_runs(self) -> None:
        from test_plugins_cozo_store import _prefer_worker_python

        _prefer_worker_python()
        if not knowledge_worker_available(db=str(self.home / "knowledge" / "clip.db")):
            self.skipTest("knowledge worker cannot run (pycozo missing)")
        native = CozoKnowledgeStore(
            db=str(self.home / "knowledge" / "clip.db"), vault=self.home / "vault"
        )
        incoming = request(
            "<article><h1>Hello</h1><p>Body text that is long enough to be the article region for the reader.</p>"
            '<img src="x.png"></article>'
        )
        incoming.title = "Hello"
        filed = file_clip(incoming, native)
        self.assertTrue(filed.path.startswith("clips/"))
        note = native.get_node(filed.id)
        self.assertEqual(note["supertags"], ["WebClip"])
        self.assertEqual(note["web_clip"]["source_url"], "https://example.com/article")
        stored = store.get_note(filed.id, db=str(self.home / "knowledge" / "clip.db"))
        self.assertEqual(stored["path"], filed.path)
        self.assertIn("WebClip", stored["supertags"])
