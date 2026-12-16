"""CPU-only tests for ``common.gpu_lock`` holds that are passed to or lent to child processes."""

from __future__ import annotations

import json
import os
import unittest

from common import gpu_lock
from common.test.test_common_gpu_lock import HOLDER, LockCase


class ChildTests(LockCase):
    # Reports, for each device of argv[1], whether the child locked it itself.
    CHILD = """
        import json, os, sys
        from common import gpu_lock
        out = {"cuda": os.environ.get("CUDA_VISIBLE_DEVICES")}
        for device in sys.argv[1].split(","):
            try:
                with gpu_lock.acquire(device, wait=False):
                    record = gpu_lock.read_holder(device)
                    out[device] = "own" if record and record["pid"] == os.getpid() else "parent"
            except gpu_lock.LockHeld:
                out[device] = "busy"
        print(json.dumps(out), flush=True)
    """

    def run_child(self, devices: str, env: dict) -> dict:
        proc = self.spawn(self.CHILD, devices, env=env)
        return json.loads(self.line(proc))

    def test_child_skips_the_parents_device_and_locks_any_other(self):
        with gpu_lock.acquire(0) as held:
            env = held.child_env()
            self.assertEqual((env[gpu_lock.HELD_ENV], env[gpu_lock.DEVICES_ENV]), ("1", "0"))
            self.assertEqual(self.run_child("0,1", env), {"cuda": "0", "0": "parent", "1": "own"})
            self.assertTrue(gpu_lock.is_held(0))

    def test_child_of_a_two_device_hold(self):
        with gpu_lock.acquire([1, 0]) as held:
            env = held.child_env()
            self.assertEqual(env["CUDA_VISIBLE_DEVICES"], "0,1")
            self.assertEqual(self.run_child("0,1", env),
                             {"cuda": "0,1", "0": "parent", "1": "parent"})

    def test_a_remote_hold_hides_the_local_cards(self):
        os.environ["CUDA_VISIBLE_DEVICES"] = "0"
        with gpu_lock.acquire("remote-box") as held:
            env = held.child_env()
            self.assertNotIn("CUDA_VISIBLE_DEVICES", env)
            self.assertEqual(self.run_child("remote-box,0", env),
                             {"cuda": None, "remote-box": "parent", "0": "own"})

    def test_which_devices_a_held_flag_covers(self):
        covered = gpu_lock.inherited_devices
        self.assertEqual(covered({}), frozenset())
        self.assertEqual(covered({"CUDA_VISIBLE_DEVICES": "1"}), frozenset())
        self.assertEqual(covered({gpu_lock.HELD_ENV: "1"}), {"0"})
        self.assertEqual(covered({gpu_lock.HELD_ENV: "1", "CUDA_VISIBLE_DEVICES": "1"}), {"1"})
        self.assertEqual(covered({gpu_lock.HELD_ENV: "1", "CUDA_VISIBLE_DEVICES": ""}), frozenset())
        self.assertEqual(covered({gpu_lock.HELD_ENV: "1", "CUDA_VISIBLE_DEVICES": "1",
                                  gpu_lock.DEVICES_ENV: "0"}), {"0"})

    def test_a_released_hold_gives_no_child_env(self):
        held = gpu_lock.acquire(0)
        held.release()
        with self.assertRaises(RuntimeError):
            held.child_env()
        self.assertEqual(held.filenos(), ())

    def test_child_releases_the_parents_lock_early(self):
        child = """
            import os, sys
            from common import gpu_lock
            wrong = gpu_lock.release_inherited(1)
            right = gpu_lock.release_inherited(0)
            say = lambda *a: print(*a, flush=True)
            say(wrong, right, gpu_lock.HELD_ENV in os.environ)
            sys.stdin.readline()
        """
        gpu_lock.lock_dir().mkdir(parents=True)
        gpu_lock.lock_path(1).touch()
        self.assertFalse(gpu_lock.release_inherited(0), "nothing was inherited")
        held = gpu_lock.acquire(0, purpose="parent")
        proc = self.spawn(child, env=held.child_env(child_may_release=True),
                          pass_fds=held.filenos())
        self.assertEqual(self.line(proc), "False True False")
        self.assertFalse(gpu_lock.is_held(0))
        # Someone else takes it; the parent's late release leaves their record alone.
        other = self.spawn(HOLDER, "0")
        self.assertEqual(self.line(other), "held")
        held.release()
        self.assertTrue(gpu_lock.is_held(0))
        self.assertEqual(gpu_lock.read_holder(0)["pid"], other.pid)

    # Gives device 0 back when told to, then stays until told again.
    BORROWER = """
        import sys
        from common import gpu_lock
        sys.stdin.readline()
        print(gpu_lock.release_inherited(0), flush=True)
        sys.stdin.readline()
    """

    def assert_not_counted_on(self, held: gpu_lock.Hold) -> None:
        for options in ({"wait": False}, {"cancelled": lambda: True}):
            with self.assertRaises(gpu_lock.LockHeld, msg=repr(options)):
                gpu_lock.acquire(0, **options)
        with self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire([1, 0], wait=False)
        self.assertFalse(gpu_lock.is_held(1), "all or none")
        with self.assertRaises(gpu_lock.LockHeld):
            gpu_lock.acquire_first([0], wait=False)
        with gpu_lock.acquire_first([0, 1], wait=False) as other:
            self.assertEqual(other.devices, ("1",))
        for may_release in (False, True):
            with self.assertRaises(RuntimeError, msg=may_release):
                held.child_env(child_may_release=may_release)

    def test_a_lent_lock_is_not_counted_on_before_or_after_the_child_gives_it_back(self):
        held = gpu_lock.acquire(0, purpose="parent")
        env = held.child_env(child_may_release=True)
        proc = self.spawn(self.BORROWER, env=env, pass_fds=held.filenos())
        self.assertTrue(gpu_lock.is_held(0))
        self.assert_not_counted_on(held)  # the child could give it back at any moment
        self.say(proc)
        self.assertEqual(self.line(proc), "True")
        self.assert_not_counted_on(held)
        self.assertFalse(gpu_lock.is_held(0), "asking did not take it back")
        other = self.spawn(HOLDER, "0")
        self.assertEqual(self.line(other), "held")
        self.assert_not_counted_on(held)
        self.say(other)
        self.assertEqual(self.line(other), "released")
        held.release()
        with gpu_lock.acquire(0, wait=False) as again:  # a lock of its own again
            self.assertEqual(self.line(self.spawn(HOLDER, "0")), "waiting")
            self.assertEqual(gpu_lock.read_holder(0)["pid"], os.getpid())
            self.assertEqual(again.child_env()[gpu_lock.HELD_ENV], "1")

    def test_every_candidate_lent_does_not_wait(self):
        with gpu_lock.acquire(0) as first, gpu_lock.acquire(1) as second:
            first.child_env(child_may_release=True)
            second.child_env(child_may_release=True)
            with self.assertRaises(gpu_lock.LockHeld):
                gpu_lock.acquire_first([0, 1], cancelled=lambda: True)

    def test_only_a_lock_nothing_else_rests_on_can_be_lent(self):
        with gpu_lock.acquire(0) as outer:
            with gpu_lock.acquire(0) as inner:
                for held in (inner, outer):
                    with self.assertRaises(ValueError):
                        held.child_env(child_may_release=True)
                # a refusal lends nothing
                gpu_lock.acquire(0, wait=False).release()
            outer.child_env(child_may_release=True)  # the only hold left
        with gpu_lock.acquire(0) as held:
            held.child_env()  # that child may still be running
            with self.assertRaises(ValueError):
                held.child_env(child_may_release=True)
            held.child_env()
        with gpu_lock.acquire([0, 1]) as both, self.assertRaises(ValueError):
            both.child_env(child_may_release=True)

    def test_a_child_cannot_give_the_lock_back_while_it_is_still_using_it(self):
        child = """
            import threading
            from common import gpu_lock
            with gpu_lock.acquire(0):
                inside = gpu_lock.release_inherited(0)
            started, done = threading.Event(), threading.Event()
            def work():
                with gpu_lock.acquire(0):
                    started.set()
                    done.wait()
            worker = threading.Thread(target=work)
            worker.start()
            started.wait()
            beside = gpu_lock.release_inherited(0)
            print(inside, beside, gpu_lock.is_held(0), flush=True)
            done.set()
            worker.join()
            try:  # a failed acquire must not keep counting on the parent's lock
                gpu_lock.acquire([0, 1], wait=False)
            except gpu_lock.LockHeld:
                pass
            print(gpu_lock.release_inherited(0), gpu_lock.is_held(0), flush=True)
        """
        other = self.spawn(HOLDER, "1")
        self.assertEqual(self.line(other), "held")
        with gpu_lock.acquire(0) as held:
            env = held.child_env(child_may_release=True)
            proc = self.spawn(child, env=env, pass_fds=held.filenos())
            self.assertEqual(self.line(proc), "False False True")
            self.assertEqual(self.line(proc), "True False")

    def test_an_inherited_descriptor_keeps_the_lock_after_the_parent_is_gone(self):
        parent = """
            import subprocess, sys
            from common import gpu_lock
            held = gpu_lock.acquire(0)
            subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.readline()"],
                             pass_fds=held.filenos(), env=held.child_env())
            print("started", flush=True)
            import os
            os._exit(0)
        """
        proc = self.spawn(parent)  # the grandchild shares this stdin
        self.assertEqual(self.line(proc), "started")
        proc.wait()
        self.assertTrue(gpu_lock.is_held(0))
        self.say(proc)
        self.assertEqual(proc.stdout.read(), "")  # closed once the grandchild ends
        gpu_lock.acquire(0).release()


if __name__ == "__main__":
    unittest.main()
