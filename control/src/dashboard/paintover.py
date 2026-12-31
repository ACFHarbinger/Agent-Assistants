"""Hand-painted paintover over a still (#656 / HITL-DASH).

Cross opens a still and paints every layer himself. Save and reload keep those
layers. Agents may measure a hand-painted change. They must not inpaint, heal,
or rewrite the still.

Store: ``$ROGUE_PLAY_DATA/dashboard/paintover/<name>.json``.
"""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

from src.shared.errors import JobError
from src.shared.paths import data_root
from src.shared.request import Request

SCHEMA = "rp.paintover.v1"
NOTICE = (
    "Hand-painted layers only. Cross paints the fix. "
    "Agents may measure a change and never inpaint, heal, or rewrite the still."
)
_NAME = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,80}$")
_FORBIDDEN = (
    "inpaint",
    "heal",
    "auto_fix",
    "autofix",
    "auto_heal",
    "auto_inpaint",
    "rewrite",
    "rewrite_still",
    "rewritten_still",
    "still_bytes",
    "replacement_still",
    "generate",
    "agent_paint",
    "suggested_paint",
    "fill_hands",
)


def _store_dir() -> Path:
    path = data_root() / "dashboard" / "paintover"
    path.mkdir(parents=True, exist_ok=True)
    return path


def _refuse_auto(body: dict[str, Any]) -> None:
    for key in _FORBIDDEN:
        if key in body:
            raise JobError(f"refused auto-fix field: {key}")
    painted = str(body.get("painted_by") or "cross")
    if painted not in {"cross", "human"}:
        raise JobError("painted_by must be cross")


def _name_of(value: object) -> str:
    name = str(value or "").strip()
    if not _NAME.fullmatch(name):
        raise JobError("name must be a short file stem")
    return name


def _as_point(item: object) -> list[int]:
    if isinstance(item, (list, tuple)) and len(item) >= 2:
        return [int(item[0]), int(item[1])]
    if isinstance(item, dict):
        return [int(item.get("x", 0)), int(item.get("y", 0))]
    raise JobError("stroke points must be [x, y] or {x, y}")


def _stroke_of(raw: object) -> dict[str, Any]:
    if not isinstance(raw, dict):
        raise JobError("each stroke must be an object Cross painted")
    points = raw.get("points") or []
    if not isinstance(points, list):
        raise JobError("stroke points must be a list")
    return {
        "color": str(raw.get("color") or "#c04040"),
        "radius": max(0, int(raw.get("radius") or 0)),
        "erase": bool(raw.get("erase")),
        "points": [_as_point(item) for item in points],
    }


def _layer_of(raw: object, index: int) -> dict[str, Any]:
    if not isinstance(raw, dict):
        raise JobError("each layer must be an object Cross painted")
    strokes = raw.get("strokes") or []
    if not isinstance(strokes, list):
        raise JobError("layer strokes must be a list")
    layer_id = str(raw.get("id") or f"layer-{index + 1}")
    return {
        "id": layer_id,
        "name": str(raw.get("name") or layer_id),
        "visible": bool(raw.get("visible", True)),
        "opacity": float(raw.get("opacity") if raw.get("opacity") is not None else 1.0),
        "strokes": [_stroke_of(item) for item in strokes],
    }


def _layers_of(body: dict[str, Any]) -> list[dict[str, Any]]:
    raw = body.get("layers") or []
    if not isinstance(raw, list):
        raise JobError("layers must be a list of hand-painted layers")
    return [_layer_of(item, index) for index, item in enumerate(raw)]


def _still_path(value: object) -> Path:
    still = str(value or "").strip()
    if not still:
        raise JobError("still path is required")
    path = Path(still)
    if not path.is_file():
        raise JobError("still not found", 404)
    return path


def _empty_layer() -> dict[str, Any]:
    return {
        "id": "layer-1",
        "name": "paint",
        "visible": True,
        "opacity": 1.0,
        "strokes": [],
    }


def _record(body: dict[str, Any], *, still: Path | None = None) -> dict[str, Any]:
    name = _name_of(body.get("name") or "hand")
    still_path = still if still is not None else Path(str(body.get("still") or ""))
    layers = _layers_of(body) if body.get("layers") is not None else [_empty_layer()]
    if not layers:
        layers = [_empty_layer()]
    return {
        "schema": SCHEMA,
        "painted_by": "cross",
        "name": name,
        "still": str(still_path) if str(still_path) else "",
        "width": int(body.get("width") or 0),
        "height": int(body.get("height") or 0),
        "layers": layers,
        "still_rewritten": False,
        "inpainted": False,
        "healed": False,
    }


def _write(record: dict[str, Any]) -> Path:
    path = _store_dir() / f"{record['name']}.json"
    temporary = path.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)
    return path


def _paint_disk(painted: set[tuple[int, int]], x: int, y: int, radius: int,
                width: int, height: int, erase: bool) -> None:
    r2 = radius * radius
    for yy in range(y - radius, y + radius + 1):
        if yy < 0 or yy >= height:
            continue
        for xx in range(x - radius, x + radius + 1):
            if xx < 0 or xx >= width:
                continue
            dx = xx - x
            dy = yy - y
            if dx * dx + dy * dy > r2:
                continue
            if erase:
                painted.discard((xx, yy))
            else:
                painted.add((xx, yy))


def painted_pixels(layers: list[dict[str, Any]], width: int, height: int) -> int:
    if width <= 0 or height <= 0:
        return 0
    union: set[tuple[int, int]] = set()
    for layer in layers:
        if not layer.get("visible", True):
            continue
        painted: set[tuple[int, int]] = set()
        for stroke in layer.get("strokes") or []:
            radius = int(stroke.get("radius") or 0)
            erase = bool(stroke.get("erase"))
            for point in stroke.get("points") or []:
                _paint_disk(painted, int(point[0]), int(point[1]), radius, width, height, erase)
        union.update(painted)
    return len(union)


def open_still(body: object) -> dict[str, Any]:
    if not isinstance(body, dict):
        raise JobError("body must be a JSON object")
    _refuse_auto(body)
    still = _still_path(body.get("still"))
    before = still.read_bytes()
    name = _name_of(body.get("name") or still.stem)
    record = _record({
        "name": name,
        "still": str(still),
        "width": int(body.get("width") or 0),
        "height": int(body.get("height") or 0),
        "layers": body.get("layers") if body.get("layers") is not None else [_empty_layer()],
    }, still=still)
    if still.read_bytes() != before:
        raise JobError("paintover refused to rewrite the still", 500)
    return {
        "ok": True,
        "notice": NOTICE,
        "still": str(still),
        "name": name,
        "width": record["width"],
        "height": record["height"],
        "layers": record["layers"],
        "still_rewritten": False,
        "inpainted": False,
        "healed": False,
        "painted_by": "cross",
    }


def save(body: object) -> dict[str, Any]:
    if not isinstance(body, dict):
        raise JobError("body must be a JSON object")
    _refuse_auto(body)
    still_value = body.get("still")
    still = _still_path(still_value) if still_value else None
    before = still.read_bytes() if still is not None else None
    record = _record(body, still=still)
    path = _write(record)
    if still is not None and before is not None and still.read_bytes() != before:
        raise JobError("paintover refused to rewrite the still", 500)
    return {
        "ok": True,
        "path": str(path),
        "painted_by": "cross",
        "layer_count": len(record["layers"]),
        "still_rewritten": False,
        "inpainted": False,
        "healed": False,
    }


def load(name: object) -> dict[str, Any]:
    path = _store_dir() / f"{_name_of(name)}.json"
    if not path.is_file():
        raise JobError("saved paintover not found", 404)
    try:
        record = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise JobError(f"saved paintover is unreadable: {exc}") from exc
    if not isinstance(record, dict):
        raise JobError("saved paintover is not an object")
    _refuse_auto(record)
    record["still_rewritten"] = False
    record["inpainted"] = False
    record["healed"] = False
    return record


def measure(body: object) -> dict[str, Any]:
    if not isinstance(body, dict):
        raise JobError("body must be a JSON object")
    _refuse_auto(body)
    if "name" in body and "layers" not in body:
        body = load(body.get("name"))
    layers = _layers_of(body)
    width = int(body.get("width") or 0)
    height = int(body.get("height") or 0)
    pixels = painted_pixels(layers, width, height)
    strokes = sum(len(layer.get("strokes") or []) for layer in layers)
    still = str(body.get("still") or "")
    still_bytes = None
    if still:
        path = Path(still)
        if path.is_file():
            still_bytes = path.read_bytes()
    result = {
        "layer_count": len(layers),
        "stroke_count": strokes,
        "painted_pixels": pixels,
        "hint": (
            f"Hand-painted change: {len(layers)} layers, {strokes} strokes, "
            f"{pixels} px. Measurement does not inpaint, heal, or rewrite the still."
        ),
        "painted_by": "cross",
        "still_rewritten": False,
        "inpainted": False,
        "healed": False,
    }
    if still and still_bytes is not None and Path(still).read_bytes() != still_bytes:
        raise JobError("paintover refused to rewrite the still", 500)
    return result


def refuse(kind: str) -> dict[str, Any]:
    raise JobError(f"refused {kind}: Cross paints the fix; agents never inpaint, heal, or rewrite the still")


def session(name: object = "") -> dict[str, Any]:
    saved = [path.stem for path in sorted(_store_dir().glob("*.json"))]
    current = None
    if str(name or "").strip():
        current = load(name)
    return {
        "schema": SCHEMA,
        "notice": NOTICE,
        "painted_by": "cross",
        "saved": saved,
        "current": current,
        "auto_fix": False,
        "inpaint": False,
        "heal": False,
        "still_rewritten": False,
    }


def get_session(request: Request) -> dict:
    return session(request.q("name"))


def post_open(request: Request) -> dict:
    return open_still(request.body)


def post_save(request: Request) -> dict:
    return save(request.body)


def post_measure(request: Request) -> dict:
    return measure(request.body)


def post_inpaint(_request: Request) -> dict:
    return refuse("inpaint")


def post_heal(_request: Request) -> dict:
    return refuse("heal")


def post_auto_fix(_request: Request) -> dict:
    return refuse("auto-fix")


def post_rewrite(_request: Request) -> dict:
    return refuse("rewrite")
