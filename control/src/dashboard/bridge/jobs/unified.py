"""M-UX-27 unified read-only job aggregator, history reconciler, and pre-GPU estimator.

Joins all four Rogue Play job sources on ``(provider, native_id)``:
- ``artlab``   (``/jobs``)
- ``pipeline`` (``/jobs/pipeline``)
- ``workbench`` (``/workbench/runs``)
- ``research`` (``/research/runs/jobs``)

Exposes explicit provider capabilities (``can_cancel``, ``can_retry``), tracks
``waiting_for_history`` before declaring an interrupted generation lost (and
reconciles late history arrival without duplicate submission), and calibrates an
advisory pre-GPU VRAM estimate against >=5 logged peak runs (auto-removing it if
outside a 2x factor over 5 runs).
"""

from __future__ import annotations

import json
import math
import statistics
from collections.abc import Iterable, Mapping
from pathlib import Path
from typing import Any

from .requests import _RUN_ID_RE, default_workbench_root

PROVIDERS = ("artlab", "pipeline", "workbench", "research")
TERMINAL_STATES = frozenset({"done", "failed", "cancelled", "lost"})
ACTIVE_STATES = frozenset({"queued", "waiting_gpu", "running", "waiting_for_history"})
PRE_GPU_STATES = frozenset({"queued", "waiting_gpu"})

MIN_CALIBRATION_RUNS = 5
EVAL_WINDOW_RUNS = 5
MAX_ESTIMATE_FACTOR = 2.0
DEFAULT_MAX_HISTORY_WAIT_POLLS = 5

_STATE_RANK = {
    "queued": 1,
    "waiting_gpu": 2,
    "running": 3,
    "waiting_for_history": 4,
    "lost": 5,
    "cancelled": 6,
    "failed": 7,
    "done": 8,
}


def _finite_pos(value: Any) -> float | None:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    val = float(value)
    if not math.isfinite(val) or val <= 0.0:
        return None
    return val


def _extract_peak_vram_mib(row: Mapping[str, Any]) -> float | None:
    for key in ("peak_vram_mib", "vram_peak_mib", "vram_peak_mb", "peak_vram_mb", "vram_mib"):
        val = _finite_pos(row.get(key))
        if val is not None:
            return val
    gb = _finite_pos(row.get("peak_vram_gb")) or _finite_pos(row.get("vram_gb"))
    if gb is not None:
        return gb * 1024.0
    return None


def _extract_duration_s(row: Mapping[str, Any]) -> float | None:
    for key in ("duration_s", "runtime_s_warm", "elapsed_s", "runtime_s"):
        val = _finite_pos(row.get(key))
        if val is not None:
            return val
    return None


def normalize_artlab_job(raw: Mapping[str, Any]) -> dict[str, Any] | None:
    native_id = str(raw.get("id") or "").strip()
    if not native_id:
        return None
    native_status = str(raw.get("status") or "pending").strip().lower()
    if native_status == "kept":
        state = "done"
    elif native_status == "rejected":
        state = "failed"
    elif native_status in ("waiting_for_history", "interrupted"):
        state = "waiting_for_history"
    else:
        state = "queued"
    title = str(raw.get("asset_id") or raw.get("workflow") or native_id)
    return {
        "provider": "artlab",
        "native_id": native_id,
        "key": f"artlab:{native_id}",
        "kind": "art",
        "title": title,
        "native_status": native_status,
        "state": state,
        "can_cancel": False,
        "can_retry": False,
        "cancel_endpoint": None,
        "retry_endpoint": None,
        "gpu": False,
        "gpu_slot": None,
        "created_at": raw.get("created"),
        "updated_at": raw.get("decision_at") or raw.get("created"),
        "progress": None,
        "detail": str(raw.get("workflow") or ""),
        "error": None,
        "suspect": False,
        "history_polls_waited": int(raw.get("history_polls_waited") or 0),
        "reconciled_from_history": False,
        "resource_estimate": None,
    }


def normalize_pipeline_job(raw: Mapping[str, Any]) -> dict[str, Any] | None:
    native_id = str(raw.get("id") or "").strip()
    if not native_id:
        return None
    native_status = str(raw.get("state") or raw.get("status") or "queued").strip().lower()
    if native_status == "succeeded":
        state = "done"
    elif native_status in ("failed", "cancelled", "queued"):
        state = native_status
    elif native_status == "canceled":
        state = "cancelled"
    elif native_status == "interrupted":
        state = "waiting_for_history"
    elif native_status in ("running", "cancelling"):
        state = "running"
    else:
        state = "queued"
    terminal = native_status in ("succeeded", "failed", "cancelled", "canceled", "interrupted")
    can_cancel = (not terminal) and state != "waiting_for_history"
    gpu_req = raw.get("gpu_request")
    gpu_lease = raw.get("gpu_lease")
    gpu = bool(gpu_req is not None or gpu_lease is not None)
    gpu_slot = None
    if isinstance(gpu_lease, Mapping):
        devs = gpu_lease.get("device_ids")
        if isinstance(devs, list) and devs:
            try:
                gpu_slot = int(devs[0])
            except (TypeError, ValueError):
                gpu_slot = None
    kind = str(raw.get("kind") or "pipeline").strip().lower()
    progress = raw.get("progress")
    if isinstance(progress, bool) or not isinstance(progress, (int, float)):
        progress = None
    return {
        "provider": "pipeline",
        "native_id": native_id,
        "key": f"pipeline:{native_id}",
        "kind": kind,
        "title": kind.capitalize(),
        "native_status": native_status,
        "state": state,
        "can_cancel": can_cancel,
        "can_retry": False,
        "cancel_endpoint": f"/jobs/pipeline/{native_id}/cancel" if can_cancel else None,
        "retry_endpoint": None,
        "gpu": gpu,
        "gpu_slot": gpu_slot,
        "created_at": raw.get("created") or raw.get("created_at"),
        "updated_at": raw.get("finished") or raw.get("started") or raw.get("created"),
        "progress": float(progress) if progress is not None else None,
        "detail": str(raw.get("status_text") or ""),
        "error": raw.get("error"),
        "suspect": bool(raw.get("suspect", False)),
        "history_polls_waited": int(raw.get("history_polls_waited") or 0),
        "reconciled_from_history": False,
        "resource_estimate": None,
    }


def normalize_workbench_job(raw: Mapping[str, Any]) -> dict[str, Any] | None:
    native_id = str(raw.get("id") or "").strip()
    if not native_id:
        return None
    native_status = str(raw.get("status") or "queued").strip().lower()
    if native_status in ("done", "failed", "cancelled", "queued", "waiting_gpu", "waiting_for_history", "lost"):
        state = native_status
    elif native_status == "canceled":
        state = "cancelled"
    elif native_status == "interrupted":
        state = "waiting_for_history"
    elif native_status in ("running", "stopping"):
        state = "running"
    else:
        state = "queued"
    terminal = state in TERMINAL_STATES
    can_cancel = (not terminal) and state != "waiting_for_history"
    can_retry = state in ("failed", "cancelled", "lost")
    kind = str(raw.get("kind") or "workbench").strip().lower()
    title = str(raw.get("name") or native_id)
    gpu = bool(raw.get("gpu", False))
    slot_raw = raw.get("gpu_slot")
    gpu_slot = int(slot_raw) if isinstance(slot_raw, int) and not isinstance(slot_raw, bool) else None
    step = raw.get("latest_step")
    detail = f"step {step}" if isinstance(step, int) and step >= 0 else kind
    return {
        "provider": "workbench",
        "native_id": native_id,
        "key": f"workbench:{native_id}",
        "kind": kind,
        "title": title,
        "native_status": native_status,
        "state": state,
        "can_cancel": can_cancel,
        "can_retry": can_retry,
        "cancel_endpoint": f"/workbench/runs/{native_id}/stop" if can_cancel else None,
        "retry_endpoint": "/workbench/runs" if can_retry else None,
        "gpu": gpu,
        "gpu_slot": gpu_slot,
        "created_at": raw.get("created_at"),
        "updated_at": raw.get("updated_at") or raw.get("finished_at") or raw.get("created_at"),
        "progress": None,
        "detail": detail,
        "error": raw.get("error"),
        "suspect": False,
        "history_polls_waited": int(raw.get("history_polls_waited") or 0),
        "reconciled_from_history": False,
        "resource_estimate": None,
    }


def normalize_research_job(raw: Mapping[str, Any]) -> dict[str, Any] | None:
    native_id = str(raw.get("id") or "").strip()
    if not native_id:
        return None
    native_status = str(raw.get("status") or "queued").strip().lower()
    if native_status in ("done", "failed", "cancelled", "queued", "waiting_gpu", "waiting_for_history", "lost"):
        state = native_status
    elif native_status == "canceled":
        state = "cancelled"
    elif native_status == "interrupted":
        state = "waiting_for_history"
    elif native_status in ("running", "scoring"):
        state = "running"
    else:
        state = "queued"
    terminal = state in TERMINAL_STATES
    can_cancel = (not terminal) and state != "waiting_for_history"
    req = raw.get("request") if isinstance(raw.get("request"), Mapping) else {}
    kind = str(req.get("kind") or "style_lab").strip().lower()
    title = str(raw.get("name") or req.get("run") or native_id)
    slot_info = raw.get("slot") if isinstance(raw.get("slot"), Mapping) else None
    gpu_slot = None
    if slot_info is not None and isinstance(slot_info.get("index"), int):
        gpu_slot = int(slot_info["index"])
    return {
        "provider": "research",
        "native_id": native_id,
        "key": f"research:{native_id}",
        "kind": kind,
        "title": title,
        "native_status": native_status,
        "state": state,
        "can_cancel": can_cancel,
        "can_retry": False,
        "cancel_endpoint": f"/research/runs/jobs/{native_id}/cancel" if can_cancel else None,
        "retry_endpoint": None,
        "gpu": True,
        "gpu_slot": gpu_slot,
        "created_at": raw.get("created"),
        "updated_at": raw.get("ended") or raw.get("started") or raw.get("created"),
        "progress": None,
        "detail": str(req.get("shots") or kind),
        "error": raw.get("error"),
        "suspect": False,
        "history_polls_waited": int(raw.get("history_polls_waited") or 0),
        "reconciled_from_history": False,
        "resource_estimate": None,
    }


def _merge_same_job(existing: dict[str, Any], incoming: dict[str, Any]) -> dict[str, Any]:
    """Merge two observations of the same ``(provider, native_id)`` without duplication."""
    ex_rank = _STATE_RANK.get(existing["state"], 0)
    in_rank = _STATE_RANK.get(incoming["state"], 0)
    if existing["state"] == "waiting_for_history" and incoming["state"] in ("done", "failed", "cancelled"):
        merged = dict(incoming)
        merged["reconciled_from_history"] = True
        merged["history_polls_waited"] = existing.get("history_polls_waited", 0)
        return merged
    winner = dict(incoming if in_rank >= ex_rank else existing)
    loser = existing if in_rank >= ex_rank else incoming
    for field in ("created_at", "detail", "gpu_slot", "progress"):
        if winner.get(field) in (None, "") and loser.get(field) not in (None, ""):
            winner[field] = loser[field]
    return winner


def join_sources(
    *,
    artlab_jobs: Iterable[Mapping[str, Any]] = (),
    pipeline_jobs: Iterable[Mapping[str, Any]] = (),
    workbench_jobs: Iterable[Mapping[str, Any]] = (),
    research_jobs: Iterable[Mapping[str, Any]] = (),
) -> list[dict[str, Any]]:
    """Join all four job sources strictly by ``(provider, native_id)``."""
    joined: dict[tuple[str, str], dict[str, Any]] = {}
    pairs = (
        (artlab_jobs, normalize_artlab_job),
        (pipeline_jobs, normalize_pipeline_job),
        (workbench_jobs, normalize_workbench_job),
        (research_jobs, normalize_research_job),
    )
    for items, normalizer in pairs:
        for raw in items:
            if not isinstance(raw, Mapping):
                continue
            norm = normalizer(raw)
            if norm is None:
                continue
            key = (norm["provider"], norm["native_id"])
            if key in joined:
                joined[key] = _merge_same_job(joined[key], norm)
            else:
                joined[key] = norm
    return list(joined.values())


def reconcile_history(
    prior_jobs: Iterable[Mapping[str, Any]],
    incoming_jobs: Iterable[Mapping[str, Any]],
    *,
    history_records: Mapping[tuple[str, str], Mapping[str, Any]] | None = None,
    offline_providers: Iterable[str] = (),
    max_wait_polls: int = DEFAULT_MAX_HISTORY_WAIT_POLLS,
) -> list[dict[str, Any]]:
    """Reconcile interrupted/disappeared generations through ``waiting_for_history``.

    - An active generation that disappears or reports ``interrupted`` enters
      ``waiting_for_history`` (with ``can_cancel=False``, ``can_retry=False``)
      instead of immediately failing or allowing duplicate submission.
    - A late success in ``incoming_jobs`` or ``history_records`` replaces
      ``waiting_for_history`` cleanly for the same ``(provider, native_id)``
      without creating a second job.
    - Only after ``max_wait_polls`` polls without resolution does the job become
      ``lost``.
    """
    offline = set(offline_providers)
    history = dict(history_records or {})
    merged: dict[tuple[str, str], dict[str, Any]] = {}

    for raw in incoming_jobs:
        row = dict(raw)
        key = (row["provider"], row["native_id"])
        if key in merged:
            merged[key] = _merge_same_job(merged[key], row)
        else:
            merged[key] = row

    prior_map: dict[tuple[str, str], dict[str, Any]] = {}
    for raw in prior_jobs:
        row = dict(raw)
        prior_map[(row["provider"], row["native_id"])] = row

    for key, cur in list(merged.items()):
        hist = history.get(key)
        if cur["state"] == "waiting_for_history":
            if hist is not None:
                hist_status = str(hist.get("status") or hist.get("state") or "done").lower()
                cur["native_status"] = hist_status
                cur["state"] = "done" if hist_status in ("done", "succeeded", "kept") else "failed"
                cur["can_cancel"] = False
                cur["can_retry"] = cur["provider"] == "workbench" and cur["state"] == "failed"
                cur["retry_endpoint"] = "/workbench/runs" if cur["can_retry"] else None
                cur["reconciled_from_history"] = True
                cur["error"] = hist.get("error")
            else:
                prev_waited = int((prior_map.get(key) or {}).get("history_polls_waited") or 0)
                waited = max(cur.get("history_polls_waited", 0), prev_waited + 1)
                cur["history_polls_waited"] = waited
                if waited >= max_wait_polls:
                    cur["state"] = "lost"
                    cur["can_cancel"] = False
                    cur["can_retry"] = cur["provider"] == "workbench"
                    cur["retry_endpoint"] = "/workbench/runs" if cur["can_retry"] else None
                    cur["error"] = cur.get("error") or "history did not arrive within grace window"
                else:
                    cur["can_cancel"] = False
                    cur["can_retry"] = False
                    cur["cancel_endpoint"] = None
                    cur["retry_endpoint"] = None
        elif (
            key in prior_map
            and prior_map[key]["state"] == "waiting_for_history"
            and cur["state"] in ("done", "failed", "cancelled")
        ):
            cur["reconciled_from_history"] = True
            cur["history_polls_waited"] = prior_map[key].get("history_polls_waited", 0)

    for key, prev in prior_map.items():
        if key in merged:
            continue
        was_active = prev["state"] in ("running", "waiting_gpu", "waiting_for_history")
        if not was_active:
            continue
        hist = history.get(key)
        if hist is not None:
            resolved = dict(prev)
            hist_status = str(hist.get("status") or hist.get("state") or "done").lower()
            resolved["native_status"] = hist_status
            resolved["state"] = "done" if hist_status in ("done", "succeeded", "kept") else "failed"
            resolved["can_cancel"] = False
            resolved["can_retry"] = resolved["provider"] == "workbench" and resolved["state"] == "failed"
            resolved["cancel_endpoint"] = None
            resolved["retry_endpoint"] = "/workbench/runs" if resolved["can_retry"] else None
            resolved["reconciled_from_history"] = True
            resolved["error"] = hist.get("error")
            merged[key] = resolved
            continue
        waited = int(prev.get("history_polls_waited") or 0) + 1
        held = dict(prev)
        held["history_polls_waited"] = waited
        held["can_cancel"] = False
        held["cancel_endpoint"] = None
        if waited >= max_wait_polls:
            held["state"] = "lost"
            held["can_retry"] = held["provider"] == "workbench"
            held["retry_endpoint"] = "/workbench/runs" if held["can_retry"] else None
            held["error"] = held.get("error") or "history did not arrive within grace window"
        else:
            held["state"] = "waiting_for_history"
            held["can_retry"] = False
            held["retry_endpoint"] = None
            if held["provider"] in offline:
                held["detail"] = f"{held.get('detail') or held['kind']} (provider offline; waiting for history)"
        merged[key] = held

    return list(merged.values())


def calibrate_resource_estimate(
    kind: str,
    peak_runs: Iterable[Mapping[str, Any]],
) -> dict[str, Any]:
    """Calibrate an advisory pre-GPU VRAM estimate against >=5 logged peak runs.

    Automatically removes/hides the estimate if fewer than 5 logged peak runs exist
    or if the estimate is outside a 2x factor over the 5 evaluation runs.
    """
    target_kind = str(kind or "").strip().lower()
    matched: list[dict[str, float | None]] = []
    for raw in peak_runs:
        if not isinstance(raw, Mapping):
            continue
        row_kind = str(raw.get("kind") or "").strip().lower()
        if target_kind and row_kind and row_kind != target_kind:
            continue
        peak = _extract_peak_vram_mib(raw)
        if peak is None:
            continue
        est = _finite_pos(raw.get("estimated_vram_mib"))
        dur = _extract_duration_s(raw)
        matched.append({"peak": peak, "estimated": est, "duration": dur})

    if len(matched) < MIN_CALIBRATION_RUNS:
        return {
            "visible": False,
            "advisory": True,
            "calibrated": False,
            "kind": target_kind,
            "sample_count": len(matched),
            "min_required": MIN_CALIBRATION_RUNS,
            "within_2x": False,
            "max_ratio": None,
            "estimated_vram_mib": None,
            "estimated_duration_s": None,
            "removed_reason": f"fewer than {MIN_CALIBRATION_RUNS} logged peak runs ({len(matched)}/{MIN_CALIBRATION_RUNS})",
        }

    eval_window = matched[-EVAL_WINDOW_RUNS:]
    peaks = [float(item["peak"]) for item in matched]
    median_vram = float(statistics.median(peaks))
    durations = [float(item["duration"]) for item in matched if item["duration"] is not None]
    median_dur = float(statistics.median(durations)) if durations else None

    max_ratio = 1.0
    for item in eval_window:
        actual = float(item["peak"])
        pred = float(item["estimated"]) if item["estimated"] is not None else median_vram
        ratio = max(pred / actual, actual / pred)
        max_ratio = max(max_ratio, ratio)

    within_2x = max_ratio <= MAX_ESTIMATE_FACTOR
    if not within_2x:
        return {
            "visible": False,
            "advisory": True,
            "calibrated": True,
            "kind": target_kind,
            "sample_count": len(matched),
            "eval_window": len(eval_window),
            "within_2x": False,
            "max_ratio": round(max_ratio, 3),
            "estimated_vram_mib": None,
            "estimated_duration_s": None,
            "removed_reason": f"estimate outside {MAX_ESTIMATE_FACTOR:.0f}x factor over {len(eval_window)} runs (max {max_ratio:.2f}x)",
        }

    return {
        "visible": True,
        "advisory": True,
        "calibrated": True,
        "kind": target_kind,
        "sample_count": len(matched),
        "eval_window": len(eval_window),
        "within_2x": True,
        "max_ratio": round(max_ratio, 3),
        "estimated_vram_mib": round(median_vram, 1),
        "estimated_duration_s": round(median_dur, 2) if median_dur is not None else None,
        "removed_reason": None,
    }


def load_logged_peak_runs(workbench_root: Path | None = None) -> list[dict[str, Any]]:
    """Read logged peak VRAM/duration records from ``<workbench>/runs/*/``."""
    runs_dir = (workbench_root or default_workbench_root()) / "runs"
    if not runs_dir.is_dir():
        return []
    out: list[dict[str, Any]] = []
    for child in sorted(runs_dir.iterdir()):
        if not child.is_dir() or not _RUN_ID_RE.fullmatch(child.name):
            continue
        rfile = child / "run.json"
        if not rfile.is_file():
            continue
        try:
            run = json.loads(rfile.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if not isinstance(run, dict):
            continue
        peak = _extract_peak_vram_mib(run)
        if peak is None and isinstance(run.get("latest_metrics"), dict):
            peak = _extract_peak_vram_mib(run["latest_metrics"])
        if peak is None:
            continue
        out.append({
            "id": child.name,
            "kind": run.get("kind") or "",
            "peak_vram_mib": peak,
            "estimated_vram_mib": _finite_pos(run.get("estimated_vram_mib")),
            "duration_s": _extract_duration_s(run),
        })
    return out


def aggregate_jobs(
    *,
    artlab_jobs: Iterable[Mapping[str, Any]] = (),
    pipeline_jobs: Iterable[Mapping[str, Any]] = (),
    workbench_jobs: Iterable[Mapping[str, Any]] = (),
    research_jobs: Iterable[Mapping[str, Any]] = (),
    prior_jobs: Iterable[Mapping[str, Any]] = (),
    history_records: Mapping[tuple[str, str], Mapping[str, Any]] | None = None,
    offline_providers: Iterable[str] = (),
    peak_runs: Iterable[Mapping[str, Any]] | None = None,
    max_wait_polls: int = DEFAULT_MAX_HISTORY_WAIT_POLLS,
    workbench_root: Path | None = None,
) -> dict[str, Any]:
    """Build the unified, deduplicated read-only job list across all 4 sources."""
    joined = join_sources(
        artlab_jobs=artlab_jobs,
        pipeline_jobs=pipeline_jobs,
        workbench_jobs=workbench_jobs,
        research_jobs=research_jobs,
    )
    reconciled = reconcile_history(
        prior_jobs,
        joined,
        history_records=history_records,
        offline_providers=offline_providers,
        max_wait_polls=max_wait_polls,
    )
    peaks = list(peak_runs) if peak_runs is not None else load_logged_peak_runs(workbench_root)
    estimates_by_kind: dict[str, dict[str, Any]] = {}
    for row in reconciled:
        kind = str(row.get("kind") or "")
        if kind not in estimates_by_kind:
            estimates_by_kind[kind] = calibrate_resource_estimate(kind, peaks)
        est = estimates_by_kind[kind]
        if row["gpu"] and row["state"] in PRE_GPU_STATES and est["visible"]:
            row["resource_estimate"] = dict(est)
        else:
            row["resource_estimate"] = None

    reconciled.sort(key=lambda r: str(r.get("created_at") or ""), reverse=True)

    offline = set(offline_providers)
    counts_by_provider = {p: 0 for p in PROVIDERS}
    for row in reconciled:
        p = row["provider"]
        if p in counts_by_provider:
            counts_by_provider[p] += 1
    providers_summary = {
        p: {
            "count": counts_by_provider[p],
            "status": "offline" if p in offline else "ok",
        }
        for p in PROVIDERS
    }
    return {
        "jobs": reconciled,
        "providers": providers_summary,
        "estimates": estimates_by_kind,
    }
