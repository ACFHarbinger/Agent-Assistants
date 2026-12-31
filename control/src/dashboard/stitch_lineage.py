"""Read-only stitch edit history and output lineage (#454, M-ST-20).

Reads ``rp-stitch-edit@1`` JSONL logs and ``rp-stitch-lineage@1`` joins written
by ``pipeline.src.anim.edit_history``. This module never submits edits, never
recovers a pending write, and never rewrites a truncated history file.
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Any

from common.paths import repo_root

from src.dashboard.review import extract as _extract
from src.shared.errors import JobError
from src.shared.paths import data_root

_STITCH_STEM = re.compile(r"^(?P<stem>.+)_stitch(?P<n>\d+)$")
_MAX_OUTPUTS = 500
_MAX_HISTORY = 2000
_MAX_FRAMES = 500


_EDIT = "rp-stitch-edit@1"
_LINEAGE = "rp-stitch-lineage@1"


def _verify(doc: dict, output: Path) -> None:
    """Keep the one authoritative, stdlib-only verifier in a host child process."""
    if (repo_root() / doc["output_path"]).resolve() != output:
        raise ValueError("lineage describes another output")
    result = subprocess.run(
        [sys.executable, "-c", (
            "import json, sys\n"
            "from pipeline.src.anim.edit_history import verify_lineage\n"
            "verify_lineage(json.load(sys.stdin))\n"
        )],
        cwd=repo_root(), input=json.dumps(doc), capture_output=True, text=True, timeout=60, check=False,
    )
    if result.returncode:
        lines = result.stderr.strip().splitlines()
        raise ValueError(lines[-1] if lines else "lineage verification failed")


def _allowed_roots() -> list[Path]:
    roots = [data_root()]
    try:
        for job in _extract._job_store().list(limit=None):
            if job.get("kind") != "stitch":
                continue
            out_dir = str((job.get("payload") or {}).get("out_dir") or "").strip()
            if out_dir:
                roots.append(Path(out_dir).expanduser().resolve())
    except (OSError, ValueError, JobError, RuntimeError):
        return [data_root()]
    return roots


def _check_dir(path: Path) -> None:
    _extract._check_out_arg(str(path.parent))
    for root in _allowed_roots():
        if path == root or root in path.parents:
            return
    raise JobError("path is not under ROGUE_PLAY_DATA or a stitch job output folder", 403)


def _output_for(value: object) -> Path:
    raw = str(value or "").strip()
    if not raw:
        raise JobError("path is required")
    path = Path(raw).expanduser().resolve()
    if path.suffix.lower() == ".json" and path.name.endswith("_lineage.json"):
        path = path.with_name(path.name[: -len("_lineage.json")] + ".png")
    elif path.suffix.lower() == ".json" and path.name == "lineage.json":
        path = path.with_name("panorama.png")
    elif path.suffix.lower() != ".png":
        raise JobError("path must be a stitched .png output or its lineage .json")
    _check_dir(path)
    return path


def _adjustments_for(output: Path) -> Path:
    if output.name == "panorama.png":
        bare = output.with_name("adjustments.json")
        if bare.is_file():
            return bare
    return output.with_name(f"{output.stem}_adjustments.json")


def _history_candidates(output: Path, adjustments: Path) -> list[Path]:
    found: list[Path] = []
    if adjustments.is_file():
        if adjustments.name == "adjustments.json":
            found.append(output.parent / "edit_history.jsonl")
        elif not _STITCH_STEM.match(output.stem):
            found.append(output.parent / f"{adjustments.stem}_edit_history.jsonl")
    match = _STITCH_STEM.match(output.stem)
    if match:
        found.append(output.parent / f"{match.group('stem')}_edit_history.jsonl")
    found.append(output.parent / f"{output.stem}_edit_history.jsonl")
    found.append(output.parent / "edit_history.jsonl")
    unique: list[Path] = []
    seen: set[Path] = set()
    for path in found:
        resolved = path if path.is_absolute() else path.resolve()
        if resolved in seen:
            continue
        seen.add(resolved)
        unique.append(path)
    return unique


def _read_json_object(path: Path) -> tuple[dict[str, Any] | None, str | None]:
    if not path.is_file():
        return None, None
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        return None, f"{path.name} is unreadable: {exc}"
    if not isinstance(doc, dict):
        return None, f"{path.name} is not a JSON object"
    return doc, None


def _read_history_readonly(path: Path, schema: str) -> dict[str, Any]:
    """Load committed events without recovering or rewriting a truncated tail."""
    result: dict[str, Any] = {
        "path": str(path),
        "missing": not path.is_file(),
        "truncated": False,
        "error": None,
        "events": [],
    }
    if result["missing"]:
        return result
    try:
        raw = path.read_bytes()
    except OSError as exc:
        result["error"] = f"{path.name} is unreadable: {exc}"
        return result
    if raw and not raw.endswith(b"\n"):
        result["truncated"] = True
        cut = raw.rfind(b"\n")
        raw = raw[: cut + 1] if cut >= 0 else b""
    events: list[dict[str, Any]] = []
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        result["error"] = f"{path.name} is not UTF-8: {exc}"
        return result
    for idx, line in enumerate(text.splitlines(), start=1):
        if not line.strip():
            continue
        try:
            row = json.loads(line)
        except json.JSONDecodeError as exc:
            result["truncated"] = True
            result["error"] = f"{path.name}: invalid JSON on line {idx}: {exc}"
            break
        if not isinstance(row, dict) or row.get("schema") != schema:
            result["error"] = f"{path.name}: line {idx} is not an {schema} event"
            break
        events.append(row)
        if len(events) >= _MAX_HISTORY:
            result["error"] = f"{path.name}: history longer than {_MAX_HISTORY} events"
            break
    result["events"] = events
    return result


def _lineage_summary(doc: dict[str, Any] | None) -> dict[str, Any] | None:
    if doc is None:
        return None
    frames_in = doc.get("frames") if isinstance(doc.get("frames"), list) else []
    frames: list[dict[str, Any]] = []
    for row in frames_in[:_MAX_FRAMES]:
        if not isinstance(row, dict):
            continue
        frames.append({
            "index": row.get("index"),
            "path": row.get("path"),
            "sha256": row.get("sha256"),
            "t_ms": row.get("t_ms"),
        })
    time_range = doc.get("time_range") if isinstance(doc.get("time_range"), dict) else {}
    settings = doc.get("settings") if isinstance(doc.get("settings"), dict) else {}
    return {
        "schema": doc.get("schema"),
        "output_path": doc.get("output_path"),
        "output_digest": doc.get("output_digest"),
        "source_digest": doc.get("source_digest"),
        "time_range": {
            "start_ms": time_range.get("start_ms"),
            "end_ms": time_range.get("end_ms"),
            "start_index": time_range.get("start_index"),
            "end_index": time_range.get("end_index"),
        },
        "frames": frames,
        "settings": settings,
        "review_state": doc.get("review_state"),
        "sidecar_digests": doc.get("sidecar_digests") if isinstance(doc.get("sidecar_digests"), dict) else {},
        "sidecar_paths": doc.get("sidecar_paths") if isinstance(doc.get("sidecar_paths"), dict) else {},
        "edit_ids": list(doc.get("edit_ids") or []) if isinstance(doc.get("edit_ids"), list) else [],
        "snapshot_id": doc.get("snapshot_id"),
    }


def list_outputs() -> dict[str, Any]:
    """List stitch outputs that already have a lineage join under the data root."""
    root = data_root()
    rows: list[dict[str, Any]] = []
    if root.is_dir():
        for path in sorted(root.rglob("*_lineage.json")):
            if len(rows) >= _MAX_OUTPUTS:
                break
            try:
                resolved = path.resolve()
            except OSError:
                continue
            if root.resolve() not in resolved.parents and resolved != root.resolve():
                continue
            stem = path.name[: -len("_lineage.json")]
            output = path.with_name(f"{stem}.png")
            rows.append({
                "output_path": str(output),
                "lineage_path": str(path),
                "output_missing": not output.is_file(),
                "name": output.name,
            })
        bare = root / "lineage.json"
        if bare.is_file() and len(rows) < _MAX_OUTPUTS:
            output = root / "panorama.png"
            rows.append({
                "output_path": str(output),
                "lineage_path": str(bare),
                "output_missing": not output.is_file(),
                "name": output.name,
            })
    return {
        "notice": "Read-only stitch lineage. This view never writes an edit.",
        "outputs": rows,
        "truncated": len(rows) >= _MAX_OUTPUTS,
        "wrote": False,
    }


def readout(path: object) -> dict[str, Any]:
    """Return history and lineage for one stitch output. Missing files are reported."""
    output = _output_for(path)
    lineage_path = output.with_name(f"{output.stem}_lineage.json")
    adj_path = _adjustments_for(output)
    if output.name == "panorama.png" and (output.parent / "lineage.json").is_file():
        lineage_path = output.parent / "lineage.json"
    elif adj_path.is_file() and not _STITCH_STEM.match(output.stem):
        alt = output.parent / f"{adj_path.stem}_lineage.json"
        if alt.is_file():
            lineage_path = alt

    history_info: dict[str, Any] | None = None
    history_path = None
    candidates = _history_candidates(output, adj_path)
    for candidate in candidates:
        if candidate.is_file():
            history_path = candidate
            break
    if history_path is None:
        history_path = candidates[0]
    history_info = _read_history_readonly(history_path, _EDIT)

    lineage_doc, lineage_error = _read_json_object(lineage_path)
    lineage_missing = not lineage_path.is_file()
    schema_ok = True
    if lineage_doc is not None and lineage_doc.get("schema") != _LINEAGE:
        schema_ok = False
        lineage_error = (
            f"expected schema {_LINEAGE!r}, got {lineage_doc.get('schema')!r}"
        )
        lineage_doc = None

    verify_ok = None
    verify_error = None
    if lineage_doc is not None and schema_ok:
        try:
            _verify(lineage_doc, output)
            verify_ok = True
        except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as exc:
            verify_ok = False
            verify_error = str(exc)

    missing = {
        "output": not output.is_file(),
        "history": bool(history_info["missing"]),
        "lineage": lineage_missing,
        "adjustments": not adj_path.is_file(),
    }
    if missing["output"] and missing["history"] and missing["lineage"]:
        raise JobError("stitched output, history and lineage were not found", 404)

    events = []
    for row in history_info["events"]:
        events.append({
            "edit_id": row.get("edit_id"),
            "seq": row.get("seq"),
            "kind": row.get("kind"),
            "time": row.get("time"),
            "reviewer": row.get("reviewer"),
            "reason": row.get("reason"),
            "status": row.get("status"),
            "parent_snapshot_id": row.get("parent_snapshot_id"),
            "resulting_snapshot_id": row.get("resulting_snapshot_id"),
            "resulting_digest": row.get("resulting_digest"),
            "result_output_path": row.get("result_output_path"),
            "previous": row.get("previous"),
            "new": row.get("new"),
            "affected": row.get("affected"),
        })

    return {
        "notice": "Read-only stitch lineage. This view never writes an edit.",
        "output_path": str(output),
        "history_path": str(history_path),
        "lineage_path": str(lineage_path),
        "adjustments_path": str(adj_path),
        "missing": missing,
        "history_truncated": bool(history_info["truncated"]),
        "history_error": history_info["error"],
        "lineage_error": lineage_error,
        "lineage_verified": verify_ok,
        "lineage_verify_error": verify_error,
        "history": events,
        "lineage": _lineage_summary(lineage_doc),
        "wrote": False,
        "schema_edit": _EDIT,
        "schema_lineage": _LINEAGE,
    }


def get_lineage(request) -> dict:
    path = request.q("path")
    if not str(path or "").strip():
        return list_outputs()
    return readout(path)


def get_outputs(_request) -> dict:
    return list_outputs()
