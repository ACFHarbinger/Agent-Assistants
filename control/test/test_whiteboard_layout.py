"""Port of Second-Mind ``frontend/src/whiteboard/layout.test.ts``."""

from __future__ import annotations

import unittest

from src.agents.whiteboard.layout import create_layout_saver


class FakeTimers:
    def __init__(self) -> None:
        self._next = 1
        self._pending: dict[int, callable] = {}

    def start(self, _delay_s: float, callback: callable) -> int:
        handle = self._next
        self._next += 1
        self._pending[handle] = callback
        return handle

    def cancel(self, handle: object) -> None:
        self._pending.pop(handle, None)  # type: ignore[arg-type]

    def fire_all(self) -> None:
        for handle in list(self._pending):
            callback = self._pending.pop(handle)
            callback()


class LayoutSaverTest(unittest.TestCase):
    def setUp(self) -> None:
        self.clock = FakeTimers()

    def _saver(self, save):
        return create_layout_saver(
            save, 600, start_timer=self.clock.start, cancel_timer=self.clock.cancel)

    def test_coalesces_scheduled_snapshots_into_one_save(self) -> None:
        saved: list[object] = []
        saver = self._saver(saved.append)
        saver.schedule({"n": 1})
        saver.schedule({"n": 2})
        saver.schedule({"n": 3})
        self.clock.fire_all()
        self.assertEqual(saved, [{"n": 3}])
        saver.dispose()

    def test_flushes_the_pending_snapshot_immediately(self) -> None:
        saved: list[object] = []
        saver = self._saver(saved.append)
        saver.schedule({"n": 1})
        saver.flush()
        self.assertEqual(saved, [{"n": 1}])
        self.clock.fire_all()
        self.assertEqual(len(saved), 1)
        saver.dispose()

    def test_dispose_cancels_the_pending_save(self) -> None:
        saved: list[object] = []
        saver = self._saver(saved.append)
        saver.schedule({"n": 1})
        saver.dispose()
        self.clock.fire_all()
        self.assertEqual(saved, [])

    def test_does_not_save_when_nothing_was_scheduled(self) -> None:
        saved: list[object] = []
        saver = self._saver(saved.append)
        saver.flush()
        self.assertEqual(saved, [])
        saver.dispose()


if __name__ == "__main__":
    unittest.main()
