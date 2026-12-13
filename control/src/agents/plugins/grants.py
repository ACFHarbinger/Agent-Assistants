"""Per-plugin permission grants. Defaults to none; a plugin with no grants does not run.

Stored as JSON under ``<CA_HOME>/plugins/grants.json``, not in Cozo (the knowledge
lane owns that store).
"""

from __future__ import annotations

import json
import os
from pathlib import Path

from src.agents.plugins.manifest import PluginManifest, discover, plugins_root, read_manifest
from src.shared.errors import JobError

GRANTS_FILE = "grants.json"


def grants_path(root: Path | None = None) -> Path:
    return (plugins_root() if root is None else root) / GRANTS_FILE


def _read(path: Path) -> dict[str, list[str]]:
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    if not isinstance(data, dict):
        return {}
    out: dict[str, list[str]] = {}
    for name, value in data.items():
        if isinstance(name, str) and isinstance(value, list) and all(isinstance(p, str) for p in value):
            out[name] = list(value)
    return out


def _write(path: Path, rows: dict[str, list[str]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".tmp")
    fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    try:
        os.fchmod(fd, 0o600)
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            json.dump(rows, stream, indent=2, sort_keys=True)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def stored_grants(name: str, root: Path | None = None) -> list[str]:
    return list(_read(grants_path(root)).get(name, []))


def effective_grants(manifest: PluginManifest, root: Path | None = None) -> list[str]:
    """Stored grants that the manifest still requests."""
    return [p for p in stored_grants(manifest.name, root) if p in manifest.permissions]


def list_plugins(user_root: Path | None = None, bundled: Path | None = None) -> list[dict]:
    grants_root = user_root if user_root is not None else plugins_root()
    plugins = discover(user_root, bundled)
    out = []
    for plugin in plugins:
        if plugin.manifest is not None:
            plugin.granted = effective_grants(plugin.manifest, grants_root)
        out.append(plugin.to_json())
    return out


def set_grants(
    name: str,
    permissions: list[str],
    user_root: Path | None = None,
    bundled: Path | None = None,
) -> list[str]:
    from src.agents.plugins.manifest import check_name, plugin_dir

    check_name(name)
    directory = plugin_dir(name, user_root, bundled)
    manifest = read_manifest(directory, name)
    extra = next((p for p in permissions if p not in manifest.permissions), None)
    if extra is not None:
        raise JobError(f"`{name}` does not request `{extra}`")
    granted = [p for p in manifest.permissions if p in permissions]
    # Keep requested order, drop duplicates.
    seen: set[str] = set()
    unique: list[str] = []
    for permission in granted:
        if permission not in seen:
            seen.add(permission)
            unique.append(permission)
    path = grants_path(user_root if user_root is not None else plugins_root())
    rows = _read(path)
    rows[name] = unique
    _write(path, rows)
    return unique


def require_grant(
    name: str,
    permission: str,
    user_root: Path | None = None,
    bundled: Path | None = None,
) -> PluginManifest:
    from src.agents.plugins.manifest import check_name, plugin_dir

    check_name(name)
    directory = plugin_dir(name, user_root, bundled)
    manifest = read_manifest(directory, name)
    grants_root = user_root if user_root is not None else plugins_root()
    if permission not in effective_grants(manifest, grants_root):
        raise JobError(f"plugin `{name}` has not been granted `{permission}`")
    return manifest
