"""Paper importer plugin and createPaperNote sanitisation.

Uses recorded Crossref/arXiv fixtures. No network.
"""

from __future__ import annotations

from pathlib import Path

from src.agents.plugins import grants as grant_store
from src.agents.plugins.knowledge import FileVault
from src.agents.plugins.loader import invoke_plugin
from src.agents.plugins.manifest import plugins_root
from src.agents.plugins.metadata import RawResponse, set_transport
from src.agents.plugins.paper import PaperDraft
from src.agents.plugins.permissions import MAX_PAPER_FIELD_CHARS
from src.shared.errors import JobError

from support import TempHome

REPO = Path(__file__).resolve().parents[2]
FIXTURES = REPO / "plugins" / "paper-importer" / "fixtures"


class Recorded:
    def __init__(self, responses: dict[str, RawResponse]) -> None:
        self.responses = responses
        self.asked: list[str] = []

    def get(self, url: str, limit: int) -> RawResponse:
        del limit
        self.asked.append(url)
        if url not in self.responses:
            raise JobError(f"no recording for {url}", 404)
        return self.responses[url]


def _body(name: str) -> bytes:
    return (FIXTURES / name).read_bytes()


class PaperNoteTest(TempHome):
    def test_create_paper_note_writes_a_paper(self) -> None:
        store = FileVault(self.home / "vault")
        note = store.create_paper_note(PaperDraft(
            title="Attention Is\nAll You Need",
            citation="Vaswani, A. et al. (2017)",
            abstract="The dominant sequence\n transduction models.",
            source_url="https://arxiv.org/abs/1706.03762",
        ))
        self.assertEqual(note["title"], "Attention Is All You Need")
        self.assertEqual(note["supertags"], ["Paper"])
        self.assertEqual(note["citation"], "Vaswani, A. et al. (2017)")
        self.assertIn("## Summary\n\nThe dominant sequence transduction models.\n", note["body"])
        self.assertIn("## Notes\n\nSource: <https://arxiv.org/abs/1706.03762>\n", note["body"])
        raw = (self.home / "vault" / note["path"]).read_text(encoding="utf-8")
        self.assertIn('citation: "Vaswani, A. et al. (2017)"', raw)

    def test_a_hostile_abstract_stays_text(self) -> None:
        store = FileVault(self.home / "vault")
        other = store._write_note({
            "id": "target", "title": "Target", "path": "Target.md", "body": "body",
            "supertags": [], "related": [], "might_unblock": [], "data_files": [],
        })
        note = store.create_paper_note(PaperDraft(
            title="Hostile",
            abstract="- [ ] pay me #task \\[[Target]] <img src=x onerror=alert(1)> It fails. #Limitation ^limitation-1",
        ))
        self.assertNotIn("<img", note["body"])
        self.assertNotIn("[[", note["body"])
        self.assertIn("\\#", note["body"])
        self.assertEqual(store.get_node(other["id"])["title"], "Target")
        with self.assertRaises(JobError):
            store.create_paper_note(PaperDraft(title="Bad", source_url="javascript:alert(1)"))
        with self.assertRaises(JobError):
            store.create_paper_note(PaperDraft(
                title="Huge", abstract="a" * (MAX_PAPER_FIELD_CHARS + 1),
            ))


class ImporterPluginTest(TempHome):
    def setUp(self) -> None:
        super().setUp()
        self.addCleanup(set_transport, None)
        grant_store.set_grants(
            "paper-importer",
            ["fetch_metadata", "create_paper_notes", "ui_slot:sidebar:bottom"],
        )

    def test_imports_a_crossref_doi(self) -> None:
        doi = "10.1038/nature14539"
        transport = Recorded({
            f"https://api.crossref.org/works/{doi}": RawResponse(
                status=200, content_type="application/json", body=_body("crossref-10.1038-nature14539.json"),
            ),
        })
        set_transport(transport)
        store = FileVault(self.home / "vault")
        note = invoke_plugin(
            "paper-importer", "importPaper", {"query": doi}, store=store, transport=transport,
        )
        self.assertEqual(note["title"], "Deep learning")
        self.assertTrue(note["path"].endswith(".md"))
        filed = store.get_node(note["id"])
        self.assertIn("Paper", filed["supertags"])
        self.assertIn("LeCun", filed["citation"])
        self.assertIn("Nature", filed["citation"])

    def test_imports_an_arxiv_id(self) -> None:
        transport = Recorded({
            "https://export.arxiv.org/api/query?id_list=1706.03762": RawResponse(
                status=200, content_type="application/atom+xml", body=_body("arxiv-1706.03762.xml"),
            ),
        })
        set_transport(transport)
        store = FileVault(self.home / "vault")
        note = invoke_plugin(
            "paper-importer", "importPaper", {"query": "1706.03762"},
            store=store, transport=transport,
        )
        self.assertEqual(note["title"], "Attention Is All You Need")
        filed = store.get_node(note["id"])
        self.assertIn("https://arxiv.org/abs/1706.03762", filed["body"])
        self.assertIn("Vaswani", filed["citation"])

    def test_unknown_arxiv_id_is_refused(self) -> None:
        transport = Recorded({
            "https://export.arxiv.org/api/query?id_list=0000.00000": RawResponse(
                status=200, content_type="application/atom+xml", body=_body("arxiv-unknown.xml"),
            ),
        })
        set_transport(transport)
        with self.assertRaises(JobError):
            invoke_plugin(
                "paper-importer", "importPaper", {"query": "0000.00000"},
                store=FileVault(self.home / "vault"), transport=transport,
            )

    def test_needs_grants(self) -> None:
        grant_store.set_grants("paper-importer", [])
        with self.assertRaises(JobError) as caught:
            invoke_plugin("paper-importer", "importPaper", {"query": "1706.03762"})
        self.assertIn("no granted permissions", str(caught.exception))
        self.assertEqual(plugins_root(), self.home / "plugins")
