"""Read-only stage-manifest projector and run loader for issue #556 (M-UX-26).

Stdlib only. Does not import the pipeline package. An overlay is allowed only
when the alignment test passes on both sides; otherwise the projection asks
for two separate views. Cached nodes stay cached. Intervals with no device
sample are marked unsampled. One time cursor belongs to each run.

The HTTP helpers read ``stage_manifest.json`` from a research run folder and
serve preview bytes confined to that folder. A run with no manifest still
loads: each PNG becomes a stage with no transform, so the overlay stays off.
"""

from __future__ import annotations

import json
import re
from collections.abc import Mapping, Sequence
from pathlib import Path
from typing import Any

SCHEMA = "rp-stage-manifest@1"
PIPELINES = frozenset({"generation", "stitch", "3d"})
ALIGN_TOLERANCE_PX = 1.0
CODEX_SOURCE = (120.0, 80.0)
CODEX_CROP_ORIGIN = (100.0, 40.0)
CODEX_SCALE = 0.5
CODEX_MAPPED = (10.0, 20.0)


def _num(value: Any, default: float | None = None) -> float | None:
    if isinstance(value, bool) or value is None:
        return default
    if isinstance(value, int | float):
        return float(value)
    return default


def parse_coords(raw: Mapping[str, Any] | None) -> dict[str, Any]:
    data = dict(raw or {})
    pad = data.get("padding")
    if isinstance(pad, Sequence) and not isinstance(pad, (str, bytes)) and len(pad) == 4:
        data["pad_left"], data["pad_top"], data["pad_right"], data["pad_bottom"] = pad
    crop = data.get("crop")
    if isinstance(crop, Sequence) and not isinstance(crop, (str, bytes)) and len(crop) == 4:
        data["crop_x"], data["crop_y"], data["crop_w"], data["crop_h"] = crop
    scale = _num(data.get("scale"))
    has_transform = bool(data.get("has_transform", scale is not None))
    return {
        "width": int(data.get("width") or 0),
        "height": int(data.get("height") or 0),
        "convention": str(data.get("convention") or "edge"),
        "crop_x": _num(data.get("crop_x"), 0.0),
        "crop_y": _num(data.get("crop_y"), 0.0),
        "crop_w": _num(data.get("crop_w")),
        "crop_h": _num(data.get("crop_h")),
        "scale": scale,
        "pad_left": int(data.get("pad_left") or 0),
        "pad_top": int(data.get("pad_top") or 0),
        "pad_right": int(data.get("pad_right") or 0),
        "pad_bottom": int(data.get("pad_bottom") or 0),
        "colour_space": str(data.get("colour_space") or "srgb"),
        "dtype": str(data.get("dtype") or "uint8"),
        "value_min": float(data.get("value_min") or 0.0),
        "value_max": float(data.get("value_max") or 255.0),
        "parent_hash": str(data.get("parent_hash") or ""),
        "nonlinear": bool(data.get("nonlinear", False)),
        "has_transform": has_transform,
    }


def _crop_box(coords: Mapping[str, Any]) -> tuple[float, float, float, float]:
    width = float(coords["width"])
    height = float(coords["height"])
    crop_w = width if coords.get("crop_w") is None else float(coords["crop_w"])
    crop_h = height if coords.get("crop_h") is None else float(coords["crop_h"])
    return float(coords.get("crop_x") or 0.0), float(coords.get("crop_y") or 0.0), crop_w, crop_h


def map_source_to_dest(sx: float, sy: float, coords: Mapping[str, Any]) -> tuple[float, float]:
    if not coords.get("has_transform") or coords.get("scale") is None:
        raise ValueError("missing transform")
    if coords.get("nonlinear"):
        raise ValueError("nonlinear warp needs its own mapping")
    scale = float(coords["scale"])
    crop_x, crop_y, _, _ = _crop_box(coords)
    if coords.get("convention") == "pixel_center":
        dx = (sx + 0.5 - crop_x) * scale - 0.5 + int(coords.get("pad_left") or 0)
        dy = (sy + 0.5 - crop_y) * scale - 0.5 + int(coords.get("pad_top") or 0)
    else:
        dx = (sx - crop_x) * scale + int(coords.get("pad_left") or 0)
        dy = (sy - crop_y) * scale + int(coords.get("pad_top") or 0)
    return dx, dy


def map_dest_to_source(dx: float, dy: float, coords: Mapping[str, Any]) -> tuple[float, float]:
    if not coords.get("has_transform") or coords.get("scale") is None:
        raise ValueError("missing transform")
    if coords.get("nonlinear"):
        raise ValueError("nonlinear warp needs its own mapping")
    scale = float(coords["scale"])
    if scale == 0.0:
        raise ValueError("scale is zero")
    crop_x, crop_y, _, _ = _crop_box(coords)
    if coords.get("convention") == "pixel_center":
        sx = (dx - int(coords.get("pad_left") or 0) + 0.5) / scale - 0.5 + crop_x
        sy = (dy - int(coords.get("pad_top") or 0) + 0.5) / scale - 0.5 + crop_y
    else:
        sx = (dx - int(coords.get("pad_left") or 0)) / scale + crop_x
        sy = (dy - int(coords.get("pad_top") or 0)) / scale + crop_y
    return sx, sy


def alignment_test(coords: Mapping[str, Any], *, tolerance_px: float = ALIGN_TOLERANCE_PX) -> dict[str, Any]:
    parsed = parse_coords(coords)
    if not parsed["has_transform"] or parsed["scale"] is None:
        return {"ok": False, "reason": "missing transform", "max_error_px": None}
    if parsed["nonlinear"]:
        return {"ok": False, "reason": "nonlinear warp needs its own mapping", "max_error_px": None}
    if parsed["scale"] == 0.0:
        return {"ok": False, "reason": "scale is zero", "max_error_px": None}
    if parsed["width"] <= 0 or parsed["height"] <= 0:
        return {"ok": False, "reason": "empty coordinate space", "max_error_px": None}
    crop_x, crop_y, crop_w, crop_h = _crop_box(parsed)
    probes = (
        (crop_x, crop_y),
        (crop_x + crop_w, crop_y),
        (crop_x, crop_y + crop_h),
        (crop_x + crop_w, crop_y + crop_h),
        (crop_x + crop_w / 2.0, crop_y + crop_h / 2.0),
    )
    max_error = 0.0
    try:
        for sx, sy in probes:
            dx, dy = map_source_to_dest(sx, sy, parsed)
            ix, iy = map_dest_to_source(dx, dy, parsed)
            max_error = max(max_error, abs(ix - sx), abs(iy - sy))
    except ValueError as exc:
        return {"ok": False, "reason": str(exc), "max_error_px": None}
    if max_error > tolerance_px:
        return {"ok": False, "reason": "round-trip exceeds one source pixel", "max_error_px": max_error}
    return {"ok": True, "reason": "aligned", "max_error_px": max_error}


def check_codex_fixture() -> dict[str, Any]:
    bare = parse_coords(
        {
            "width": 256,
            "height": 256,
            "convention": "edge",
            "crop_x": CODEX_CROP_ORIGIN[0],
            "crop_y": CODEX_CROP_ORIGIN[1],
            "crop_w": 80,
            "crop_h": 80,
            "scale": CODEX_SCALE,
        }
    )
    mapped = map_source_to_dest(CODEX_SOURCE[0], CODEX_SOURCE[1], bare)
    if mapped != CODEX_MAPPED:
        return {"ok": False, "reason": f"codex map {mapped} != {CODEX_MAPPED}", "max_error_px": None}
    padded = dict(bare)
    padded.update({"pad_left": 3, "pad_top": 1, "pad_right": 7, "pad_bottom": 5})
    dx, dy = map_source_to_dest(CODEX_SOURCE[0], CODEX_SOURCE[1], padded)
    ix, iy = map_dest_to_source(dx, dy, padded)
    err = max(abs(ix - CODEX_SOURCE[0]), abs(iy - CODEX_SOURCE[1]))
    if err > ALIGN_TOLERANCE_PX:
        return {"ok": False, "reason": "codex invert after pad missed the source pixel", "max_error_px": err}
    return alignment_test(padded)


def overlay_mode(left: Mapping[str, Any], right: Mapping[str, Any]) -> str:
    if alignment_test(left)["ok"] and alignment_test(right)["ok"]:
        return "overlay"
    return "separate"


def mark_node(stage: Mapping[str, Any]) -> dict[str, Any]:
    if stage.get("cached"):
        return {
            "stage_id": stage.get("stage_id"),
            "node_id": stage.get("node_id"),
            "mark": "cached",
            "start_ms": None,
            "end_ms": None,
            "duration_ms": None,
        }
    start, end = stage.get("start_ms"), stage.get("end_ms")
    if not isinstance(start, int | float) or not isinstance(end, int | float):
        return {
            "stage_id": stage.get("stage_id"),
            "node_id": stage.get("node_id"),
            "mark": "incomplete",
            "start_ms": start,
            "end_ms": end,
            "duration_ms": None,
        }
    return {
        "stage_id": stage.get("stage_id"),
        "node_id": stage.get("node_id"),
        "mark": "timed",
        "start_ms": float(start),
        "end_ms": float(end),
        "duration_ms": float(end) - float(start),
    }


def mark_interval(stage: Mapping[str, Any], samples: Sequence[Mapping[str, Any]]) -> dict[str, Any]:
    node = mark_node(stage)
    if node["mark"] != "timed":
        node["sample_mark"] = None
        node["sample_count"] = 0
        return node
    start, end = float(node["start_ms"]), float(node["end_ms"])
    inside = [
        sample
        for sample in samples
        if isinstance(sample.get("t_ms"), int | float) and start <= float(sample["t_ms"]) <= end
    ]
    node["sample_count"] = len(inside)
    node["sample_mark"] = "sampled" if inside else "unsampled"
    return node


class RunCursorStore:
    """One time cursor per run, shared by every open view of that run."""

    def __init__(self) -> None:
        self._cursors: dict[str, float] = {}
        self._views: dict[str, dict[str, float]] = {}

    def cursor(self, run_id: str) -> float:
        return float(self._cursors.get(run_id, 0.0))

    def open_view(self, run_id: str, view_id: str) -> None:
        self._views.setdefault(run_id, {})[view_id] = self.cursor(run_id)

    def close_view(self, run_id: str, view_id: str) -> None:
        views = self._views.get(run_id)
        if views is not None:
            views.pop(view_id, None)

    def move(self, run_id: str, t_ms: float) -> dict[str, Any]:
        self._cursors[run_id] = float(t_ms)
        views = self._views.setdefault(run_id, {})
        for view_id in list(views):
            views[view_id] = float(t_ms)
        return {"run_id": run_id, "t_ms": float(t_ms), "views": dict(views)}

    def view_times(self, run_id: str) -> dict[str, float]:
        return dict(self._views.get(run_id, {}))


def project_manifest(
    raw: Mapping[str, Any], samples: Sequence[Mapping[str, Any]] | None = None
) -> dict[str, Any]:
    pipeline = str(raw.get("pipeline") or "")
    if pipeline not in PIPELINES:
        raise ValueError(f"unknown pipeline {pipeline!r}")
    sample_rows = list(samples or [])
    stages_out: list[dict[str, Any]] = []
    parsed_coords: list[dict[str, Any]] = []
    for item in raw.get("stages") or []:
        if not isinstance(item, Mapping):
            continue
        coords = parse_coords(item.get("coords") if isinstance(item.get("coords"), Mapping) else item)
        parsed_coords.append(coords)
        stages_out.append(
            {
                "stage_id": item.get("stage_id"),
                "pipeline": item.get("pipeline") or pipeline,
                "node_id": item.get("node_id"),
                "cached": bool(item.get("cached", False)),
                "preview": str(item.get("preview") or ""),
                "parent_id": str(item.get("parent_id") or ""),
                "coords": coords,
                "alignment": alignment_test(coords),
                "timing": mark_interval(item, sample_rows),
            }
        )
    mode = "separate"
    if len(parsed_coords) >= 2:
        mode = overlay_mode(parsed_coords[0], parsed_coords[1])
    return {
        "schema": str(raw.get("schema") or SCHEMA),
        "run_id": str(raw.get("run_id") or ""),
        "pipeline": pipeline,
        "overlay_mode": mode,
        "stages": stages_out,
        "samples": sample_rows,
        "codex_alignment": check_codex_fixture(),
    }


MANIFEST_NAME = "stage_manifest.json"
_SAMPLE_FILES = ("device_samples.json", "samples.json")
_PREVIEW_FILE = re.compile(r"^[A-Za-z0-9_./-]+\.(?:png|jpg|jpeg)$")
_IMAGE_NAME = re.compile(r"^[A-Za-z0-9_.-]+\.png$")
_MIME = {".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg"}


def _inside(path: Path, root: Path) -> bool:
    try:
        path.resolve().relative_to(root.resolve())
    except ValueError:
        return False
    return True


def _load_json(path: Path) -> Any:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeError):
        return None


def load_samples(run: Path) -> list[dict[str, Any]]:
    for name in _SAMPLE_FILES:
        raw = _load_json(run / name)
        rows: list[Any]
        if isinstance(raw, list):
            rows = raw
        elif isinstance(raw, dict) and isinstance(raw.get("samples"), list):
            rows = raw["samples"]
        else:
            continue
        out: list[dict[str, Any]] = []
        for item in rows:
            if isinstance(item, Mapping) and isinstance(item.get("t_ms"), int | float):
                out.append({"t_ms": float(item["t_ms"])})
            elif isinstance(item, int | float) and not isinstance(item, bool):
                out.append({"t_ms": float(item)})
        return out
    return []


def _run_pngs(run: Path) -> list[str]:
    folder = run / "images" if (run / "images").is_dir() else run
    if not folder.is_dir():
        return []
    return sorted(p.name for p in folder.iterdir() if p.is_file() and _IMAGE_NAME.fullmatch(p.name))


def synthesize_manifest(run_id: str, run: Path) -> dict[str, Any]:
    """A generation manifest from run PNGs. Missing transforms keep the overlay off."""
    prefix = "images/" if (run / "images").is_dir() else ""
    stages = []
    for name in _run_pngs(run):
        stages.append(
            {
                "stage_id": name,
                "pipeline": "generation",
                "preview": f"{prefix}{name}",
                "coords": {"width": 0, "height": 0, "has_transform": False},
            }
        )
    return {"schema": SCHEMA, "run_id": run_id, "pipeline": "generation", "stages": stages}


def _stage_preview(item: Mapping[str, Any]) -> str:
    preview = item.get("preview")
    return str(preview) if isinstance(preview, str) else ""


def load_run_manifest(run_id: str) -> dict[str, Any]:
    from src.dashboard.research.runs import run_dir
    from src.shared.errors import JobError

    run = run_dir(run_id)
    path = run / MANIFEST_NAME
    if path.is_file():
        raw = _load_json(path)
        if not isinstance(raw, dict):
            raise JobError("stage manifest is not an object", 400)
        if not raw.get("run_id"):
            raw = dict(raw)
            raw["run_id"] = run_id
    else:
        raw = synthesize_manifest(run_id, run)
        if not raw["stages"]:
            raise JobError(f"no stage manifest for run {run_id!r}", 404)
    try:
        projected = project_manifest(raw, load_samples(run))
    except ValueError as exc:
        raise JobError(str(exc), 400) from exc
    stages_in = [item for item in (raw.get("stages") or []) if isinstance(item, Mapping)]
    for index, stage in enumerate(projected["stages"]):
        source = stages_in[index] if index < len(stages_in) else {}
        stage["preview"] = _stage_preview(source)
        stage["parent_id"] = str(source.get("parent_id") or "")
        stage["start_ms"] = source.get("start_ms")
        stage["end_ms"] = source.get("end_ms")
    projected["source"] = MANIFEST_NAME if path.is_file() else "synthesized"
    return projected


def preview_file(run_id: str, file: str | None) -> tuple[Path, str]:
    from src.dashboard.research.runs import run_dir
    from src.shared.errors import JobError

    if not isinstance(file, str) or not file or ".." in file or file.startswith("/"):
        raise JobError("bad preview file name", 400)
    if not _PREVIEW_FILE.fullmatch(file):
        raise JobError("bad preview file name", 400)
    run = run_dir(run_id)
    path = (run / file).resolve()
    if not _inside(path, run):
        raise JobError("path escapes its root", 400)
    if not path.is_file():
        raise JobError("preview not found", 404)
    mime = _MIME.get(path.suffix.lower(), "application/octet-stream")
    return path, mime


def get_manifest(run_id: str) -> dict[str, Any]:
    return load_run_manifest(run_id)


def get_preview(run_id: str, file: str | None) -> tuple[bytes, str]:
    path, mime = preview_file(run_id, file)
    return path.read_bytes(), mime
