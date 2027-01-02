"""Graph hygiene client and worker helpers.

Cozo tests skip when pycozo is missing. The stdlib client is still covered
with a fake ``query`` / ``call``.
"""

from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
import uuid
from pathlib import Path
from unittest.mock import patch

from src.agents import workers
from src.knowledge import hygiene, store
from src.shared.errors import JobError

try:
    from pycozo.client import Client
    from src.agents.workers.knowledge import hygiene as worker
    from src.agents.workers.knowledge import notes
    from src.agents.workers.knowledge.engine import KnowledgeEngine
except ImportError:
    Client = None  # type: ignore[misc, assignment]


IDEA = "11111111-1111-4111-8111-111111111111"
EXPERIMENT = "22222222-2222-4222-8222-222222222222"
RENAMED = "33333333-3333-4333-8333-333333333333"
LINKER = "44444444-4444-4444-8444-444444444444"
TWIN_A = "55555555-5555-4555-8555-555555555555"
TWIN_B = "66666666-6666-4666-8666-666666666666"


def _result(headers: list[str], rows: list[list[object]]) -> dict:
    return {"headers": headers, "rows": rows}


class FakeStore:
    def __init__(self) -> None:
        self.calls: list[tuple[str, dict]] = []
        self.tables: dict[str, dict] = {}

    def query(self, script: str, params: dict | None = None, *, db=None) -> dict:
        params = params or {}
        if "*hygiene_rename{" in script:
            return self.tables.get("hygiene_rename", _result([], []))
        if "*hygiene_log{" in script:
            return self.tables.get("hygiene_log", _result([], []))
        if "*note_search{" in script:
            return self.tables.get("note_search", _result([], []))
        if "*node{" in script:
            return self.tables.get("node", _result([], []))
        if "*limitation{" in script:
            return self.tables.get("limitation", _result([], []))
        if "*research_note{" in script:
            return self.tables.get("research_note", _result([], []))
        if "*unblock_dismissal{" in script:
            return self.tables.get("unblock_dismissal", _result([], []))
        if "*unblock_link{" in script:
            return self.tables.get("unblock_link", _result([], []))
        if "*edge{" in script:
            return self.tables.get("edge", _result([], []))
        if "*duplicate_dismissal{" in script:
            return self.tables.get("duplicate_dismissal", _result([], []))
        if "*semantic_index{" in script:
            return self.tables.get("semantic_index", _result([], []))
        return _result([], [])

    def call(self, method: str, params: dict | None = None, *, db=None, timeout=60.0):
        payload = dict(params or {})
        self.calls.append((method, payload))
        if method == "hygiene_apply":
            return {"id": "log", "touched": [{"id": LINKER, "title": "Linker"}]}
        return None


class RewriteHelperTest(unittest.TestCase):
    def test_rewrite_keeps_alias_and_heading(self) -> None:
        from src.agents.workers.knowledge.hygiene import rewrite_wikilinks

        body, count = rewrite_wikilinks(
            "See [[Old Title|alias]] and [[Old Title#^block]] and [[Other]].",
            "Old Title",
            "New Title",
        )
        self.assertEqual(count, 2)
        self.assertIn("[[New Title|alias]]", body)
        self.assertIn("[[New Title#^block]]", body)
        self.assertIn("[[Other]]", body)


class ClientFakeTest(unittest.TestCase):
    def setUp(self) -> None:
        self.fake = FakeStore()
        self.query_patch = patch("src.knowledge.hygiene.store.query", self.fake.query)
        self.call_patch = patch("src.knowledge.hygiene.store.call", self.fake.call)
        self.query_patch.start()
        self.call_patch.start()
        self.addCleanup(self.query_patch.stop)
        self.addCleanup(self.call_patch.stop)

    def test_list_stale_renames_from_query(self) -> None:
        self.fake.tables["hygiene_rename"] = _result(
            ["note_id", "old_title", "new_title", "renamed_at", "dismissed"],
            [[RENAMED, "Old Title", "New Title", 10.0, False]],
        )
        self.fake.tables["node"] = _result(
            ["id", "title", "path", "node_type", "supertags", "links"],
            [
                [RENAMED, "New Title", "n.md", "note", [], []],
                [LINKER, "Linker", "l.md", "note", [], []],
            ],
        )
        self.fake.tables["note_search"] = _result(
            ["id", "text"],
            [
                [RENAMED, "New Title\nbody"],
                [LINKER, "Linker\nSee [[Old Title]]."],
            ],
        )
        found = hygiene.list_stale_renames()
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0]["note_id"], RENAMED)
        self.assertEqual(found[0]["old_title"], "Old Title")
        self.assertEqual(found[0]["notes"][0]["id"], LINKER)

    def test_apply_and_dismiss_rewrite_use_call(self) -> None:
        entry = hygiene.apply_rewrite(RENAMED, "Old Title")
        self.assertEqual(entry["touched"][0]["id"], LINKER)
        hygiene.dismiss_rewrite(RENAMED, "Old Title")
        methods = [method for method, _ in self.fake.calls]
        self.assertEqual(methods, ["hygiene_apply", "hygiene_dismiss"])
        self.assertEqual(self.fake.calls[0][1]["note_id"], RENAMED)

    def test_list_unblock_suggestions_skips_dismissed(self) -> None:
        self.fake.tables["node"] = _result(
            ["id", "title", "path", "node_type", "supertags", "links"],
            [
                [IDEA, "Sparse recovery", "i.md", "note", [], []],
                [EXPERIMENT, "Adam trial", "e.md", "note", ["Experiment"], []],
            ],
        )
        self.fake.tables["note_search"] = _result(
            ["id", "text"],
            [
                [IDEA, "Sparse recovery\nRMSProp helps sparse gradients."],
                [
                    EXPERIMENT,
                    (
                        "Adam trial\noutcome: failed\n#Experiment\n\n"
                        "Sparse gradients stall Adam. #Limitation ^lim-1\n"
                    ),
                ],
            ],
        )
        self.fake.tables["limitation"] = _result([], [])
        found = hygiene.list_unblock_suggestions(IDEA)
        self.assertEqual(len(found), 1)
        self.assertEqual(found[0]["limitation"]["note_id"], EXPERIMENT)
        self.fake.tables["unblock_dismissal"] = _result(
            ["to_id", "to_anchor"], [[EXPERIMENT, "lim-1"]]
        )
        self.assertEqual(hygiene.list_unblock_suggestions(IDEA), [])

    def test_dismiss_suggestion_and_duplicate_use_call(self) -> None:
        hygiene.dismiss_suggestion(IDEA, EXPERIMENT, "lim-1")
        hygiene.dismiss_duplicate(TWIN_B, TWIN_A)
        methods = [method for method, _ in self.fake.calls]
        self.assertEqual(methods, ["hygiene_unblock_dismiss", "hygiene_duplicate_dismiss"])
        self.assertEqual(self.fake.calls[0][1]["to_anchor"], "lim-1")

    def test_duplicate_proposals_hide_dismissed_pair(self) -> None:
        vector = [1.0] + [0.0] * 383
        self.fake.tables["node"] = _result(
            ["id", "title", "path", "node_type", "supertags", "links"],
            [
                [TWIN_A, "Twin A", "a.md", "note", [], []],
                [TWIN_B, "Twin B", "b.md", "note", [], []],
            ],
        )
        self.fake.tables["note_search"] = _result(
            ["id", "text"],
            [[TWIN_A, "Twin A\n"], [TWIN_B, "Twin B\n"]],
        )
        self.fake.tables["semantic_index"] = _result(
            ["id", "embedding"],
            [[TWIN_A, vector], [TWIN_B, vector]],
        )
        found = hygiene.list_duplicate_proposals()
        self.assertEqual(len(found), 1)
        self.fake.tables["duplicate_dismissal"] = _result(["a_id", "b_id"], [[TWIN_A, TWIN_B]])
        self.assertEqual(hygiene.list_duplicate_proposals(), [])

    def test_rejects_bad_ids(self) -> None:
        with self.assertRaises(JobError):
            hygiene.apply_rewrite("not-a-uuid", "Old")
        with self.assertRaises(JobError):
            hygiene.dismiss_duplicate(TWIN_A, TWIN_A)
        with self.assertRaises(JobError):
            hygiene.dismiss_suggestion(IDEA, EXPERIMENT, "bad slug")


@unittest.skipIf(Client is None, "pycozo / cozo-embedded is not installed")
class WorkerHygieneTest(unittest.TestCase):
    def setUp(self) -> None:
        self.engine = KnowledgeEngine.open(":memory:")
        self.addCleanup(self.engine.close)

    def test_rename_apply_dismiss_and_log(self) -> None:
        renamed = notes.create_note(self.engine, "New Title", "renamed")
        linker = notes.create_note(self.engine, "Linker", "See [[Old Title]].")
        worker.record_rename(self.engine, renamed["id"], "Old Title", "New Title")
        stale = worker.list_stale_renames(self.engine)
        self.assertEqual(len(stale), 1)
        self.assertEqual(stale[0]["notes"][0]["id"], linker["id"])
        entry = worker.apply_rewrite(self.engine, renamed["id"], "Old Title")
        self.assertEqual(entry["touched"][0]["id"], linker["id"])
        self.assertIn("[[New Title]]", notes.get_note(self.engine, linker["id"])["body"])
        log = worker.list_log(self.engine)
        self.assertEqual(log[0]["id"], entry["id"])
        worker.undo_rewrite(self.engine, entry["id"])
        self.assertIn("[[Old Title]]", notes.get_note(self.engine, linker["id"])["body"])

        other = notes.create_note(self.engine, "Keep", "See [[Old Title]].")
        worker.record_rename(self.engine, renamed["id"], "Old Title", "New Title")
        worker.dismiss_rewrite(self.engine, renamed["id"], "Old Title")
        self.assertEqual(worker.list_stale_renames(self.engine), [])
        self.assertIn("[[Old Title]]", notes.get_note(self.engine, other["id"])["body"])

    def test_dormant_suggestion_and_dismissals(self) -> None:
        experiment = notes.create_note(
            self.engine,
            "Adam trial",
            "outcome: failed\n#Experiment\n\nSparse gradients stall Adam. #Limitation ^lim-1\n",
            supertags=["Experiment"],
        )
        idea = notes.create_note(self.engine, "Sparse recovery", "RMSProp helps sparse gradients.")
        hits = worker.search_dormant(self.engine, "sparse gradients")
        self.assertTrue(any(hit["limitation"]["note_id"] == experiment["id"] for hit in hits))
        suggestions = worker.list_unblock_suggestions(self.engine, idea["id"])
        self.assertEqual(suggestions[0]["limitation"]["note_id"], experiment["id"])
        worker.dismiss_suggestion(self.engine, idea["id"], experiment["id"], "lim-1")
        self.assertEqual(worker.list_unblock_suggestions(self.engine, idea["id"]), [])

        twin_a = notes.create_note(self.engine, "Same concept", "identical wording here")
        twin_b = notes.create_note(self.engine, "Same concept copy", "identical wording here")
        worker.dismiss_duplicate(self.engine, twin_b["id"], twin_a["id"])
        dismissed = {
            (row["a_id"], row["b_id"])
            for row in self.engine.rows("?[a_id, b_id] := *duplicate_dismissal{a_id, b_id}")
        }
        pair = tuple(sorted((twin_a["id"], twin_b["id"])))
        self.assertIn(pair, {(str(a), str(b)) for a, b in dismissed})

    def test_dispatch_unknown_method(self) -> None:
        with self.assertRaises(JobError) as caught:
            worker.dispatch(self.engine, "hygiene_missing", {})
        self.assertEqual(caught.exception.status, 404)


def _knowledge_worker_missing() -> str | None:
    """None when the knowledge worker interpreter can import pycozo."""
    try:
        done = subprocess.run(
            [workers.python_command(), "-c", "import pycozo"],
            capture_output=True,
            timeout=60,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return (
            f"knowledge worker interpreter cannot run ({type(exc).__name__}); set CA_WORKER_PYTHON"
        )
    if done.returncode != 0:
        return "knowledge worker interpreter lacks pycozo; set CA_WORKER_PYTHON"
    return None


_WORKER_MISSING = _knowledge_worker_missing()


@unittest.skipIf(_WORKER_MISSING is not None, _WORKER_MISSING or "")
class LiveWorkerHygieneTest(unittest.TestCase):
    """Live ``store.call`` writes. Does not mock the worker path."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory(prefix="ca-hygiene-live-")
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        patcher = patch.dict(os.environ, {"CA_HOME": str(self.home)})
        patcher.start()
        self.addCleanup(patcher.stop)
        self.addCleanup(workers.stop_all)
        self.db = str(self.home / "knowledge" / "store.db")
        store.migrate(db=self.db)

    def test_live_record_list_apply_and_dismissals(self) -> None:
        renamed = store.create_note("New Title", "renamed", db=self.db)
        linker = store.create_note("Linker", "See [[Old Title]].", db=self.db)
        recorded = hygiene.record_rename(renamed["id"], "Old Title", "New Title", db=self.db)
        self.assertEqual(recorded["note_id"], renamed["id"])
        stale = hygiene.list_stale_renames(db=self.db)
        self.assertEqual(len(stale), 1)
        self.assertEqual(stale[0]["note_id"], renamed["id"])
        self.assertEqual(stale[0]["notes"][0]["id"], linker["id"])
        entry = hygiene.apply_rewrite(renamed["id"], "Old Title", db=self.db)
        self.assertEqual(entry["touched"][0]["id"], linker["id"])
        self.assertIn("[[New Title]]", store.get_note(linker["id"], db=self.db)["body"])

        keep = store.create_note("Keep", "See [[Old Title]].", db=self.db)
        hygiene.record_rename(renamed["id"], "Old Title", "New Title", db=self.db)
        hygiene.dismiss_rewrite(renamed["id"], "Old Title", db=self.db)
        self.assertEqual(hygiene.list_stale_renames(db=self.db), [])
        self.assertIn("[[Old Title]]", store.get_note(keep["id"], db=self.db)["body"])

        experiment = store.create_note(
            "Adam trial",
            "outcome: failed\n#Experiment\n\nSparse gradients stall Adam. #Limitation ^lim-1\n",
            supertags=["Experiment"],
            db=self.db,
        )
        idea = store.create_note("Sparse recovery", "RMSProp helps sparse gradients.", db=self.db)
        suggestions = hygiene.list_unblock_suggestions(idea["id"], db=self.db)
        self.assertEqual(suggestions[0]["limitation"]["note_id"], experiment["id"])
        hygiene.dismiss_suggestion(idea["id"], experiment["id"], "lim-1", db=self.db)
        self.assertEqual(hygiene.list_unblock_suggestions(idea["id"], db=self.db), [])

        twin_a = store.create_note("Same concept", "identical wording here", db=self.db)
        twin_b = store.create_note("Same concept copy", "identical wording here", db=self.db)
        hygiene.dismiss_duplicate(twin_b["id"], twin_a["id"], db=self.db)
        dismissed = {
            (str(row.get("a_id")), str(row.get("b_id")))
            for row in hygiene.query(
                "?[a_id, b_id] := *duplicate_dismissal{a_id, b_id}", db=self.db
            )
        }
        pair = tuple(sorted((twin_a["id"], twin_b["id"])))
        self.assertIn(pair, dismissed)


class UuidSanityTest(unittest.TestCase):
    def test_fixture_ids_are_uuids(self) -> None:
        for value in (IDEA, EXPERIMENT, RENAMED, LINKER, TWIN_A, TWIN_B):
            uuid.UUID(value)
