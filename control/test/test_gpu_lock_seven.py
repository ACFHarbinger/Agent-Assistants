"""Synthetic unit tests for 7-slot GPU locking & bus tracking (RP-ISSUES #569)."""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import textwrap
import threading
import unittest
from pathlib import Path
from unittest import mock

from ci.agent import bus_log
from common import gpu_lock, gpu_lock_bus

APP_ROOT = Path(__file__).resolve().parents[2]
TIMEOUT_S = 30
HOLDER_SCRIPT = """
import sys
from common import gpu_lock
slots = sys.argv[1].split(",")
kind = sys.argv[2]
with gpu_lock.acquire(slots, purpose=f"proc-{kind}", holder="worker-p", info={"kind": kind},
                      announce=lambda _m: None):
    print("held", flush=True)
    sys.stdin.readline()
print("released", flush=True)
"""


class SevenSlotLockTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.bus_log = self.tmp / "events.jsonl"
        self.bus_log.touch()
        env = mock.patch.dict(
            os.environ,
            {
                "ROGUE_PLAY_HOT": str(self.tmp / "hot"),
                "ROGUE_PLAY_DATA": str(self.tmp / "data"),
                "ROGUE_PLAY_BUS_LOG": str(self.bus_log),
                "ROGUE_PLAY_BUS_GPU_CLAIMS": "1",
                "ROGUE_PLAY_TEST_NO_REAL_BUS": "1",
                "CUDA_VISIBLE_DEVICES": "",
                "AGENT": "grok",
                "PYTHONPATH": str(APP_ROOT),
            },
        )
        env.start()
        self.addCleanup(env.stop)
        for name in (
            gpu_lock.HELD_ENV,
            gpu_lock.DEVICES_ENV,
            gpu_lock.FD_ENV,
            gpu_lock_bus.SLOT_COUNT_ENV,
        ):
            os.environ.pop(name, None)

    def spawn_holder(self, slots: str, kind: str = "train") -> subprocess.Popen:
        proc = subprocess.Popen(
            [sys.executable, "-c", textwrap.dedent(HOLDER_SCRIPT), slots, kind],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            cwd=self.tmp,
        )
        timer = threading.Timer(TIMEOUT_S, proc.kill)
        timer.start()

        def stop() -> None:
            timer.cancel()
            if proc.poll() is None:
                proc.kill()
            proc.communicate()

        self.addCleanup(stop)
        return proc

    def test_configured_slots_defaults_to_seven_and_validates_env(self) -> None:
        self.assertEqual(gpu_lock.DEFAULT_SLOT_COUNT, 7)
        self.assertEqual(gpu_lock.configured_slots(), (0, 1, 2, 3, 4, 5, 6))
        with mock.patch.dict(os.environ, {gpu_lock_bus.SLOT_COUNT_ENV: "4"}):
            self.assertEqual(gpu_lock.configured_slots(), (0, 1, 2, 3))
        for bad in ("0", "-2", "seven"):
            with mock.patch.dict(os.environ, {gpu_lock_bus.SLOT_COUNT_ENV: bad}), \
                    self.assertRaises(ValueError):
                gpu_lock.configured_slots()

    def test_concurrent_locking_and_exclusion_across_all_seven_slots(self) -> None:
        procs = [self.spawn_holder(str(slot), kind=f"k{slot}") for slot in range(7)]
        for proc in procs:
            assert proc.stdout is not None
            self.assertEqual(proc.stdout.readline().strip(), "held")

        # Every slot 0..6 is locked and refuses concurrent non-waiting acquisition.
        for slot in range(7):
            with self.assertRaises(gpu_lock.LockHeld):
                gpu_lock.acquire(slot, holder="other-agent", wait=False)
        with self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire_first(range(7), holder="other-agent", wait=False)

        report = gpu_lock.bus_report(self.bus_log)
        self.assertEqual(report["slot_count"], 7)
        self.assertEqual(report["held_slots"], list(range(7)))
        self.assertEqual(report["free_slots"], [])

        # Release slots 3 and 5 and confirm acquire_first picks slot 3 first.
        for idx in (3, 5):
            assert procs[idx].stdin is not None
            procs[idx].stdin.write("go\n")
            procs[idx].stdin.flush()
            assert procs[idx].stdout is not None
            self.assertEqual(procs[idx].stdout.readline().strip(), "released")

        with gpu_lock.acquire_first(range(7), holder="grok", purpose="refill", wait=False) as held:
            self.assertEqual(held.devices, ("3",))

        for idx in (0, 1, 2, 4, 6):
            assert procs[idx].stdin is not None
            procs[idx].stdin.write("go\n")
            procs[idx].stdin.flush()
            assert procs[idx].stdout is not None
            self.assertEqual(procs[idx].stdout.readline().strip(), "released")

        after = gpu_lock.bus_report(self.bus_log)
        self.assertEqual(after["held_slots"], [])
        self.assertEqual(after["free_slots"], list(range(7)))

    def test_multi_slot_all_or_none_across_high_slots_and_bus_conflict(self) -> None:
        # Claim slot 5 on the bus by another agent; multi-slot [2, 5, 6] must roll back slot 2.
        bus_log.append_event(
            self.bus_log,
            bus_log.make_event(
                sender="codex",
                ev_type="claim",
                title="codex holds slot 5",
                refs={"gpu_slot": [5]},
                body="Held on bus.",
            ),
        )
        with self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire([2, 5, 6], holder="grok", purpose="multi", wait=False)
        self.assertFalse(any(gpu_lock.is_held(s) for s in (2, 5, 6)))
        report = gpu_lock.bus_report(self.bus_log)
        self.assertEqual(report["held_slots"], [5])
        slot5 = next(r for r in report["slots"] if r["slot"] == 5)
        self.assertEqual((slot5["bus_state"], slot5["local_state"], slot5["holder"]), ("held", "free", "codex"))

    def test_bus_slot_states_surfaces_workload_kind_and_works_without_bus_log(self) -> None:
        with (
            gpu_lock.acquire(1, holder="grok", purpose="bake mesh", info={"kind": "bake3d"}),
            gpu_lock.acquire(6, holder="grok", purpose="turnaround", info={"kind": "turnaround"}),
        ):
            states = {row["slot"]: row for row in gpu_lock_bus.bus_slot_states(self.bus_log)}
            self.assertEqual(set(states), set(range(7)))
            self.assertEqual((states[1]["kind"], states[1]["bus_state"], states[1]["local_state"]),
                             ("bake3d", "held", "held"))
            self.assertEqual((states[6]["kind"], states[6]["bus_state"], states[6]["local_state"]),
                             ("turnaround", "held", "held"))
            self.assertEqual(states[0]["state"], "free")

            # Local-only inspection when bus claims are disabled / log absent.
            missing = self.tmp / "absent.jsonl"
            local_states = {row["slot"]: row for row in gpu_lock_bus.bus_slot_states(missing)}
            self.assertEqual((local_states[1]["bus_state"], local_states[1]["local_state"], local_states[1]["state"]),
                             ("free", "held", "held"))
            self.assertEqual(local_states[1]["kind"], "bake3d")

        # Released cleanly on both bus and local locks.
        final_report = gpu_lock_bus.bus_report(self.bus_log)
        self.assertEqual(final_report["free_slots"], list(range(7)))


if __name__ == "__main__":
    unittest.main()
