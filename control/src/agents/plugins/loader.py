"""Load a granted plugin's Python entry and call ``invoke(host, method, params)``."""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

from src.agents.plugins.grants import effective_grants
from src.agents.plugins.host import PluginHost
from src.agents.plugins.manifest import check_name, plugin_dir, read_entry, read_manifest
from src.shared.errors import JobError

_PREFIX = "ca_plugin_"


def load_module(directory: Path, name: str, entry: str):
    path = (directory / entry).resolve()
    try:
        path.relative_to(directory.resolve())
    except ValueError as exc:
        raise JobError(f"entry `{entry}` resolves outside the plugin folder") from exc
    key = f"{_PREFIX}{name}"
    spec = importlib.util.spec_from_file_location(key, path)
    if spec is None or spec.loader is None:
        raise JobError(f"plugin `{name}` entry could not be loaded")
    module = importlib.util.module_from_spec(spec)
    sys.modules[key] = module
    try:
        spec.loader.exec_module(module)
    except Exception as exc:  # plugin code; surface the type, not a path
        raise JobError(f"plugin `{name}` failed to load ({type(exc).__name__})") from exc
    return module


def host_for(name: str, *, user_root=None, bundled=None, store=None, transport=None) -> PluginHost:
    check_name(name)
    directory = plugin_dir(name, user_root, bundled)
    manifest = read_manifest(directory, name)
    granted = effective_grants(manifest, user_root)
    if not granted:
        raise JobError(f"plugin `{name}` has no granted permissions and does not run")
    read_entry(directory.parent, name)  # size / escape checks; directory is the plugin folder
    return PluginHost(
        name, granted, user_root=user_root, bundled=bundled, store=store, transport=transport
    )


def invoke_plugin(
    name: str,
    method: str,
    params: dict | None = None,
    *,
    host: PluginHost | None = None,
    user_root=None,
    bundled=None,
    store=None,
    transport=None,
) -> object:
    params = params or {}
    directory = plugin_dir(name, user_root, bundled)
    manifest = read_manifest(directory, name)
    granted = effective_grants(manifest, user_root)
    if not granted:
        raise JobError(f"plugin `{name}` has no granted permissions and does not run")
    running = host or PluginHost(
        name, granted, user_root=user_root, bundled=bundled, store=store, transport=transport
    )
    read_entry(directory.parent, name)  # size / escape checks; directory is the plugin folder
    module = load_module(directory, name, manifest.entry)
    invoke = getattr(module, "invoke", None)
    if not callable(invoke):
        raise JobError(f"plugin `{name}` has no invoke(host, method, params)")
    try:
        return invoke(running, method, params)
    except JobError:
        raise
    except Exception as exc:
        raise JobError(f"plugin `{name}` failed ({type(exc).__name__}: {exc})") from exc
