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
import math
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


def _num(value: Any) -> float | None:
    if isinstance(value, bool) or not isinstance(value, int | float):
        return None
    try:
        number = float(value)
    except OverflowError:
        return None
    return number if math.isfinite(number) else None


def _time_ms(value: Any) -> float | None:
    number = _num(value)
    return number if number is not None and number >= 0 else None


def _pixel(value: Any) -> int | None:
    number = _num(value)
    if number is None or not number.is_integer() or not 0 <= number <= 2**31 - 1:
        return None
    return int(number)


def parse_coords(raw: Mapping[str, Any] | None) -> dict[str, Any]:
    # Invalid supplied values must not silently become identity transforms.
    data = dict(raw or {})
    valid = True
    crop_keys = ("crop_x", "crop_y", "crop_w", "crop_h")
    pad_keys = ("pad_left", "pad_top", "pad_right", "pad_bottom")
    for field_name, keys in (("crop", crop_keys), ("padding", pad_keys)):
        if field_name not in data:
            continue
        values = data[field_name]
        if not isinstance(values, (list, tuple)) or len(values) != 4 or any(v is None for v in values):
            valid = False
        else:
            data.update(zip(keys, values, strict=True))
    pixels = {key: _pixel(data.get(key, 0)) for key in ("width", "height", *pad_keys)}
    crop = {key: _num(data.get(key)) for key in crop_keys}
    if None in pixels.values() or any(data.get(k) is not None and v is None for k, v in crop.items()):
        valid = False
    crop["crop_x"] = crop["crop_x"] or 0.0
    crop["crop_y"] = crop["crop_y"] or 0.0
    scale = _num(data.get("scale"))
    parent = data.get("parent_hash", "")
    value_max = _num(data.get("value_max"))
    has_transform = data.get("has_transform", scale is not None) is True
    return {
        **{key: value or 0 for key, value in pixels.items()},
        **crop,
        "convention": str(data.get("convention", "edge")),
        "scale": scale,
        "colour_space": str(data.get("colour_space") or "srgb"),
        "dtype": str(data.get("dtype") or "uint8"),
        "value_min": _num(data.get("value_min")) or 0.0,
        "value_max": 255.0 if value_max is None else value_max,
        "parent_hash": parent if isinstance(parent, str) else "",
        "nonlinear": data.get("nonlinear", False) is not False,
        "has_transform": valid and isinstance(parent, str) and has_transform,
    }


def _crop_box(coords: Mapping[str, Any]) -> tuple[float, float, float, float]:
    width = float(coords["width"])
    height = float(coords["height"])
    crop_w = width if coords.get("crop_w") is None else float(coords["crop_w"])
    crop_h = height if coords.get("crop_h") is None else float(coords["crop_h"])
    return float(coords.get("crop_x") or 0.0), float(coords.get("crop_y") or 0.0), crop_w, crop_h


def _checked_scale(coords: Mapping[str, Any]) -> float:
    if coords.get("has_transform") is not True or coords.get("scale") is None:
        raise ValueError("missing transform")
    if coords.get("nonlinear"):
        raise ValueError("nonlinear warp needs its own mapping")
    if coords.get("convention", "edge") not in ("edge", "pixel_center"):
        raise ValueError("unknown convention")
    scale = _num(coords.get("scale"))
    if scale is None or scale <= 0:
        raise ValueError("scale must be finite and positive")
    return scale


def map_source_to_dest(sx: float, sy: float, coords: Mapping[str, Any]) -> tuple[float, float]:
    scale = _checked_scale(coords)
    crop_x, crop_y, _, _ = _crop_box(coords)
    if coords.get("convention") == "pixel_center":
        dx = (sx + 0.5 - crop_x) * scale - 0.5 + int(coords.get("pad_left") or 0)
        dy = (sy + 0.5 - crop_y) * scale - 0.5 + int(coords.get("pad_top") or 0)
    else:
        dx = (sx - crop_x) * scale + int(coords.get("pad_left") or 0)
        dy = (sy - crop_y) * scale + int(coords.get("pad_top") or 0)
    if not math.isfinite(dx) or not math.isfinite(dy):
        raise ValueError("non-finite mapping")
    return dx, dy


def map_dest_to_source(dx: float, dy: float, coords: Mapping[str, Any]) -> tuple[float, float]:
    scale = _checked_scale(coords)
    crop_x, crop_y, _, _ = _crop_box(coords)
    if coords.get("convention") == "pixel_center":
        sx = (dx - int(coords.get("pad_left") or 0) + 0.5) / scale - 0.5 + crop_x
        sy = (dy - int(coords.get("pad_top") or 0) + 0.5) / scale - 0.5 + crop_y
    else:
        sx = (dx - int(coords.get("pad_left") or 0)) / scale + crop_x
        sy = (dy - int(coords.get("pad_top") or 0)) / scale + crop_y
    if not math.isfinite(sx) or not math.isfinite(sy):
        raise ValueError("non-finite mapping")
    return sx, sy


def alignment_test(coords: Mapping[str, Any], *, tolerance_px: float = ALIGN_TOLERANCE_PX) -> dict[str, Any]:
    """Forward-and-invert centre and corners, failing closed on invalid transforms."""
    parsed = parse_coords(coords)
    try:
        _checked_scale(parsed)
        if parsed["width"] <= 0 or parsed["height"] <= 0:
            raise ValueError("empty coordinate space")
        if _num(tolerance_px) is None or tolerance_px < 0:
            raise ValueError("invalid alignment tolerance")
        crop_x, crop_y, crop_w, crop_h = _crop_box(parsed)
        if crop_w <= 0 or crop_h <= 0 or crop_x + crop_w <= crop_x or crop_y + crop_h <= crop_y:
            raise ValueError("empty crop")
    except ValueError as exc:
        return {"ok": False, "reason": str(exc), "max_error_px": None}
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
            if not math.isfinite(max_error):
                raise ValueError("non-finite alignment error")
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
    """The viewer blends pixels directly, so the two destination grids must agree."""
    left, right = parse_coords(left), parse_coords(right)
    if not alignment_test(left)["ok"] or not alignment_test(right)["ok"]:
        return "separate"
    fields = (
        "width", "height", "convention", "scale", "pad_left", "pad_top", "pad_right", "pad_bottom", "parent_hash"
    )
    if _crop_box(left) != _crop_box(right) or any(left[key] != right[key] for key in fields):
        return "separate"
    return "overlay"


def mark_node(stage: Mapping[str, Any]) -> dict[str, Any]:
    """Only measured, ordered timestamps describe a timed interval."""
    cached = stage.get("cached") is True
    start = None if cached else _time_ms(stage.get("start_ms"))
    end = None if cached else _time_ms(stage.get("end_ms"))
    duration = end - start if start is not None and end is not None and start <= end else None
    return {
        "stage_id": stage.get("stage_id"),
        "node_id": stage.get("node_id"),
        "mark": "cached" if cached else "timed" if duration is not None else "incomplete",
        "start_ms": start,
        "end_ms": end,
        "duration_ms": duration,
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
        if isinstance(sample, Mapping) and (t := _time_ms(sample.get("t_ms"))) is not None and start <= t <= end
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
        if _time_ms(t_ms) is None:
            return {"run_id": run_id, "t_ms": self.cursor(run_id), "views": self.view_times(run_id)}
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
    sample_rows = [
        row for row in samples or []
        if isinstance(row, Mapping) and _time_ms(row.get("t_ms")) is not None
    ]
    stages_out: list[dict[str, Any]] = []
    for item in raw.get("stages") or []:
        if not isinstance(item, Mapping):
            continue
        coords_raw = item.get("coords", item)
        coords = parse_coords(coords_raw if isinstance(coords_raw, Mapping) else None)
        stages_out.append(
            {
                "stage_id": item.get("stage_id"),
                "pipeline": item.get("pipeline") or pipeline,
                "node_id": item.get("node_id"),
                "cached": item.get("cached") is True,
                "preview": str(item.get("preview") or ""),
                "parent_id": str(item.get("parent_id") or ""),
                "coords": coords,
                "alignment": alignment_test(coords),
                "timing": mark_interval(item, sample_rows),
            }
        )
    mode = "separate"
    if len(stages_out) >= 2:
        left, right = stages_out[:2]
        if left["parent_id"] == right["parent_id"] and left["pipeline"] == right["pipeline"]:
            mode = overlay_mode(left["coords"], right["coords"])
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
            t = _time_ms(item.get("t_ms") if isinstance(item, Mapping) else item)
            if t is not None:
                out.append({"t_ms": t})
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
        # A copied manifest must not redirect preview requests to its original run.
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
        stage["start_ms"] = _time_ms(source.get("start_ms"))
        stage["end_ms"] = _time_ms(source.get("end_ms"))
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
