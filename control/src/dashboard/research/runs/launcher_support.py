"""Payload validation, slot formatting, and process termination helpers for RunLauncher."""

from __future__ import annotations

import json
import os
import signal
import subprocess
import threading

from src.shared.errors import JobError

from .paths import _AGENT, _EXP_NAME, _SHOT, DEFAULT_BASE, _load_json, run_dir


def _slot_view(slot: dict) -> dict:
    return {"index": slot.get("index"), "url": slot.get("url"), "cuda": slot.get("cuda")}


def _pool_env(pool: list[dict]) -> str:
    """The pool as ``ROGUE_PLAY_GPU_POOL`` for a child, so that it reads the same devices."""
    if any(x.get("remote") for x in pool):  # only the JSON form keeps a remote slot remote
        keys = ("url", "cuda", "remote", "name", "host", "ready_path")
        return json.dumps([{k: x.get(k) for k in keys} for x in pool])
    return ",".join(f"{x['url']}={x['device']}" for x in pool)


def validate_run_payload(payload: dict) -> dict:
    """Validate and normalize a single research-run or benchmark launch payload."""
    if payload.get("kind") == "benchmark":
        from src.dashboard.bench import launch as bench_launch
        return bench_launch.validate(payload)
    name = payload.get("name")
    if not isinstance(name, str) or not _EXP_NAME.fullmatch(name):
        raise JobError("name must be letters, digits, _ . - (up to 80)", 400)
    agent = payload.get("agent") or "claude"
    if not isinstance(agent, str) or not _AGENT.fullmatch(agent):
        raise JobError("agent must be lowercase letters, digits or _", 400)
    base = payload.get("base") or DEFAULT_BASE
    base_dir = run_dir(base if isinstance(base, str) else "")
    cfg = None
    for cfg_name in ("baseline_config.json", "config.json"):
        if (base_dir / cfg_name).is_file():
            cfg = _load_json(base_dir / cfg_name)
            break
    if not isinstance(cfg, dict):
        raise JobError(f"base run {base} has no readable config", 400)
    shots = payload.get("shots") or "all"
    if not isinstance(shots, str):
        raise JobError("shots must be 'all' or a comma list", 400)
    shots = shots.replace(" ", "")
    if shots != "all":
        names = [s for s in shots.split(",") if s]
        if not names or any(not _SHOT.fullmatch(s) for s in names):
            raise JobError("shots must be 'all' or a comma list of shot names", 400)
        known = cfg.get("shots") if isinstance(cfg.get("shots"), dict) else {}
        unknown = [s for s in names if s not in known]
        if unknown:
            raise JobError("unknown shots for this base: " + ", ".join(unknown), 400)
        shots = ",".join(names)
    edit = payload.get("edit")
    if not isinstance(edit, str) or not edit.strip() or len(edit) > 8000:
        raise JobError("edit must be a non-empty python statement (up to 8000 chars)", 400)
    flags = {}
    for flag in ("rebase", "extra"):  # optional: exp.py --rebase / --extra
        value = payload.get(flag)
        if value is not None and not isinstance(value, bool):
            raise JobError(f"{flag} must be true or false", 400)
        flags[flag] = bool(value)
    run = f"_agent_{agent}_{name}"
    out = run_dir(run, must_exist=False)
    if out.exists():
        raise JobError(f"run {run} already exists", 409)
    return {"name": name, "agent": agent, "base": base, "shots": shots, "edit": edit, "run": run, **flags}


def _terminate(proc: subprocess.Popen) -> None:
    """Stop the experiment and its children (the runner and scorer). ComfyUI's queue is untouched."""
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except (ProcessLookupError, PermissionError):
        try:
            proc.terminate()
        except ProcessLookupError:
            return

    def _reap() -> None:
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                proc.kill()

    threading.Thread(target=_reap, name="research-runs-reap", daemon=True).start()
