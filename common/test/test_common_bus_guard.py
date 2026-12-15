"""What counts as a test run, and that a real job keeps claiming its card on the bus.

Child processes use a throwaway host folder, so nothing here can reach a real bus."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from ci.agent import bus_log
from common import gpu_lock, paths

APP = Path(__file__).resolve().parents[2]
ASK = "from common import paths; print(paths.in_test_run())"


class BusGuardTest(unittest.TestCase):
    def setUp(self) -> None:
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.bus = self.root / ".agent" / "bus" / "events.jsonl"
        self.bus.parent.mkdir(parents=True)
        self.bus.touch()
        self.env = {
            key: value for key, value in os.environ.items()
            if key not in (paths.TEST_NO_REAL_BUS_ENV, "PYTEST_CURRENT_TEST", "ROGUE_PLAY_BUS_LOG",
                           "ROGUE_PLAY_BUS", gpu_lock.HELD_ENV, gpu_lock.DEVICES_ENV, gpu_lock.FD_ENV)
        }
        self.env.update(
            PYTHONPATH=str(APP), PYTHONDONTWRITEBYTECODE="1", ROGUE_PLAY_HOST_ROOT=str(self.root),
            ROGUE_PLAY_DATA=str(self.root / "data"), ROGUE_PLAY_HOT=str(self.root / "hot"),
            ROGUE_PLAY_BUS_GPU_CLAIMS="1")

    def child(self, *arguments: str) -> str:
        done = subprocess.run([sys.executable, *arguments], cwd=self.root, env=self.env,
                              capture_output=True, text=True, timeout=60, check=True)
        return done.stdout.strip()

    def test_importing_unittest_is_not_a_test_run(self) -> None:
        self.assertEqual(self.child("-c", "import unittest.mock; " + ASK), "False")

    def test_a_test_runner_and_a_test_file_are_test_runs(self) -> None:
        (self.root / "test_probe.py").write_text(
            f"import unittest\n{ASK}\nclass Probe(unittest.TestCase):\n    def test_nothing(self):\n        pass\n",
            encoding="utf-8")
        self.assertEqual(self.child("-m", "unittest", "test_probe"), "True")
        self.assertEqual(self.child("test_probe.py"), "True")

    def test_a_job_that_imported_unittest_claims_and_releases_its_card(self) -> None:
        self.child("-c", "import unittest.mock\nfrom common import gpu_lock\n"
                         "with gpu_lock.acquire(0, holder='claude', purpose='probe'):\n    pass\n")

        events = [json.loads(line)["type"] for line in self.bus.read_text(encoding="utf-8").splitlines()]
        self.assertEqual(events, ["claim", "release"])

    def test_the_real_bus_is_recognised_without_starting_a_process(self) -> None:
        with mock.patch.object(subprocess, "run", side_effect=AssertionError("a process was started")):
            self.assertTrue(bus_log.is_real_bus_log(paths.real_bus_logs()[0]))
            self.assertFalse(bus_log.is_real_bus_log(self.bus))

    def test_a_refused_release_post_still_frees_every_card(self) -> None:
        real_append = bus_log.append_event

        def refuse_release(log_path, event):
            if event["type"] == "release":
                raise bus_log.RealBusWriteRefusedError("refused")
            return real_append(log_path, event)

        env = {**self.env, "ROGUE_PLAY_BUS_LOG": str(self.bus), paths.TEST_NO_REAL_BUS_ENV: "1"}
        with mock.patch.dict(os.environ, env, clear=True), mock.patch.object(bus_log, "append_event", refuse_release):
            with gpu_lock.acquire([0, 1], holder="claude", purpose="probe"):
                pass
            self.assertFalse(gpu_lock.is_held(0))
            self.assertFalse(gpu_lock.is_held(1))


if __name__ == "__main__":
    unittest.main()
