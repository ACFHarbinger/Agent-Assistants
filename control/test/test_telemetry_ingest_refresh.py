"""Tests for the minute-loop telemetry ingest refresher (CLASSROOM data side).

The loop's start hook is gated on ``common.paths.in_test_run()`` and
``routes.host_is_rogue_play()``; tests patch both to exercise the mechanics
without spawning real ingest subprocesses.
"""

from __future__ import annotations

import threading
import time
import unittest
from unittest.mock import patch

from src.server import telemetry_ingest as ti


def _allowed():
    """Patch both start gates open (test run + Rogue Play host)."""
    return (
        patch("common.paths.in_test_run", return_value=False),
        patch("src.server.routes.host_is_rogue_play", return_value=True),
    )


class TelemetryIngestRefreshTest(unittest.TestCase):
    def tearDown(self) -> None:
        ti.stop()  # safe when nothing runs

    def test_start_noops_in_test_runs(self) -> None:
        # Under unittest, in_test_run() is True: the hook must never spawn anything.
        self.assertFalse(ti.start(run_once=lambda: None))

    def test_start_noops_when_not_a_rogue_play_host(self) -> None:
        test_gate, host_gate = _allowed()
        with test_gate, patch("src.server.routes.host_is_rogue_play", return_value=False):
            self.assertFalse(ti.start(run_once=lambda: None))
        host_gate.stop()

    def test_loop_ticks_immediately_then_on_interval_and_stops(self) -> None:
        calls: list[int] = []
        test_gate, host_gate = _allowed()
        with test_gate, host_gate, patch.object(ti, "INTERVAL_S", 0.05):
            self.assertTrue(ti.start(run_once=lambda: calls.append(1)))
            self.assertFalse(ti.start(run_once=lambda: None))  # second start is a no-op
            time.sleep(0.16)
            ti.stop()
        self.assertGreaterEqual(len(calls), 2)  # immediate first tick + interval ticks
        settled = len(calls)
        time.sleep(0.12)
        self.assertEqual(len(calls), settled)  # no ticks after stop

    def test_runner_failure_does_not_kill_the_loop(self) -> None:
        calls: list[int] = []

        def boom() -> None:
            calls.append(1)
            raise RuntimeError("synthetic tick failure")

        test_gate, host_gate = _allowed()
        with test_gate, host_gate, patch.object(ti, "INTERVAL_S", 0.05):
            self.assertTrue(ti.start(run_once=boom))
            time.sleep(0.16)
            ti.stop()
        self.assertGreaterEqual(len(calls), 2)

    def test_runs_never_overlap(self) -> None:
        lock = threading.Lock()
        state = {"in_flight": 0, "max_in_flight": 0}

        def slow() -> None:
            with lock:
                state["in_flight"] += 1
                state["max_in_flight"] = max(state["max_in_flight"], state["in_flight"])
            time.sleep(0.08)
            with lock:
                state["in_flight"] -= 1

        test_gate, host_gate = _allowed()
        with test_gate, host_gate, patch.object(ti, "INTERVAL_S", 0.02):
            self.assertTrue(ti.start(run_once=slow))
            time.sleep(0.3)
            ti.stop()
        self.assertEqual(state["max_in_flight"], 1)

    def test_stop_is_idempotent(self) -> None:
        ti.stop()
        ti.stop()


if __name__ == "__main__":
    unittest.main()
