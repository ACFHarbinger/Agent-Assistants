"""Minute-loop incremental telemetry ingest while control serves a Rogue Play host.

CLASSROOM data side (bus task ev-3a4d5309bbe1): keeps ``agent_traces.db`` fresh
for the Agent Traces views without anyone running ``just telemetry::ingest`` by
hand. The module registers ``lifecycle`` start/stop hooks at import; the server
runs the starts once bound and the stops on shutdown/close/exit.

The start hook no-ops unless the host repository is Rogue Play
(``routes.host_is_rogue_play()``), so a CA-only server never starts the loop.
Each tick runs the *incremental* ingest as a subprocess in the host root (a full
reparse stays manual - the loop never passes ``--full``). Overlap is impossible
by construction: the loop is sequential, and the host ``ingest()`` itself takes
a non-blocking inter-process flock, so a tick also never overlaps a manual
``just telemetry::ingest`` run - a skipped tick touches nothing.

Module-level imports are stdlib + ``src.agents.lifecycle`` only; host-root and
route lookups happen lazily inside the hooks so importing this module can never
create an import cycle.
"""

from __future__ import annotations

import os
import subprocess
import sys
import threading
import traceback
from collections.abc import Callable
from pathlib import Path

from src.agents import lifecycle

INTERVAL_S = 60.0  # "about once a minute" per the CLASSROOM task
RUN_TIMEOUT_S = 300.0

_lock = threading.Lock()
_stop_event: threading.Event | None = None
_thread: threading.Thread | None = None


def _host_root() -> Path:
    from common.paths import repo_root

    return repo_root()


def _run_once() -> None:
    """One incremental ingest subprocess in the Rogue Play host root."""
    root = _host_root()
    env = dict(os.environ)
    existing = env.get("PYTHONPATH")
    env["PYTHONPATH"] = str(root) + (os.pathsep + existing if existing else "")
    subprocess.run(
        [sys.executable, "-m", "host.src.telemetry.agent_traces.cli", "ingest"],
        cwd=str(root),
        env=env,
        timeout=RUN_TIMEOUT_S,
        check=False,
        capture_output=True,
    )


def _loop(stop: threading.Event, run_once: Callable[[], None]) -> None:
    while not stop.is_set():
        try:
            run_once()
        except Exception:  # noqa: BLE001 - one bad tick must not kill the loop
            traceback.print_exc(file=sys.stderr)
        stop.wait(INTERVAL_S)


def start(run_once: Callable[[], None] | None = None) -> bool:
    """Start the minute loop when hosted by Rogue Play. Returns True if started.

    ``run_once`` is injectable for tests; the default runs the real ingest.
    Calling start twice is a no-op returning False. Never starts from a test
    process (``common.paths.in_test_run()``) - the house guard against real side
    effects in test runs, which matters because repo_root() can resolve to the
    Rogue Play superproject even under the control test suite.
    """
    global _stop_event, _thread
    from common.paths import in_test_run
    from src.server import routes

    with _lock:
        if _thread is not None:
            return False
        if in_test_run():
            return False
        if not routes.host_is_rogue_play():
            return False
        stop = threading.Event()
        thread = threading.Thread(
            target=_loop,
            args=(stop, run_once or _run_once),
            name="telemetry-ingest",
            daemon=True,
        )
        _stop_event, _thread = stop, thread
        thread.start()
        return True


def stop() -> None:
    """Stop the loop; safe to call when nothing runs, and more than once."""
    global _stop_event, _thread
    with _lock:
        thread, stop_event = _thread, _stop_event
        _thread, _stop_event = None, None
    if stop_event is not None:
        stop_event.set()
    if thread is not None:
        thread.join(timeout=5.0)


lifecycle.on_start(start)
lifecycle.on_stop(stop)
