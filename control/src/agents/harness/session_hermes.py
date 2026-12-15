"""Hermes session discovery and managed agy process signaling."""

from __future__ import annotations

import math
import os
import signal
import subprocess
import tempfile
import time

from src.agents.harness import hermes_spawn
from src.agents.harness.capture import files
from src.agents.providers import values as v
from src.agents.serde_json import loads
from src.agents.store.text import rust_lines, trim

KILL_GRACE = 0.15
KILL_SETTLE = 0.05
I32_MAX = 2**31 - 1


def parse_hermes_time(raw: str) -> int | None:
    """Epoch seconds, or the first 14 digits of ``YYYYMMDD_HHMMSS_*`` as an ordering key."""
    epoch = v.parse_f64(raw)
    if epoch is not None and math.isfinite(epoch) and epoch > 0.0:
        return v.to_i64(epoch)
    digits = "".join(c for c in raw if "0" <= c <= "9")
    return int(digits[:14]) if len(digits) >= 14 else None


def _export_line(value: object) -> tuple[str, int] | None:
    ident = v.as_str(v.get(value, "id"))
    if ident is None or not trim(ident):
        return None
    last = v.as_str(v.get(value, "last_activity_at"))
    activity = None if last is None else parse_hermes_time(last)
    if activity is None or activity <= 0:
        started = v.as_str(v.get(value, "started_at"))
        activity = None if started is None else parse_hermes_time(started)
    return ident, 0 if activity is None else activity


def latest_session_from_export(stdout: str, workspace: str | None) -> str | None:
    """The newest session of ``workspace`` (by ``cwd``), else the newest overall."""
    best: tuple[str, int] | None = None
    fallback: tuple[str, int] | None = None
    for line in rust_lines(stdout):
        line = trim(line)
        if not line:
            continue
        try:
            value = loads(line)
        except ValueError:
            continue
        entry = _export_line(value)
        if entry is None:
            continue
        cwd = v.as_str(v.get(value, "cwd")) or ""
        if workspace is not None and cwd == files.lossy(workspace):
            if best is None or entry[1] > best[1]:
                best = entry
        elif fallback is None or entry[1] > fallback[1]:
            fallback = entry
    chosen = best or fallback
    return None if chosen is None else chosen[0]


def export_workspace_sessions(workspace: str) -> str | None:
    """``hermes sessions export --format jsonl --cwd <workspace> <file>``, read back. The command
    also prints a summary line, so the file is the answer. None on any failure."""
    handle, out_path = tempfile.mkstemp(prefix="hermes-export-", suffix=".jsonl")
    os.close(handle)
    try:
        done = subprocess.run([hermes_spawn.resolve_hermes_path(), "sessions", "export", "--format", "jsonl",
                               "--cwd", workspace, out_path], stdin=subprocess.DEVNULL,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        if done.returncode != 0:
            return None
        with open(out_path, "rb") as exported:
            return exported.read().decode("utf-8")
    except (OSError, ValueError):
        return None
    finally:
        try:
            os.remove(out_path)
        except OSError:
            pass


def latest_hermes_session_id(workspace: str) -> str | None:
    text = export_workspace_sessions(workspace)
    return None if text is None else latest_session_from_export(text, workspace)


# ---------------------------------------------------------------------------- Gemini kill


def is_pid_running(pid: int) -> bool:
    """``kill -0 <pid>`` succeeds. A pid that is not positive never counts (Rust's ``u32`` zero would
    make ``kill`` signal the whole process group)."""
    if pid <= 0 or pid > I32_MAX:  # a number no pid can be (`kill` fails on it in Rust)
        return False
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


def kill_managed_agy_process(pid: int) -> bool:
    """SIGTERM a running ``agy``, wait 150 ms, SIGKILL if it is still there. False when it was not running."""
    if not is_pid_running(pid):
        return False
    _signal(pid, signal.SIGTERM)
    time.sleep(KILL_GRACE)
    if is_pid_running(pid):
        _signal(pid, signal.SIGKILL)
        time.sleep(KILL_SETTLE)
    return True


def _signal(pid: int, number: int) -> None:
    try:
        os.kill(pid, number)
    except (OSError, OverflowError):
        pass  # Rust ignores the `kill` result too


NAMES = ("kill_managed_agy_process", "latest_hermes_session_id")
