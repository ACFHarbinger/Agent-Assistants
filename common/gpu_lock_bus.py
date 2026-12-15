"""Agent-bus GPU claim bridging for :mod:`common.gpu_lock`.

When the structured JSONL agent bus (``.agent/bus/events.jsonl``) is active, acquiring a local
CUDA lock emits a ``claim`` event and releasing it emits a matching ``release`` event.
"""

from __future__ import annotations

import contextlib
import os
from pathlib import Path
from typing import Any

from . import paths

BUS_LOG_ENV = "ROGUE_PLAY_BUS_LOG"
BUS_CLAIMS_ENV = "ROGUE_PLAY_BUS_GPU_CLAIMS"


def default_bus_log() -> Path | None:
    """The bus log of the main checkout, found without running anything.

    A lock must not start a process: tests stand in for ``subprocess.run`` and would see the
    call. In a linked worktree ``.git`` is a file naming ``<main>/.git/worktrees/<name>``.
    """
    try:
        root = paths.repo_root()
        marker = root / ".git"
        if marker.is_file():
            line = marker.read_text(encoding="utf-8").strip()
            if line.startswith("gitdir:"):
                gitdir = Path(line.removeprefix("gitdir:").strip())
                if gitdir.parent.name == "worktrees":
                    root = gitdir.parent.parent.parent
        return root / ".agent" / "bus" / "events.jsonl"
    except (OSError, ValueError):
        return None


def active_bus_log_path() -> Path | None:
    """Return the active JSONL bus log path for GPU claim bridging, or ``None``."""
    if os.environ.get(BUS_CLAIMS_ENV, "").strip() == "0":
        return None
    raw = os.environ.get(BUS_LOG_ENV, "").strip()
    if raw:
        return Path(raw).expanduser()
    if paths.in_test_run():
        return None
    candidate = default_bus_log()
    return candidate if candidate is not None and candidate.is_file() else None


def _load_bus_log() -> Any | None:
    try:
        from ci.agent import bus_log
    except ImportError:
        return None
    return bus_log


def claim_gpu(key: str, record: dict[str, Any], *, conflict_cls: type[Exception]) -> str | None:
    """Emit a GPU claim event to ``events.jsonl`` if the app-backed bus is active.

    If the same agent already holds an open bus claim on this slot, adopt it
    (return ``None`` so unlock does not release the caller's wider claim).
    If a different agent holds an open bus claim on this slot, raise ``conflict_cls``.
    """
    if not key.isdigit():
        return None
    log_path = active_bus_log_path()
    if log_path is None:
        return None
    bus_log = _load_bus_log()
    if bus_log is None:
        return None
    slot = int(key)
    holder = str(record.get("holder") or "unknown")
    holder_key = bus_log.canonical_agent(holder)
    if log_path.is_file():
        try:
            state = bus_log.analyze_log_file(log_path)
        except (OSError, ValueError, bus_log.BusLogError):
            state = None
        if isinstance(state, dict):
            for claim in state.get("open_claims", []):
                if slot not in (claim.get("gpu_slot_ids") or []):
                    continue
                if bus_log.canonical_agent(str(claim.get("agent") or "")) == holder_key:
                    return None
                other = claim.get("agent_label") or claim.get("agent") or "another agent"
                raise conflict_cls(
                    f"GPU {key} is claimed on the agent bus by {other} ({claim.get('id', '?')})"
                )
    purpose = str(record.get("purpose") or "").strip()
    ev = bus_log.make_event(
        sender=holder,
        ev_type="claim",
        title=purpose or f"GPU {key} lock",
        refs={"gpu_slot": [slot]},
        body=f"Acquired GPU {key} lock (pid {record.get('pid')}, cmd {record.get('command')}).",
    )
    try:
        saved = bus_log.append_event(log_path, ev)
    except bus_log.RealBusWriteRefusedError:
        raise
    except bus_log.ClaimConflictError as exc:
        raise conflict_cls(f"GPU {key} is claimed on the agent bus: {exc}") from exc
    except (OSError, ValueError, bus_log.BusLogError):
        return None
    return str(saved["id"])


def release_gpu(key: str, record: dict[str, Any], claim_id: str | None) -> None:
    """Emit a matching GPU release event for a bus claim created by :func:`claim_gpu`."""
    if not claim_id or not key.isdigit():
        return
    log_path = active_bus_log_path()
    if log_path is None:
        return
    bus_log = _load_bus_log()
    if bus_log is None:
        return
    holder = str(record.get("holder") or "unknown")
    # Never raises: the lock is already free, and the caller still has other devices to give back.
    with contextlib.suppress(OSError, ValueError, bus_log.BusLogError):
        ev = bus_log.make_event(
            sender=holder,
            ev_type="release",
            title=f"Release GPU {key} lock",
            reply_to=claim_id,
            refs={"gpu_slot": [int(key)]},
            body=f"Released GPU {key} lock (pid {record.get('pid')}).",
        )
        bus_log.append_event(log_path, ev)
