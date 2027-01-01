"""Markdown vault on disk, file watching, and card sources.

Port of Second-Mind ``frontend/src-tauri/src/vault`` and the vault-facing half
of ``fs``. CozoDB access goes through :mod:`src.agents.knowledge`.
"""

from __future__ import annotations

from src.agents.vault.importer import import_source
from src.agents.vault.mounts import add_mount, list_mounts, refresh_mounts, remove_mount
from src.agents.vault.notes import (
    LOCK,
    TRASH_DIR,
    NodeUpdate,
    Note,
    backlinks,
    create_node,
    delete_node,
    get_node,
    list_nodes,
    move_node,
    resolve_vault_path,
    run_vault,
    search_nodes,
    set_vault_root,
    store,
    update_node,
    vault_root,
)
from src.agents.vault.obsidian import adopt as adopt_obsidian
from src.agents.vault.sync import (
    DEBOUNCE_SECS,
    POLL_INTERVAL_SECS,
    EventBurst,
    ScanReport,
    conflicts,
    reconcile,
    resolve,
    watcher,
)

__all__ = [
    "DEBOUNCE_SECS",
    "LOCK",
    "POLL_INTERVAL_SECS",
    "TRASH_DIR",
    "EventBurst",
    "NodeUpdate",
    "Note",
    "ScanReport",
    "add_mount",
    "adopt_obsidian",
    "backlinks",
    "conflicts",
    "create_node",
    "delete_node",
    "get_node",
    "import_source",
    "list_mounts",
    "list_nodes",
    "move_node",
    "reconcile",
    "refresh_mounts",
    "remove_mount",
    "resolve",
    "resolve_vault_path",
    "run_vault",
    "search_nodes",
    "set_vault_root",
    "store",
    "update_node",
    "vault_root",
    "watcher",
]
