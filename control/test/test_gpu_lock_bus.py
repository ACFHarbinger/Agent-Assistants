"""GPU lock bus bridging: fail closed, alias adopt, temp jsonl only."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from ci.agent import bus_log
from common import gpu_lock


class GpuLockBusFailClosedTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.log = self.tmp / "events.jsonl"
        self.log.touch()
        env = mock.patch.dict(os.environ, {
            "ROGUE_PLAY_HOT": str(self.tmp / "hot"),
            "ROGUE_PLAY_DATA": str(self.tmp / "data"),
            "ROGUE_PLAY_BUS_LOG": str(self.log),
            "ROGUE_PLAY_BUS_GPU_CLAIMS": "1",
            "ROGUE_PLAY_TEST_NO_REAL_BUS": "1",
            "CUDA_VISIBLE_DEVICES": "",
        })
        env.start()
        self.addCleanup(env.stop)

    def test_unreadable_bus_log_does_not_skip_conflict_checks(self) -> None:
        with mock.patch.object(bus_log, "analyze_log_file", side_effect=bus_log.BusLogError("corrupt")), \
                self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire(0, purpose="read fail", holder="gemini-3", wait=False)
        self.assertFalse(gpu_lock.is_held(0))

    def test_unrecorded_claim_releases_the_flock(self) -> None:
        with mock.patch.object(bus_log, "append_event", side_effect=OSError("disk full")), \
                self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire(0, purpose="write fail", holder="gemini-3", wait=False)
        self.assertFalse(gpu_lock.is_held(0))
        self.assertEqual(self.log.read_text(encoding="utf-8"), "")

    def test_alias_holder_adopts_the_same_canonical_claim(self) -> None:
        manual = bus_log.make_event(
            sender="gemini-3",
            ev_type="claim",
            title="manual GPU 0 lane",
            refs={"gpu_slot": [0]},
            body="Manual claim before running script.",
        )
        bus_log.append_event(self.log, manual)
        with gpu_lock.acquire(0, purpose="inner render", holder="gemini-c"):
            during = bus_log.analyze_log_file(self.log)
            self.assertEqual(len(during["open_claims"]), 1)
        after = bus_log.analyze_log_file(self.log)
        self.assertEqual(len(after["open_claims"]), 1)
        self.assertEqual(after["open_claims"][0]["id"], manual["id"])

    def test_other_agent_claim_still_blocks(self) -> None:
        other = bus_log.make_event(
            sender="codex",
            ev_type="claim",
            title="codex owns GPU 0",
            refs={"gpu_slot": [0]},
            body="Holding GPU 0.",
        )
        bus_log.append_event(self.log, other)
        with self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire(0, purpose="conflict", holder="gemini-3", wait=False)
        self.assertFalse(gpu_lock.is_held(0))
