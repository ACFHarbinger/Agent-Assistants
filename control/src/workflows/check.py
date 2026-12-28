"""Read-only check of rp-comfy-segments workflows against the model ledger."""

from __future__ import annotations

import json
from pathlib import Path

from src.dashboard.scope import load_lock
from src.shared.paths import workflows_dir

_FORMAT = "rp-comfy-segments@1"
_MODEL_SUFFIXES = (".safetensors", ".pth", ".pt", ".ckpt", ".onnx")


def _walk_strings(value: object) -> list[str]:
    found: list[str] = []
    if isinstance(value, str):
        found.append(value)
    elif isinstance(value, dict):
        for key, item in value.items():
            if isinstance(key, str):
                found.append(key)
            found.extend(_walk_strings(item))
    elif isinstance(value, list):
        for item in value:
            found.extend(_walk_strings(item))
    return found


def _model_keys() -> set[str]:
    try:
        models = load_lock()["models"]
    except (OSError, KeyError):
        return set()
    return {key for key in models if isinstance(key, str)}


def _known_model(text: str, keys: set[str]) -> bool:
    """True when ``text`` matches a ledger lock_key, basename, or folder/file."""
    if text in keys:
        return True
    basename = Path(text).name
    if basename in keys:
        return True
    folder_file = text.replace("\\", "/")
    for key in keys:
        key_norm = key.replace("\\", "/")
        if key_norm == folder_file or key_norm.endswith("/" + folder_file):
            return True
        if Path(key_norm).name == basename:
            return True
    return False


def _is_model_reference(text: str) -> bool:
    if text.startswith("http"):
        return False
    return text.endswith(_MODEL_SUFFIXES)


def _workflow_name(path: Path, directory: Path) -> str:
    relative = path.relative_to(directory)
    if relative.parent == Path("."):
        return path.stem
    return relative.with_suffix("").as_posix()


def check_workflows() -> dict:
    directory = workflows_dir()
    keys = _model_keys()
    workflows = []
    paths = (
        sorted(path for path in directory.rglob("*.json") if path.is_file())
        if directory.is_dir()
        else []
    )
    for path in paths:
        name = _workflow_name(path, directory)
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            workflows.append({"name": name, "format": "", "issues": ["not a JSON object"]})
            continue
        if not isinstance(data, dict):
            workflows.append({"name": name, "format": "", "issues": ["not a JSON object"]})
            continue
        raw_format = data.get("format")
        format_text = raw_format if isinstance(raw_format, str) else ""
        issues: list[str] = []
        if format_text != _FORMAT:
            issues.append(f"format is {raw_format!r}, expected {_FORMAT}")
        pipeline = data.get("pipeline")
        if not isinstance(pipeline, list) or not pipeline:
            issues.append("pipeline must be a non-empty list")
        seen: set[str] = set()
        for text in _walk_strings(data):
            if text in seen or not _is_model_reference(text):
                continue
            seen.add(text)
            if not _known_model(text, keys):
                issues.append(f"unknown model reference: {text}")
        workflows.append({"name": name, "format": format_text, "issues": issues})
    return {"ok": all(not item["issues"] for item in workflows), "workflows": workflows}
