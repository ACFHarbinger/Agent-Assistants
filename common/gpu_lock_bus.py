"""Agent-bus GPU claim bridging for :mod:`common.gpu_lock`.

When the structured JSONL agent bus (``.agent/bus/events.jsonl``) is active, acquiring a local
CUDA lock emits a ``claim`` event and releasing it emits a matching ``release`` event.
"""

from __future__ import annotations

import contextlib
import json
import os
from collections.abc import Sequence
from pathlib import Path
from typing import Any

from . import gpu_lock_os, paths

BUS_LOG_ENV = "ROGUE_PLAY_BUS_LOG"
BUS_CLAIMS_ENV = "ROGUE_PLAY_BUS_GPU_CLAIMS"
SLOT_COUNT_ENV = "ROGUE_PLAY_GPU_SLOT_COUNT"
DEFAULT_SLOT_COUNT = 7
DEFAULT_LOCAL_SLOTS: tuple[int, ...] = tuple(range(DEFAULT_SLOT_COUNT))
_ALIAS_PATH = Path(__file__).resolve().parents[1] / "control" / "src" / "board" / "client" / "agent_aliases.json"
_ALIASES: dict[str, str] | None = None


def configured_slots(count: int | None = None) -> tuple[int, ...]:
    """Return local slot indices (default ``0..6``), configurable via ``ROGUE_PLAY_GPU_SLOT_COUNT``."""
    raw: int | str | None = count
    if raw is None:
        text = os.environ.get(SLOT_COUNT_ENV, "").strip()
        if not text:
            return DEFAULT_LOCAL_SLOTS
        if not text.isdigit():
            raise ValueError(f"{SLOT_COUNT_ENV} must be a positive integer, got {text!r}")
        n = int(text)
    else:
        if isinstance(raw, bool) or not isinstance(raw, int):
            raise ValueError(f"slot count must be a positive integer, got {raw!r}")
        n = raw
    if n < 1:
        raise ValueError(f"slot count must be >= 1, got {n}")
    return tuple(range(n))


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
    kind = str(record.get("kind") or "").strip()
    default_title = f"GPU {key} lock [{kind}]" if kind else f"GPU {key} lock"
    kind_note = f", kind {kind}" if kind else ""
    try:
        ev = bus_log.make_event(
            sender=_bus_sender(holder),
            ev_type="claim",
            title=purpose or default_title,
            refs={"gpu_slot": [slot]},
            body=f"Acquired GPU {key} lock (pid {record.get('pid')}, cmd {record.get('command')}{kind_note}).",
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


def _normalize_slot_list(slots: Sequence[int] | None) -> tuple[int, ...]:
    if slots is None:
        return configured_slots()
    out: list[int] = []
    for item in slots:
        if isinstance(item, bool) or not isinstance(item, int) or item < 0:
            raise ValueError(f"slot index must be a non-negative integer, got {item!r}")
        if item not in out:
            out.append(item)
    return tuple(sorted(out))


def _bus_claims_by_slot(log_path: Path | None) -> dict[int, dict[str, Any]]:
    resolved = Path(log_path) if log_path is not None else active_bus_log_path()
    if resolved is None or not resolved.is_file():
        return {}
    bus_log = _load_bus_log()
    if bus_log is None:
        return {}
    state = bus_log.analyze_log_file(resolved)
    by_slot: dict[int, dict[str, Any]] = {}
    for claim in state.get("open_claims", []):
        for slot in claim.get("gpu_slot_ids") or []:
            by_slot[int(slot)] = claim
    return by_slot


def _local_slot_record(slot: int) -> tuple[bool, dict[str, Any] | None]:
    gpu_dir = paths.hot_root() / "gpu"
    lock_file = gpu_dir / f"gpu-{slot}.lock"
    if not gpu_lock_os.probe_held(lock_file):
        return False, None
    rec = gpu_lock_os.read_record(Path(f"{lock_file}.holder.json"))
    if rec is not None and gpu_lock_os.alive(rec.get("pid")):
        return True, rec
    return True, None


def bus_slot_states(
    log_path: Path | None = None,
    *,
    slots: Sequence[int] | None = None,
    include_local_locks: bool = True,
) -> list[dict[str, Any]]:
    """Inspect bus claims and local lock holders across all configured slots (default ``0..6``)."""
    base_slots = _normalize_slot_list(slots)
    bus_by_slot = _bus_claims_by_slot(log_path)
    all_slots = base_slots if slots is not None else tuple(sorted(set(base_slots) | set(bus_by_slot)))
    rows: list[dict[str, Any]] = []
    for slot in all_slots:
        bus_claim = bus_by_slot.get(slot)
        local_held, local_rec = _local_slot_record(slot) if include_local_locks else (False, None)
        bus_state = "held" if bus_claim is not None else "free"
        local_state = "held" if local_held else "free"
        state = "held" if (bus_claim is not None or local_held) else "free"
        holder_label = (
            bus_claim.get("agent_label")
            if bus_claim is not None
            else (local_rec.get("holder") if local_rec is not None else None)
        )
        holder = (
            bus_claim.get("agent")
            if bus_claim is not None
            else (str(local_rec["holder"]) if local_rec and local_rec.get("holder") else None)
        )
        rows.append(
            {
                "slot": slot,
                "device": str(slot),
                "state": state,
                "bus_state": bus_state,
                "local_state": local_state,
                "holder": holder,
                "holder_label": holder_label,
                "kind": local_rec.get("kind") if local_rec else None,
                "purpose": local_rec.get("purpose") if local_rec else None,
                "pid": local_rec.get("pid") if local_rec else None,
                "since": (
                    bus_claim.get("ts")
                    if bus_claim is not None
                    else (local_rec.get("started") if local_rec else None)
                ),
                "title": bus_claim.get("title") if bus_claim is not None else None,
                "claim_id": bus_claim.get("id") if bus_claim is not None else None,
            }
        )
    return rows


def bus_report(
    log_path: Path | None = None,
    *,
    slots: Sequence[int] | None = None,
    include_local_locks: bool = True,
) -> dict[str, Any]:
    """Return a structured 7-slot bus and lock report across all configured slots."""
    rows = bus_slot_states(log_path, slots=slots, include_local_locks=include_local_locks)
    return {
        "slot_count": len(rows),
        "slots": rows,
        "held_slots": [row["slot"] for row in rows if row["state"] == "held"],
        "free_slots": [row["slot"] for row in rows if row["state"] == "free"],
    }
