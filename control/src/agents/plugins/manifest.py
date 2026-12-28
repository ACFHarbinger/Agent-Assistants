"""Discover and validate ``plugin.json`` folders.

User plugins live under ``<CA_HOME>/plugins/<name>/``. Bundled reference plugins
live in the repository ``plugins/`` tree and are listed when they have a
``plugin.json`` (creative-tool bridges such as Blender do not).
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path

from src.agents.paths import data_root
from src.shared.errors import JobError

MANIFEST_FILE = "plugin.json"
MAX_ENTRY_BYTES = 1024 * 1024
PLUGINS_SUBDIR = "plugins"


def plugins_root() -> Path:
    """``<CA_HOME>/plugins`` — the user-installable directory shown in settings."""
    return data_root() / PLUGINS_SUBDIR


def bundled_root() -> Path:
    """Repository ``plugins/``, next to ``control/``."""
    return Path(__file__).resolve().parents[4] / PLUGINS_SUBDIR


def valid_name(name: str) -> bool:
    return (
        bool(name)
        and len(name) <= 64
        and all(c.islower() or c.isdigit() or c in "-_" for c in name)
        and not name.startswith(("-", "_"))
    )


def check_name(name: str) -> None:
    if not valid_name(name):
        raise JobError(
            f"`{name}` is not a plugin name (lowercase letters, digits, - and _)"
        )


@dataclass
class PluginManifest:
    name: str
    version: str
    entry: str
    permissions: list[str] = field(default_factory=list)
    description: str = ""

    def to_json(self) -> dict:
        return {
            "name": self.name,
            "version": self.version,
            "entry": self.entry,
            "permissions": list(self.permissions),
            "description": self.description,
        }


@dataclass
class PluginInfo:
    name: str
    directory: str
    bundled: bool
    manifest: PluginManifest | None
    error: str | None
    granted: list[str] = field(default_factory=list)

    def to_json(self) -> dict:
        return {
            "name": self.name,
            "directory": self.directory,
            "bundled": self.bundled,
            "manifest": None if self.manifest is None else self.manifest.to_json(),
            "error": self.error,
            "granted": list(self.granted),
        }


def read_manifest(directory: Path, folder: str) -> PluginManifest:
    from src.agents.plugins.permissions import is_known_permission

    path = directory / MANIFEST_FILE
    try:
        raw = path.read_text(encoding="utf-8")
    except OSError as exc:
        raise JobError(f"cannot read {MANIFEST_FILE}: {exc}") from exc
    try:
        data = json.loads(raw)
    except ValueError as exc:
        raise JobError(f"{MANIFEST_FILE} is not valid: {exc}") from exc
    if not isinstance(data, dict):
        raise JobError(f"{MANIFEST_FILE} is not valid: must be an object")
    name = data.get("name")
    version = data.get("version")
    entry = data.get("entry")
    permissions = data.get("permissions", [])
    description = data.get("description", "")
    if not isinstance(name, str) or not isinstance(version, str) or not isinstance(entry, str):
        raise JobError(f"{MANIFEST_FILE} is not valid: name, version and entry must be strings")
    if not isinstance(permissions, list) or any(not isinstance(p, str) for p in permissions):
        raise JobError(f"{MANIFEST_FILE} is not valid: permissions must be a list of strings")
    if not isinstance(description, str):
        description = str(description)
    check_name(name)
    if name != folder:
        raise JobError(f"manifest name `{name}` does not match the folder `{folder}`")
    if not version.strip():
        raise JobError("manifest has no version")
    entry_path = Path(entry)
    plain = (
        bool(entry)
        and not entry_path.is_absolute()
        and all(part not in (".", "..") for part in entry_path.parts)
    )
    if not plain or not entry.endswith(".py"):
        raise JobError(f"entry `{entry}` must be a .py file inside the plugin folder")
    unknown = next((p for p in permissions if not is_known_permission(p)), None)
    if unknown is not None:
        raise JobError(f"unknown permission `{unknown}`")
    return PluginManifest(
        name=name,
        version=version,
        entry=entry,
        permissions=list(permissions),
        description=description,
    )


def _scan(root: Path, *, bundled: bool) -> list[PluginInfo]:
    try:
        entries = list(root.iterdir())
    except FileNotFoundError:
        return []
    except OSError as exc:
        raise JobError(f"cannot read plugins directory: {exc}") from exc
    found: list[PluginInfo] = []
    for entry in entries:
        if not entry.is_dir() or entry.name.startswith("."):
            continue
        if not (entry / MANIFEST_FILE).is_file():
            continue
        name = entry.name
        if not valid_name(name):
            found.append(PluginInfo(
                name=name, directory=str(entry), bundled=bundled,
                manifest=None, error=f"`{name}` is not a valid plugin folder name",
            ))
            continue
        try:
            manifest = read_manifest(entry, name)
        except JobError as exc:
            found.append(PluginInfo(
                name=name, directory=str(entry), bundled=bundled,
                manifest=None, error=str(exc),
            ))
        else:
            found.append(PluginInfo(
                name=name, directory=str(entry), bundled=bundled,
                manifest=manifest, error=None,
            ))
    found.sort(key=lambda item: item.name)
    return found


def discover(user_root: Path | None = None, bundled: Path | None = None) -> list[PluginInfo]:
    """User plugins that do not shadow a bundled name, then the bundled plugins."""
    user_root = plugins_root() if user_root is None else user_root
    bundled = bundled_root() if bundled is None else bundled
    bundled_items = _scan(bundled, bundled=True)
    bundled_names = {item.name for item in bundled_items}
    user: list[PluginInfo] = []
    for item in _scan(user_root, bundled=False):
        if item.name in bundled_names:
            user.append(PluginInfo(
                name=item.name,
                directory=item.directory,
                bundled=False,
                manifest=None,
                error=f"user plugin `{item.name}` shadows a bundled plugin and is refused",
            ))
            continue
        user.append(item)
    return sorted(user + bundled_items, key=lambda item: (item.name, item.bundled))


def plugin_dir(name: str, user_root: Path | None = None, bundled: Path | None = None) -> Path:
    check_name(name)
    matches = [item for item in discover(user_root, bundled) if item.name == name]
    for item in matches:
        if item.error is None:
            return Path(item.directory)
    if matches:
        raise JobError(matches[0].error or f"plugin `{name}` is not installed")
    raise JobError(f"plugin `{name}` is not installed", 404)


def read_entry(root: Path, name: str) -> str:
    """The entry script, refusing anything that resolves outside its folder."""
    check_name(name)
    directory = (root / name).resolve()
    manifest = read_manifest(directory, name)
    entry = (directory / manifest.entry).resolve()
    try:
        entry.relative_to(directory)
    except ValueError as exc:
        raise JobError(f"entry `{manifest.entry}` resolves outside the plugin folder") from exc
    size = entry.stat().st_size
    if size > MAX_ENTRY_BYTES:
        raise JobError(f"entry `{manifest.entry}` is larger than {MAX_ENTRY_BYTES} bytes")
    return entry.read_text(encoding="utf-8")
