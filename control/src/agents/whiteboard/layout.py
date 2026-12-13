"""Debounced layout autosave. Port of Second-Mind ``frontend/src/whiteboard/layout.ts``.

Snapshots scheduled while a save is pending coalesce; ``flush`` writes the latest
snapshot immediately; ``dispose`` cancels pending work without writing.

The default scheduler uses ``threading.Timer``. Tests inject a clock that they
advance themselves so the suite never sleeps.
"""

from __future__ import annotations

from collections.abc import Callable
from threading import Timer
from typing import Protocol


class LayoutSaver(Protocol):
    def schedule(self, snapshot: object) -> None: ...
    def flush(self) -> None: ...
    def dispose(self) -> None: ...


class _Saver:
    def __init__(self, save: Callable[[object], None], delay_s: float,
                 start_timer: Callable[[float, Callable[[], None]], object],
                 cancel_timer: Callable[[object], None]) -> None:
        self._save = save
        self._delay_s = delay_s
        self._start_timer = start_timer
        self._cancel_timer = cancel_timer
        self._timer: object | None = None
        self._pending: object | None = None

    def _fire(self) -> None:
        self._timer = None
        snapshot = self._pending
        self._pending = None
        if snapshot is not None:
            self._save(snapshot)

    def schedule(self, snapshot: object) -> None:
        self._pending = snapshot
        if self._timer is None:
            self._timer = self._start_timer(self._delay_s, self._fire)

    def flush(self) -> None:
        if self._timer is not None:
            self._cancel_timer(self._timer)
            self._fire()

    def dispose(self) -> None:
        if self._timer is not None:
            self._cancel_timer(self._timer)
        self._timer = None
        self._pending = None


def _thread_start(delay_s: float, callback: Callable[[], None]) -> Timer:
    timer = Timer(delay_s, callback)
    timer.daemon = True
    timer.start()
    return timer


def _thread_cancel(timer: object) -> None:
    if isinstance(timer, Timer):
        timer.cancel()


def create_layout_saver(
    save: Callable[[object], None],
    delay_ms: int = 500,
    *,
    start_timer: Callable[[float, Callable[[], None]], object] | None = None,
    cancel_timer: Callable[[object], None] | None = None,
) -> _Saver:
    """``delay_ms`` matches the TypeScript helper. Tests pass fake timers."""
    return _Saver(
        save,
        delay_ms / 1000.0,
        start_timer or _thread_start,
        cancel_timer or _thread_cancel,
    )
