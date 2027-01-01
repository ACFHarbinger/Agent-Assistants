"""``ca knowledge``: argument parsing, help, and the stdlib store client."""

from __future__ import annotations

import io
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from src.agents import workers
from src.agents.cli import clap, spec
from src.agents.cli.main import main
from src.knowledge import store


def parse(*argv: str) -> clap.Matches:
    return clap.parse(spec.build(), list(argv), env={})


def leaf(matches: clap.Matches) -> tuple[str, clap.Matches]:
    path = []
    while matches.subcommand is not None:
        name, matches = matches.subcommand
        path.append(name)
    return " ".join(path), matches


class KnowledgeParserTests(unittest.TestCase):
    def test_required_commands_parse(self) -> None:
        name, m = leaf(parse("knowledge", "status"))
        self.assertEqual(name, "knowledge status")
        name, m = leaf(parse("knowledge", "notes"))
        self.assertEqual((name, m.get("node_type")), ("knowledge notes", "note"))
        name, m = leaf(parse("knowledge", "search", "sparse gradients"))
        self.assertEqual((name, m.get("query")), ("knowledge search", "sparse gradients"))
        name, m = leaf(parse("knowledge", "note", "n1"))
        self.assertEqual((name, m.get("id")), ("knowledge note", "n1"))

    def test_write_and_graph_flags_parse(self) -> None:
        _, m = leaf(
            parse(
                "knowledge",
                "note-create",
                "--title",
                "Lemma",
                "--body",
                "Body.",
                "--supertags",
                "Claim,Note",
            )
        )
        self.assertEqual(
            (m.get("title"), m.get("body"), m.get("supertags")),
            ("Lemma", "Body.", ["Claim", "Note"]),
        )
        _, m = leaf(parse("knowledge", "search-semantic", "adam", "--limit", "5"))
        self.assertEqual((m.get("query"), m.get("limit")), ("adam", 5))
        _, m = leaf(parse("knowledge", "neighborhood", "n1", "--depth", "2"))
        self.assertEqual((m.get("id"), m.get("depth")), ("n1", 2))
        _, m = leaf(parse("knowledge", "card-create", "--note-id", "n1", "--front", "Q?"))
        self.assertEqual((m.get("note_id"), m.get("front"), m.get("lane")), ("n1", "Q?", "recall"))

    def test_search_requires_a_query(self) -> None:
        with self.assertRaises(clap.ClapError) as caught:
            parse("knowledge", "search")
        self.assertEqual(caught.exception.exit_code, 2)
        self.assertIn("query", caught.exception.text.lower())


class KnowledgeCliSandbox(unittest.TestCase):
    """Temp ``CA_HOME``; ``self.ca(...)`` runs ``ca`` in-process."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory(prefix="ca-knowledge-cli-")
        self.addCleanup(tmp.cleanup)
        self.addCleanup(workers.stop_all)
        self.root = Path(tmp.name)
        self.hub_home = self.root / "hub"
        self.home = self.root / "home"
        self.home.mkdir()
        self.env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": str(self.home),
            "CA_HOME": str(self.hub_home),
            "CA_SECRET_BACKEND": "file",
        }
        worker = os.environ.get("CA_WORKER_PYTHON")
        if worker:
            self.env["CA_WORKER_PYTHON"] = worker
        patcher = mock.patch.dict(os.environ, self.env)
        patcher.start()
        self.addCleanup(patcher.stop)

    def ca(self, *argv: str) -> tuple[int, str, str]:
        out, err = io.StringIO(), io.StringIO()
        code = main(
            list(argv), stdin=io.StringIO(""), stdout=out, stderr=err, env=self.env, cwd=self.home
        )
        return code, out.getvalue(), err.getvalue()


class KnowledgeHelpTests(KnowledgeCliSandbox):
    def test_knowledge_help_lists_the_required_commands(self) -> None:
        code, out, err = self.ca("knowledge", "--help")
        self.assertEqual(code, 0, err)
        self.assertEqual(err, "")
        self.assertIn("Knowledge store operations", out)
        self.assertIn("Usage: ca knowledge <COMMAND>", out)
        for name in ("status", "notes", "search", "note"):
            self.assertIn(name, out)

    def test_root_help_lists_knowledge(self) -> None:
        code, out, err = self.ca("--help")
        self.assertEqual(code, 0, err)
        self.assertIn("knowledge", out)
        self.assertIn("Knowledge store operations", out)

    def test_bare_knowledge_prints_help_to_stderr(self) -> None:
        code, out, err = self.ca("knowledge")
        help_code, help_out, _ = self.ca("knowledge", "--help")
        self.assertEqual((code, out, help_code), (2, "", 0))
        self.assertEqual(err, help_out)


class FakeStore:
    def __init__(self) -> None:
        self.notes = {
            "n1": {"id": "n1", "title": "Sparse gradients", "body": "Adam fails on them."},
        }

    def status(self) -> dict:
        return {"engine": "fake", "relations": ["node"]}

    def list_notes(self, *, node_type: str | None = "note") -> list[dict]:
        return list(self.notes.values())

    def get_note(self, note_id: str) -> dict:
        return self.notes[note_id]

    def search(self, query: str) -> list[dict]:
        hits = [
            row
            for row in self.notes.values()
            if query.lower() in (row["title"] + " " + row["body"]).lower()
        ]
        return hits

    def search_semantic(self, query: str, *, limit: int = 10) -> list[dict]:
        return self.search(query)[:limit]

    def create_note(self, title: str, body: str = "", **_kwargs) -> dict:
        note = {"id": "n2", "title": title, "body": body}
        self.notes[note["id"]] = note
        return note

    def update_note(self, note_id: str, **fields) -> dict:
        note = dict(self.notes[note_id])
        for key, value in fields.items():
            if value is not None:
                note[key] = value
        self.notes[note_id] = note
        return note

    def delete_note(self, note_id: str) -> None:
        del self.notes[note_id]

    def list_cards(self, *, note_id: str | None = None) -> list[dict]:
        return [{"id": "c1", "note_id": note_id or "n1", "front": "Q?"}]

    def get_card(self, card_id: str) -> dict:
        return {"id": card_id, "front": "Q?"}

    def create_card(self, note_id: str, front: str, back: str = "", **_kwargs) -> dict:
        return {"id": "c1", "note_id": note_id, "front": front, "back": back}

    def neighborhood(self, node_id: str, *, depth: int = 1) -> dict:
        return {"nodes": [{"id": node_id}], "edges": [], "depth": depth}


class KnowledgeFakeStoreTests(KnowledgeCliSandbox):
    def setUp(self) -> None:
        super().setUp()
        self.fake = FakeStore()
        patcher = mock.patch.multiple(
            store,
            status=self.fake.status,
            list_notes=self.fake.list_notes,
            get_note=self.fake.get_note,
            search=self.fake.search,
            search_semantic=self.fake.search_semantic,
            create_note=self.fake.create_note,
            update_note=self.fake.update_note,
            delete_note=self.fake.delete_note,
            list_cards=self.fake.list_cards,
            get_card=self.fake.get_card,
            create_card=self.fake.create_card,
            neighborhood=self.fake.neighborhood,
        )
        patcher.start()
        self.addCleanup(patcher.stop)

    def ok(self, *argv: str) -> str:
        code, out, err = self.ca(*argv)
        self.assertEqual(code, 0, err)
        return out

    def test_status_notes_search_and_note(self) -> None:
        status = json.loads(self.ok("knowledge", "status"))
        self.assertEqual(status["engine"], "fake")
        notes = json.loads(self.ok("knowledge", "notes"))
        self.assertEqual(notes[0]["id"], "n1")
        hits = json.loads(self.ok("knowledge", "search", "Adam"))
        self.assertEqual(hits[0]["id"], "n1")
        note = json.loads(self.ok("knowledge", "note", "n1"))
        self.assertEqual(note["title"], "Sparse gradients")

    def test_create_update_delete_and_graph_commands(self) -> None:
        created = json.loads(
            self.ok("knowledge", "note-create", "--title", "RMSProp", "--body", "Fixes noise.")
        )
        self.assertEqual(created["title"], "RMSProp")
        updated = json.loads(self.ok("knowledge", "note-update", "n1", "--title", "Adam"))
        self.assertEqual(updated["title"], "Adam")
        self.assertEqual(self.ok("knowledge", "note-delete", "n2"), "ok\n")
        cards = json.loads(self.ok("knowledge", "cards", "--note-id", "n1"))
        self.assertEqual(cards[0]["id"], "c1")
        card = json.loads(self.ok("knowledge", "card-create", "--note-id", "n1", "--front", "Q?"))
        self.assertEqual(card["front"], "Q?")
        graph = json.loads(self.ok("knowledge", "neighborhood", "n1", "--depth", "1"))
        self.assertEqual(graph["nodes"][0]["id"], "n1")

    def test_note_update_without_fields_is_an_error(self) -> None:
        code, out, err = self.ca("knowledge", "note-update", "n1")
        self.assertEqual(code, 1)
        self.assertEqual(out, "")
        self.assertIn("nothing to update", err)


def _worker_has_pycozo() -> bool:
    python = os.environ.get("CA_WORKER_PYTHON", "").strip()
    if not python:
        from src.agents.workers import python_command

        python = python_command()
    try:
        return (
            subprocess.run(
                [python, "-c", "import pycozo"],
                check=False,
                capture_output=True,
                timeout=30,
            ).returncode
            == 0
        )
    except (OSError, subprocess.SubprocessError):
        return False


@unittest.skipUnless(_worker_has_pycozo(), "knowledge worker/pycozo is not installed")
class KnowledgeLiveStoreTests(KnowledgeCliSandbox):
    def ok(self, *argv: str) -> str:
        code, out, err = self.ca(*argv)
        self.assertEqual(code, 0, err)
        return out

    def test_status_create_list_search_and_get(self) -> None:
        status = json.loads(self.ok("knowledge", "status"))
        self.assertEqual(status["engine"], "cozo")
        created = json.loads(
            self.ok(
                "knowledge",
                "note-create",
                "--title",
                "Sparse gradients",
                "--body",
                "Adam fails on sparse gradients.",
            )
        )
        notes = json.loads(self.ok("knowledge", "notes"))
        self.assertTrue(any(row["id"] == created["id"] for row in notes))
        hits = json.loads(self.ok("knowledge", "search", "Adam"))
        self.assertEqual(hits[0]["id"], created["id"])
        note = json.loads(self.ok("knowledge", "note", created["id"]))
        self.assertEqual(note["title"], "Sparse gradients")
