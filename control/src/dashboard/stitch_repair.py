"""Manual stitch repair store (#652).

Cross places every seam and mask. This module saves and reloads that hand work
and measures it. It never places a seam, never runs a solver, and never writes
a suggested seam.
"""

from __future__ import annotations

import json
import math
import re
from pathlib import Path
from typing import Any

from src.shared.errors import JobError
from src.shared.paths import data_root

SCHEMA = "rp.stitch_repair.v1"
_NAME = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,80}$")
_FORBIDDEN = (
    "auto_seam",
    "suggested_seam",
    "solver",
    "auto_mask",
    "placed_seam",
    "graph_cut",
    "min_cut",
    "dp_seam",
    "auto_place",
)


def _store_dir() -> Path:
    path = data_root() / "dashboard" / "stitch_repair"
    path.mkdir(parents=True, exist_ok=True)
    return path


def _refuse_auto(body: dict[str, Any]) -> None:
    for key in _FORBIDDEN:
        if key in body:
            raise JobError(f"refused auto-place field: {key}")
    placed = str(body.get("placed_by") or "human")
    if placed != "human":
        raise JobError("placed_by must be human")


def _name_of(value: object) -> str:
    name = str(value or "").strip()
    if not _NAME.fullmatch(name):
        raise JobError("name must be a short file stem")
    return name


def _as_point(item: object) -> tuple[int, int]:
    if isinstance(item, (list, tuple)) and len(item) >= 2:
        return int(item[0]), int(item[1])
    if isinstance(item, dict):
        return int(item.get("x", 0)), int(item.get("y", 0))
    raise JobError("seam points must be [x, y] or {x, y}")


def _seam_of(body: dict[str, Any]) -> list[list[int]]:
    raw = body.get("seam") or []
    if not isinstance(raw, list):
        raise JobError("seam must be a list of hand-placed points")
    return [list(_as_point(item)) for item in raw]


def _mask_pixels(mask: object) -> int:
    if not isinstance(mask, dict):
        return 0
    runs = mask.get("runs") or []
    if not isinstance(runs, list):
        return 0
    total = 0
    for run in runs:
        if isinstance(run, (list, tuple)) and len(run) >= 3:
            x0, x1 = int(run[1]), int(run[2])
            if x0 > x1:
                x0, x1 = x1, x0
            total += x1 - x0 + 1
    return total


def _seam_length(seam: list[list[int]]) -> float:
    length = 0.0
    for i in range(1, len(seam)):
        dx = seam[i][0] - seam[i - 1][0]
        dy = seam[i][1] - seam[i - 1][1]
        length += math.hypot(dx, dy)
    return length


def save(body: object) -> dict[str, Any]:
    if not isinstance(body, dict):
        raise JobError("body must be a JSON object")
    _refuse_auto(body)
    name = _name_of(body.get("name") or "hand")
    seam = _seam_of(body)
    mask = body.get("mask") if isinstance(body.get("mask"), dict) else {
        "width": int(body.get("width") or 0),
        "height": int(body.get("height") or 0),
        "runs": [],
    }
    record = {
        "schema": SCHEMA,
        "placed_by": "human",
        "name": name,
        "original": str(body.get("original") or ""),
        "repair": str(body.get("repair") or ""),
        "width": int(body.get("width") or mask.get("width") or 0),
        "height": int(body.get("height") or mask.get("height") or 0),
        "seam": seam,
        "mask": mask,
    }
    path = _store_dir() / f"{name}.json"
    path.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    return {"ok": True, "path": str(path), "placed_by": "human", "seam_points": len(seam)}


def load(name: object) -> dict[str, Any]:
    path = _store_dir() / f"{_name_of(name)}.json"
    if not path.is_file():
        raise JobError("saved hand placement not found", 404)
    try:
        record = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise JobError(f"saved hand placement is unreadable: {exc}") from exc
    if not isinstance(record, dict):
        raise JobError("saved hand placement is not an object")
    _refuse_auto(record)
    return record


def measure(body: object) -> dict[str, Any]:
    if not isinstance(body, dict):
        raise JobError("body must be a JSON object")
    _refuse_auto(body)
    if "name" in body and "seam" not in body:
        body = load(body.get("name"))
    seam = _seam_of(body)
    pixels = _mask_pixels(body.get("mask"))
    length = _seam_length(seam)
    return {
        "seam_points": len(seam),
        "seam_length_px": length,
        "mask_pixels": pixels,
        "hint": (
            f"Hand-placed seam: {len(seam)} points, {length:.3f} px. "
            f"Mask covers {pixels} px. Measurement does not place a seam."
        ),
        "placed_by": "human",
    }


def session(name: object = "") -> dict[str, Any]:
    saved = []
    for path in sorted(_store_dir().glob("*.json")):
        saved.append(path.stem)
    current = None
    if str(name or "").strip():
        current = load(name)
    return {
        "schema": SCHEMA,
        "placed_by": "human",
        "saved": saved,
        "current": current,
        "auto_place": False,
    }
