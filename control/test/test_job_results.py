"""Job result/error capture: store migration, list summaries and supervisor output draining."""

import json
import os
import sqlite3
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path
from unittest.mock import patch

from src.server import serve
from src.server.accounts import bootstrap_overseer
from src.supervise.store import JobStore
from src.supervise.supervisor import Supervisor


class _NullBroker:
    def call(self, operation, **args):
        return {}

    def close(self):
        pass


class StoreMigrationTests(unittest.TestCase):
    def test_old_database_gains_columns(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "jobs.sqlite3"
            db = sqlite3.connect(path)
            db.executescript("""
                CREATE TABLE jobs (
                    id TEXT PRIMARY KEY, kind TEXT NOT NULL, payload TEXT NOT NULL,
                    state TEXT NOT NULL, priority INTEGER NOT NULL, created TEXT NOT NULL,
                    started TEXT, finished TEXT, error TEXT, gpu_request TEXT, gpu_lease TEXT,
                    suspect INTEGER NOT NULL DEFAULT 0);
                INSERT INTO jobs (id, kind, payload, state, priority, created)
                VALUES ('old', 'stitch', '{}', 'succeeded', 0, 'x');
            """)
            db.commit()
            db.close()
            store = JobStore(path)
            row = store.get("old")
            self.assertIsNone(row["result"])
            self.assertIsNone(row["progress"])
            store.update("old", result={"output_path": "/x.png"}, progress=0.5, status_text="half")
            row = store.get("old")
            self.assertEqual(row["result"], {"output_path": "/x.png"})
            self.assertEqual((row["progress"], row["status_text"]), (0.5, "half"))


class ListSummaryTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        env = patch.dict(os.environ, {"ROGUE_PLAY_DATA": self.tmp.name,
                                     "ROGUE_PLAY_HOT": str(Path(self.tmp.name) / "hot")})
        env.start()
        self.addCleanup(env.stop)
        self.store = JobStore()
        self.result = {
            "output_path": "/synthetic/out",
            "videos": [{"state": "resumed"}],
            "frames": ["/synthetic/out/1.png", "/synthetic/out/2.png", "/synthetic/out/3.png"],
            "catalog_rows": [{"id": 1}, {"id": 2}, {"id": 3}],
        }
        self.done = self.store.create("extract", {"out": "/synthetic/out"}, 0, None)["id"]
        self.store.update(self.done, state="succeeded", finished="t1", result=self.result)
        self.waiting = self.store.create("stitch", {}, 0, None)["id"]

    def summaries(self):
        return {row["id"]: row for row in self.store.list_summaries()}

    def test_per_frame_lists_are_left_out_and_counted(self):
        self.assertEqual(
            self.summaries()[self.done]["result"],
            {"output_path": "/synthetic/out", "videos": [{"state": "resumed"}], "count": 3},
        )

    def test_everything_but_the_result_matches_the_full_list(self):
        full = self.store.list(newest_first=True)
        short = self.store.list_summaries()

        def without(rows):
            return [{k: v for k, v in row.items() if k != "result"} for row in rows]

        self.assertEqual(without(short), without(full))
        self.assertEqual([row.keys() for row in short], [row.keys() for row in full])

    def test_the_full_list_and_the_single_job_keep_their_frames(self):
        self.store.list_summaries()
        self.assertEqual(self.store.get(self.done)["result"], self.result)
        full = {row["id"]: row for row in self.store.list(newest_first=True)}
        self.assertEqual(full[self.done]["result"], self.result)

    def test_an_unfinished_job_has_no_result(self):
        self.assertIsNone(self.summaries()[self.waiting]["result"])

    def test_a_result_is_parsed_once(self):
        self.store.list_summaries()
        with patch("src.supervise.store.summarise_result") as summarise:
            self.store.list_summaries()
        summarise.assert_not_called()

    def test_a_job_that_finishes_between_polls_shows_up(self):
        self.store.list_summaries()
        self.store.update(self.waiting, state="succeeded", finished="t2",
                          result={"output_path": "/synthetic/pan.png"})
        self.assertEqual(self.summaries()[self.waiting]["result"], {"output_path": "/synthetic/pan.png"})

    def test_a_new_finish_time_replaces_the_cached_summary(self):
        self.store.list_summaries()
        self.store.update(self.done, finished="t3", result={"output_path": "/synthetic/again"})
        self.assertEqual(self.summaries()[self.done]["result"], {"output_path": "/synthetic/again"})

    def test_a_result_that_is_not_json_reads_as_none(self):
        with self.store.connect() as db:
            db.execute("UPDATE jobs SET result='{broken' WHERE id=?", (self.done,))
        self.assertIsNone(self.summaries()[self.done]["result"])

    def test_the_route_summarises_only_when_asked(self):
        token = bootstrap_overseer("overseer")
        supervisor = Supervisor(self.store, cpu_job_cap=1, broker=_NullBroker())
        self.addCleanup(supervisor.close)
        server = serve(port=0, supervisor=supervisor)
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)

        def result_of(path):
            request = urllib.request.Request(f"http://127.0.0.1:{server.server_port}{path}",
                                             headers={"Authorization": "Bearer " + token})
            with urllib.request.urlopen(request) as response:
                body = json.load(response)
            (row,) = [row for row in body.get("jobs", [body]) if row["id"] == self.done]
            return row["result"]

        self.assertEqual(result_of("/jobs/pipeline"), self.result)
        self.assertEqual(result_of("/jobs/pipeline?summary=0"), self.result)
        self.assertEqual(result_of("/jobs/pipeline/" + self.done), self.result)
        self.assertNotIn("frames", result_of("/jobs/pipeline?summary=1"))
        self.assertNotIn("catalog_rows", result_of("/jobs/pipeline?limit=50&summary=1"))

        def jobs_of(path):
            request = urllib.request.Request(f"http://127.0.0.1:{server.server_port}{path}",
                                             headers={"Authorization": "Bearer " + token})
            try:
                with urllib.request.urlopen(request) as response:
                    return response.status, json.load(response)
            except urllib.error.HTTPError as exc:
                with exc:
                    return exc.code, json.load(exc)

        for _ in range(3):
            self.store.create("stitch", {}, 0, None)
        status, body = jobs_of("/jobs/pipeline?summary=1&limit=1")
        self.assertEqual(status, 200)
        self.assertEqual(len(body["jobs"]), 1)
        status, body = jobs_of("/jobs/pipeline?summary=1")
        self.assertEqual(status, 200)
        self.assertGreaterEqual(len(body["jobs"]), 2)
        self.assertLessEqual(len(body["jobs"]), 200)
        for bad in ("nope", "0", "-1", "201", "1.5"):
            status, err = jobs_of("/jobs/pipeline?summary=1&limit=" + bad)
            self.assertEqual(status, 400, bad)
            self.assertIn("limit must be an integer from 1 to 200", err["error"])


class SupervisorCaptureTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        env = patch.dict(os.environ, {"ROGUE_PLAY_DATA": self.tmp.name,
                                     "ROGUE_PLAY_HOT": str(Path(self.tmp.name) / "hot")})
        env.start()
        self.addCleanup(env.stop)
        self.script = ""
        self.supervisor = Supervisor(JobStore(), cpu_job_cap=1, broker=_NullBroker(),
                                     worker_factory=self.spawn, cancel_grace=0.05)
        self.addCleanup(self.supervisor.close)

    def spawn(self, row, env):
        return subprocess.Popen([sys.executable, "-c", self.script], env=env,
                                start_new_session=True, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def run_job(self):
        job = self.supervisor.enqueue("stitch", {})
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            self.supervisor.tick()
            row = self.supervisor.store.get(job["id"])
            if row["state"] in {"succeeded", "failed"}:
                return row
            time.sleep(0.01)
        self.fail("job did not finish")

    def test_result_line_stored(self):
        self.script = (
            "import sys\n"
            "sys.stdout.write('x' * 300000 + '\\n')\n"  # flood: must not deadlock
            "sys.stderr.write('e' * 300000)\n"
            "print('{\"progress\": 0.5, \"status\": \"half\"}', flush=True)\n"
            "print('{\"id\": \"j\", \"ok\": true, \"result\": {\"output_path\": \"/tmp/o.png\"}}')\n"
            "print('')\n"
        )
        row = self.run_job()
        self.assertEqual(row["state"], "succeeded")
        self.assertEqual(row["result"], {"output_path": "/tmp/o.png"})
        self.assertIsNone(row["error"])

    def test_failure_stores_stderr_tail(self):
        self.script = "import sys; sys.stderr.write('boom: bad input\\n'); sys.exit(3)"
        row = self.run_job()
        self.assertEqual(row["state"], "failed")
        self.assertEqual(row["error"], "boom: bad input")
        self.assertIsNone(row["result"])

    def test_failure_prefers_json_error(self):
        self.script = "import sys; print('{\"error\": \"no such file\"}'); sys.exit(1)"
        row = self.run_job()
        self.assertEqual(row["error"], "no such file")

    def test_failure_without_output_keeps_generic_error(self):
        self.script = "import sys; sys.exit(2)"
        row = self.run_job()
        self.assertEqual(row["error"], "worker exited with status 2")


if __name__ == "__main__":
    unittest.main()
