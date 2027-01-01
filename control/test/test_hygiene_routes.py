"""HTTP routes for graph hygiene, dormant search, and duplicate dismissal."""

from __future__ import annotations

import subprocess
import unittest
from unittest.mock import patch

from src.agents import workers
from src.agents.routes import ANY, OVERSEER
from src.agents.routes import hygiene as family
from src.knowledge import store

from support import ServerCase

IDEA = "11111111-1111-4111-8111-111111111111"
EXPERIMENT = "22222222-2222-4222-8222-222222222222"
RENAMED = "33333333-3333-4333-8333-333333333333"
TWIN_A = "55555555-5555-4555-8555-555555555555"
TWIN_B = "66666666-6666-4666-8666-666666666666"


class RowTest(unittest.TestCase):
    def test_reads_are_any_and_writes_are_overseer(self) -> None:
        rows = {(row.method, row.path): row.role for row in family.ROUTES}
        self.assertEqual(rows[("GET", "/ca/hygiene/renames")], ANY)
        self.assertEqual(rows[("GET", "/ca/hygiene/unblock")], ANY)
        self.assertEqual(rows[("GET", "/ca/hygiene/duplicates")], ANY)
        self.assertEqual(rows[("POST", "/ca/hygiene/renames/apply")], OVERSEER)
        self.assertEqual(rows[("POST", "/ca/hygiene/renames/dismiss")], OVERSEER)
        self.assertEqual(rows[("POST", "/ca/hygiene/unblock/dismiss")], OVERSEER)
        self.assertEqual(rows[("POST", "/ca/hygiene/duplicates/dismiss")], OVERSEER)
        paths = [path for _, path in ((row.method, row.path) for row in family.ROUTES)]
        first_id = min(i for i, path in enumerate(paths) if "{id}" in path)
        self.assertLess(paths.index("/ca/hygiene/renames"), first_id)


class HygieneRouteTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.start(rows=family.ROUTES)

    def test_reads_and_overseer_writes(self) -> None:
        stale = [
            {
                "note_id": RENAMED,
                "old_title": "Old Title",
                "new_title": "New Title",
                "renamed_at": 1.0,
                "notes": [],
            }
        ]
        suggestions = [
            {
                "idea_id": IDEA,
                "from_anchor": "",
                "limitation": {"note_id": EXPERIMENT, "slug": "lim-1"},
                "score": 1.0,
                "source": "text",
            }
        ]
        with (
            patch("src.agents.routes.hygiene.hygiene.list_stale_renames", return_value=stale),
            patch(
                "src.agents.routes.hygiene.hygiene.list_unblock_suggestions",
                return_value=suggestions,
            ),
            patch("src.agents.routes.hygiene.hygiene.list_duplicate_proposals", return_value=[]),
            patch(
                "src.agents.routes.hygiene.hygiene.apply_rewrite",
                return_value={"id": "log", "touched": []},
            ) as apply_rewrite,
            patch("src.agents.routes.hygiene.hygiene.dismiss_rewrite") as dismiss_rewrite,
            patch("src.agents.routes.hygiene.hygiene.dismiss_suggestion") as dismiss_suggestion,
            patch("src.agents.routes.hygiene.hygiene.dismiss_duplicate") as dismiss_duplicate,
        ):
            status, _, payload = self.call("GET", "/ca/hygiene/renames")
            self.assertEqual(status, 200, payload)
            self.assertEqual(payload[0]["note_id"], RENAMED)

            status, _, payload = self.call("GET", f"/ca/hygiene/unblock?idea_id={IDEA}")
            self.assertEqual(status, 200, payload)
            self.assertEqual(payload[0]["limitation"]["note_id"], EXPERIMENT)

            status, _, payload = self.call("GET", "/ca/hygiene/duplicates")
            self.assertEqual(status, 200, payload)
            self.assertEqual(payload, [])

            status, _, payload = self.call(
                "POST",
                "/ca/hygiene/renames/apply",
                {"note_id": RENAMED, "old_title": "Old Title"},
            )
            self.assertEqual(status, 200, payload)
            apply_rewrite.assert_called_once_with(RENAMED, "Old Title")

            status, _, payload = self.call(
                "POST",
                "/ca/hygiene/renames/dismiss",
                {"note_id": RENAMED, "old_title": "Old Title"},
            )
            self.assertEqual(status, 200, payload)
            dismiss_rewrite.assert_called_once_with(RENAMED, "Old Title")

            status, _, payload = self.call(
                "POST",
                "/ca/hygiene/unblock/dismiss",
                {"idea_id": IDEA, "to_id": EXPERIMENT, "to_anchor": "lim-1"},
            )
            self.assertEqual(status, 200, payload)
            dismiss_suggestion.assert_called_once_with(IDEA, EXPERIMENT, "lim-1")

            status, _, payload = self.call(
                "POST",
                "/ca/hygiene/duplicates/dismiss",
                {"a_id": TWIN_A, "b_id": TWIN_B},
            )
            self.assertEqual(status, 200, payload)
            dismiss_duplicate.assert_called_once_with(TWIN_A, TWIN_B)

    def test_unblock_requires_idea_id(self) -> None:
        status, _, payload = self.call("GET", "/ca/hygiene/unblock")
        self.assertEqual(status, 400, payload)


def _knowledge_worker_missing() -> str | None:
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
class LiveHygieneRouteTest(ServerCase):
    """Live HTTP writes through the knowledge worker. Does not mock store.call."""

    def setUp(self) -> None:
        super().setUp()
        self.addCleanup(workers.stop_all)
        self.start(rows=family.ROUTES)

    def call_db(self, method: str, path: str, body=None):
        return self.call(method, path, body, timeout=60.0)

    def test_live_rename_apply_and_dismissals(self) -> None:
        renamed = store.create_note("New Title", "renamed")
        linker = store.create_note("Linker", "See [[Old Title]].")
        status, _, recorded = self.call_db(
            "POST",
            "/ca/hygiene/renames",
            {
                "note_id": renamed["id"],
                "old_title": "Old Title",
                "new_title": "New Title",
            },
        )
        self.assertEqual(status, 200, recorded)
        self.assertEqual(recorded["note_id"], renamed["id"])

        status, _, stale = self.call_db("GET", "/ca/hygiene/renames")
        self.assertEqual(status, 200, stale)
        self.assertEqual(len(stale), 1)
        self.assertEqual(stale[0]["note_id"], renamed["id"])
        self.assertEqual(stale[0]["notes"][0]["id"], linker["id"])

        status, _, entry = self.call_db(
            "POST",
            "/ca/hygiene/renames/apply",
            {"note_id": renamed["id"], "old_title": "Old Title"},
        )
        self.assertEqual(status, 200, entry)
        self.assertEqual(entry["touched"][0]["id"], linker["id"])
        self.assertIn("[[New Title]]", store.get_note(linker["id"])["body"])

        keep = store.create_note("Keep", "See [[Old Title]].")
        status, _, recorded = self.call_db(
            "POST",
            "/ca/hygiene/renames",
            {
                "note_id": renamed["id"],
                "old_title": "Old Title",
                "new_title": "New Title",
            },
        )
        self.assertEqual(status, 200, recorded)
        status, _, payload = self.call_db(
            "POST",
            "/ca/hygiene/renames/dismiss",
            {"note_id": renamed["id"], "old_title": "Old Title"},
        )
        self.assertEqual(status, 200, payload)
        status, _, stale = self.call_db("GET", "/ca/hygiene/renames")
        self.assertEqual(status, 200, stale)
        self.assertEqual(stale, [])
        self.assertIn("[[Old Title]]", store.get_note(keep["id"])["body"])

        experiment = store.create_note(
            "Adam trial",
            "outcome: failed\n#Experiment\n\nSparse gradients stall Adam. #Limitation ^lim-1\n",
            supertags=["Experiment"],
        )
        idea = store.create_note("Sparse recovery", "RMSProp helps sparse gradients.")
        status, _, suggestions = self.call_db("GET", f"/ca/hygiene/unblock?idea_id={idea['id']}")
        self.assertEqual(status, 200, suggestions)
        self.assertEqual(suggestions[0]["limitation"]["note_id"], experiment["id"])
        status, _, payload = self.call_db(
            "POST",
            "/ca/hygiene/unblock/dismiss",
            {"idea_id": idea["id"], "to_id": experiment["id"], "to_anchor": "lim-1"},
        )
        self.assertEqual(status, 200, payload)
        status, _, suggestions = self.call_db("GET", f"/ca/hygiene/unblock?idea_id={idea['id']}")
        self.assertEqual(status, 200, suggestions)
        self.assertEqual(suggestions, [])

        twin_a = store.create_note("Same concept", "identical wording here")
        twin_b = store.create_note("Same concept copy", "identical wording here")
        status, _, payload = self.call_db(
            "POST",
            "/ca/hygiene/duplicates/dismiss",
            {"a_id": twin_a["id"], "b_id": twin_b["id"]},
        )
        self.assertEqual(status, 200, payload)
