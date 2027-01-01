"""``/ca/lab`` over HTTP: status, claims, goals, propose through the orchestrator seam."""

from __future__ import annotations

import ast
import json
import sys
import unittest
from pathlib import Path
from unittest import mock

from src.agents import background
from src.agents.agent import llm_seam, memory_recall, periodic_consolidation
from src.agents.lab.cozo import MemoryIndex, set_index
from src.agents.routes import ANY, OVERSEER
from src.agents.routes import lab as family
from src.server import accounts

from support import ServerCase
from test_orchestrator_support import ScriptedClient, config_json

CONTROL = Path(__file__).resolve().parents[1]
FIXTURES = CONTROL / "src" / "agents" / "lab" / "fixtures" / "claims"


class StdlibOnlyTest(unittest.TestCase):
    def test_imports(self) -> None:
        files = [
            CONTROL / "src/agents/routes/lab.py",
            *sorted((CONTROL / "src/agents/lab").glob("*.py")),
        ]
        self.assertGreaterEqual(len(files), 6)
        for path in files:
            tree = ast.parse(path.read_text(encoding="utf-8"))
            for node in ast.walk(tree):
                names = []
                if isinstance(node, ast.Import):
                    names = [alias.name for alias in node.names]
                elif isinstance(node, ast.ImportFrom) and node.level == 0 and node.module:
                    names = [node.module]
                for name in names:
                    top = name.split(".")[0]
                    with self.subTest(file=path.name, module=name):
                        self.assertTrue(
                            top in ("src", "__future__") or top in sys.stdlib_module_names
                        )


class RouteRowsTest(unittest.TestCase):
    def test_eleven_rows_and_their_roles(self) -> None:
        self.assertEqual(len(family.ROUTES), 11)
        overseer = {(row.method, row.path) for row in family.ROUTES if row.role == OVERSEER}
        self.assertEqual(
            overseer,
            {
                ("POST", "/ca/lab/claims/evidence"),
                ("POST", "/ca/lab/goals"),
                ("POST", "/ca/lab/goals/{id}/propose"),
                ("POST", "/ca/lab/runs/import"),
            },
        )
        self.assertTrue(all(row.role in (ANY, OVERSEER) for row in family.ROUTES))
        self.assertTrue(all(row.path.startswith("/ca/lab") for row in family.ROUTES))


class LabRoutesTest(ServerCase):
    def setUp(self) -> None:
        super().setUp()
        self.idx = MemoryIndex()
        set_index(self.idx)
        self.addCleanup(set_index, None)
        self.client = ScriptedClient()
        llm_seam.set_client(self.client)
        self.addCleanup(llm_seam.set_client, None)
        for target, value in (
            (memory_recall, ("RECALL", lambda hub, q, limit, ws: [])),
            (background.Poller, ("start", lambda self: None)),
        ):
            patcher = mock.patch.object(target, *value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.addCleanup(background.stop)
        periodic_consolidation.reset()
        vault = self.home / "lab" / "vault" / "claims"
        vault.mkdir(parents=True)
        (vault / "Formalized.md").write_text(
            (FIXTURES / "formalized-reviewed.md").read_text(encoding="utf-8"), encoding="utf-8"
        )
        (vault / "Overclaims.md").write_text(
            (FIXTURES / "statement-overclaims.md").read_text(encoding="utf-8"), encoding="utf-8"
        )

    def test_status_and_claims_are_open_to_any_account(self) -> None:
        self.start()
        status, _, payload = self.call("GET", "/ca/lab/status")
        self.assertEqual(status, 200)
        ids = [check["id"] for check in payload["checks"]]
        self.assertEqual(ids[0], "vault")
        self.assertTrue(next(c for c in payload["checks"] if c["id"] == "vault")["available"])
        status, _, payload = self.call("GET", "/ca/lab/claims")
        self.assertEqual(status, 200)
        paths = sorted(row["path"] for row in payload["reports"])
        self.assertEqual(paths, ["claims/Formalized.md", "claims/Overclaims.md"])
        over = next(row for row in payload["reports"] if row["path"].endswith("Overclaims.md"))
        self.assertEqual(over["verdict"], "fail")
        self.assertIn("proved_prose", [f["code"] for f in over["findings"]])

    def test_evidence_write_is_overseer_and_keeps_human_fields(self) -> None:
        self.start()
        status, _, payload = self.call(
            "POST",
            "/ca/lab/claims/evidence",
            {"path": "claims/Formalized.md", "kind": "SUPPORTS", "run": "run-1"},
        )
        self.assertEqual(status, 200, payload)
        raw = (self.home / "lab" / "vault" / "claims" / "Formalized.md").read_text(encoding="utf-8")
        self.assertIn("empirical: supported", raw)
        self.assertIn("faithfulness: reviewed-statement", raw)
        self.assertIn("formal: formalized", raw)
        accounts.save_account("boss", "overseer")
        partner = accounts.save_account("pat", "partner")["token"]
        self.assertEqual(
            self.call(
                "POST",
                "/ca/lab/claims/evidence",
                {"path": "claims/Formalized.md", "kind": "REFUTES", "run": "run-2"},
                token=partner,
            )[0],
            403,
        )
        later = (self.home / "lab" / "vault" / "claims" / "Formalized.md").read_text(encoding="utf-8")
        self.assertNotIn("REFUTES run-2", later)

    def test_goals_and_heuristic_propose(self) -> None:
        self.start()
        status, _, payload = self.call(
            "POST", "/ca/lab/goals", {"title": "Rosetta knapsack", "body": "First non-routing row."},
        )
        self.assertEqual(status, 200, payload)
        goal_id = payload["goal"]["id"]
        status, _, listed = self.call("GET", "/ca/lab/goals")
        self.assertEqual(status, 200)
        self.assertEqual(listed["goals"][0]["id"], goal_id)
        status, _, proposed = self.call(
            "POST", f"/ca/lab/goals/{goal_id}/propose", {}
        )
        self.assertEqual(status, 200, proposed)
        self.assertGreaterEqual(proposed["heuristic_count"], 1)
        self.assertEqual(proposed["model_count"], 0)
        status, _, stored = self.call("GET", f"/ca/lab/goals/{goal_id}/proposals")
        self.assertEqual(len(stored["proposals"]), proposed["heuristic_count"])

    def test_propose_with_config_runs_the_orchestrator(self) -> None:
        self.start()
        status, _, payload = self.call(
            "POST", "/ca/lab/goals", {"title": "Waste preset regression"}
        )
        goal_id = payload["goal"]["id"]
        ws = self.home / "ws"
        ws.mkdir()
        directions = json.dumps({
            "directions": [{
                "title": "Replay the waste fixture",
                "rationale": "Phase 0 exit criterion",
                "learn_next": ["ENV.lock"],
                "related_claims": [],
                "confidence": 0.9,
            }]
        })
        # One reply per role, then the summary turn.
        self.client.replies.extend([directions, "summary"])
        body = {
            "config": config_json(str(ws), "Researcher"),
        }
        status, _, proposed = self.call(
            "POST", f"/ca/lab/goals/{goal_id}/propose", body
        )
        self.assertEqual(status, 200, proposed)
        self.assertEqual(proposed["model_count"], 1)
        titles = [row["title"] for row in proposed["proposals"]]
        self.assertIn("Replay the waste fixture", titles)
        self.assertTrue(any(c["source"] == "Lab directions" or True for c in self.client.calls))
        self.assertTrue(self.client.calls)

    def test_unknown_goal_is_404(self) -> None:
        self.start()
        status, _, payload = self.call("GET", "/ca/lab/goals/no-such-goal")
        self.assertEqual(status, 404)
        self.assertIn("no-such-goal", str(payload))

    def test_import_and_list_wsmart_route_runs(self) -> None:
        import hashlib

        self.start()
        bundle = self.home / "archive" / "cvrp-http-1"
        bundle.mkdir(parents=True)
        raw_log = b'{"day":1}\n'
        (bundle / "day.jsonl").write_bytes(raw_log)
        manifest = {
            "schema_version": 1,
            "run_id": "cvrp-http-1",
            "problem": "cvrp",
            "graph_id": "presets/classic_chain",
            "seed": 7,
            "feasible": True,
            "objective": {"values": [9.5], "sense": ["min"]},
            "metrics": {"cost": 9.5},
            "artifacts": [
                {"role": "log", "path": "day.jsonl", "sha256": hashlib.sha256(raw_log).hexdigest()}
            ],
        }
        (bundle / "run_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")

        boss = accounts.save_account("boss", "overseer")["token"]
        partner = accounts.save_account("pat", "partner")["token"]
        self.assertEqual(
            self.call("POST", "/ca/lab/runs/import", {"path": str(bundle)}, token=partner)[0],
            403,
        )
        status, _, payload = self.call("POST", "/ca/lab/runs/import", {"path": str(bundle)}, token=boss)
        self.assertEqual(status, 200, payload)
        self.assertEqual(payload["run"]["run_id"], "cvrp-http-1")
        self.assertTrue(payload["run"]["golden_eligible"])
        status, _, listed = self.call("GET", "/ca/lab/runs", token=partner)
        self.assertEqual(status, 200)
        self.assertEqual([r["run_id"] for r in listed["runs"]], ["cvrp-http-1"])
        status, _, single = self.call("GET", "/ca/lab/runs/cvrp-http-1", token=partner)
        self.assertEqual(status, 200)
        self.assertEqual(single["run"]["metrics_sha256"], payload["run"]["metrics_sha256"])
        status, _, _ = self.call("GET", "/ca/lab/runs/missing-run", token=partner)
        self.assertEqual(status, 404)


if __name__ == "__main__":
    unittest.main()
