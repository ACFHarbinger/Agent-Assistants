"""Low-level OS, flock, and holder-record helpers for :mod:`common.gpu_lock`."""

from __future__ import annotations

import fcntl
import json
import os
import sys
import time
from collections.abc import Callable, Mapping
from pathlib import Path
from typing import IO, Any

Info = Mapping[str, Any] | Callable[[str], Mapping[str, Any]] | None


def alive(pid: Any) -> bool:
    try:
        number = int(pid)
        if number <= 0:
            return False
        os.kill(number, 0)
    except (ProcessLookupError, ValueError, TypeError, OverflowError):
        return False
    except OSError:  # it exists but belongs to someone else
        return True
    return True


def read_record(path: Path) -> dict[str, Any] | None:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) else None


def flock_now(handle: IO[str]) -> bool:
    try:
        fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        return False
    return True


def probe_held(path: Path) -> bool:
    """Whether anyone holds ``path``'s flock now. Creates nothing."""
    try:
        fd = os.open(path, os.O_RDONLY)
    except FileNotFoundError:
        return False
    try:
        # Shared, so that two readers do not take each other for a holder.
        fcntl.flock(fd, fcntl.LOCK_SH | fcntl.LOCK_NB)
    except BlockingIOError:
        return True
    finally:
        os.close(fd)  # closing releases the probe
    return False


def describe_holder(who: dict[str, Any] | None) -> str:
    if who:
        return f" (held by {who.get('holder')}, pid {who.get('pid')}: {who.get('purpose')})"
    return (" (no holder record: a bare flock. If your own `flock` wrapper around this command"
            " holds it, the wait never ends: drop the wrapper)")


def check_cancelled(cancelled: Callable[[], bool] | None, cancel_cls: type[Exception]) -> None:
    if cancelled is not None and cancelled():
        raise cancel_cls("cancelled while waiting for a GPU lock")


def lock_file(
    path: Path,
    key: str,
    *,
    wait: bool,
    cancelled: Callable[[], bool] | None,
    poll: float,
    announce: Callable[[str], None],
    read_holder_fn: Callable[[str], dict[str, Any] | None],
    cancel_cls: type[Exception],
    held_cls: type[Exception],
) -> IO[str]:
    path.parent.mkdir(parents=True, exist_ok=True)
    handle = open(path, "a+")  # noqa: SIM115 — kept open for as long as the lock is held
    try:
        check_cancelled(cancelled, cancel_cls)
        if flock_now(handle):
            return handle
        if not wait:
            raise held_cls(f"GPU {key} is locked{describe_holder(read_holder_fn(key))}: {path}")
        announce(f"waiting for GPU {key}{describe_holder(read_holder_fn(key))}...")
        if cancelled is None:
            # Queue in the kernel: a poller would lose to blocked waiters at every hand-over.
            fcntl.flock(handle, fcntl.LOCK_EX)
            return handle
        while True:
            time.sleep(poll)
            check_cancelled(cancelled, cancel_cls)
            if flock_now(handle):
                return handle
    except BaseException:
        handle.close()
        raise


def build_record(key: str, purpose: str, holder: str | None, info: Info) -> dict[str, Any]:
    extra = info(key) if callable(info) else info
    name = holder or os.environ.get("AGENT") or os.environ.get("ROGUE_PLAY_AGENT")
    record = {
        "cuda": key if key.isdigit() else None,
        "holder": name or "unknown",
        "started": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "purpose": purpose,
        "command": Path(sys.argv[0]).name if sys.argv and sys.argv[0] else "python",
        **(extra or {}),
        "pid": os.getpid(),
    }
    return json.loads(json.dumps(record))  # as it will read back from the file
