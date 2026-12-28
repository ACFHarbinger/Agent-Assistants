"""Agent-bus GPU claim bridging for :mod:`common.gpu_lock`.

When the structured JSONL agent bus (``.agent/bus/events.jsonl``) is active, acquiring a local
CUDA lock emits a ``claim`` event and releasing it emits a matching ``release`` event.
"""

from __future__ import annotations

import contextlib
import json
import os
from pathlib import Path
from typing import Any

from . import paths

BUS_LOG_ENV = "ROGUE_PLAY_BUS_LOG"
BUS_CLAIMS_ENV = "ROGUE_PLAY_BUS_GPU_CLAIMS"
_ALIAS_PATH = Path(__file__).resolve().parents[1] / "control" / "src" / "board" / "client" / "agent_aliases.json"
_ALIASES: dict[str, str] | None = None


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


def _aliases() -> dict[str, str]:
    global _ALIASES
    if _ALIASES is None:
        try:
            raw = json.loads(_ALIAS_PATH.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            raw = {}
        _ALIASES = {str(key).lower(): str(value) for key, value in raw.items()} if isinstance(raw, dict) else {}
    return _ALIASES


def _canonical_agent(name: str, bus_log: Any) -> str:
    """Map a holder or claim through the board alias table, then the bus canonical form."""
    text = " ".join(str(name or "unknown").strip().split()) or "unknown"
    mapped = _aliases().get(text.lower(), text)
    return bus_log.canonical_agent(mapped)


def _bus_sender(holder: str) -> str:
    """A bus ``from`` handle: keep a valid holder, otherwise a slug of the alias."""
    text = str(holder or "unknown").strip() or "unknown"
    if text.replace(".", "").replace("_", "").replace("-", "").isalnum() and text[0].isalnum():
        return text[:32]
    mapped = _aliases().get(" ".join(text.split()).lower(), text)
    slug = "".join(ch for ch in mapped if ch.isalnum() or ch in "._-") or "unknown"
    if not slug[0].isalnum():
        slug = "a" + slug
    return slug[:32]


def claim_gpu(key: str, record: dict[str, Any], *, conflict_cls: type[Exception]) -> str | None:
    """Emit a GPU claim event to ``events.jsonl`` if the app-backed bus is active.

    If the same agent already holds an open bus claim on this slot, adopt it
    (return ``None`` so unlock does not release the caller's wider claim).
    If a different agent holds an open bus claim on this slot, raise ``conflict_cls``.
    If the bus is active and the claim cannot be read or recorded, raise rather than
    treating the slot as free.
    """
    if not key.isdigit():
        return None
    log_path = active_bus_log_path()
    if log_path is None:
        return None
    bus_log = _load_bus_log()
    if bus_log is None:
        raise conflict_cls(f"GPU {key} bus is active but the bus log module is unavailable")
    slot = int(key)
    holder = str(record.get("holder") or "unknown")
    holder_key = _canonical_agent(holder, bus_log)
    if log_path.is_file():
        try:
            state = bus_log.analyze_log_file(log_path)
        except (OSError, ValueError, bus_log.BusLogError) as exc:
            raise conflict_cls(f"GPU {key} bus log could not be read: {exc}") from exc
        if not isinstance(state, dict):
            raise conflict_cls(f"GPU {key} bus log could not be read")
        for claim in state.get("open_claims", []):
            if slot not in (claim.get("gpu_slot_ids") or []):
                continue
            claim_name = str(claim.get("agent_label") or claim.get("agent") or "")
            if _canonical_agent(claim_name, bus_log) == holder_key:
                return None
            other = claim.get("agent_label") or claim.get("agent") or "another agent"
            raise conflict_cls(
                f"GPU {key} is claimed on the agent bus by {other} ({claim.get('id', '?')})"
            )
    purpose = str(record.get("purpose") or "").strip()
    try:
        ev = bus_log.make_event(
            sender=_bus_sender(holder),
            ev_type="claim",
            title=purpose or f"GPU {key} lock",
            refs={"gpu_slot": [slot]},
            body=f"Acquired GPU {key} lock (pid {record.get('pid')}, cmd {record.get('command')}).",
        )
        saved = bus_log.append_event(log_path, ev)
    except bus_log.RealBusWriteRefusedError:
        raise
    except bus_log.ClaimConflictError as exc:
        raise conflict_cls(f"GPU {key} is claimed on the agent bus: {exc}") from exc
    except (OSError, ValueError, bus_log.BusLogError) as exc:
        raise conflict_cls(f"GPU {key} bus claim could not be recorded: {exc}") from exc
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
            sender=_bus_sender(holder),
            ev_type="release",
            title=f"Release GPU {key} lock",
            reply_to=claim_id,
            refs={"gpu_slot": [int(key)]},
            body=f"Released GPU {key} lock (pid {record.get('pid')}).",
        )
        bus_log.append_event(log_path, ev)
