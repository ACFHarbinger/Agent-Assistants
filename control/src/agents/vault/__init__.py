"""Markdown vault on disk, file watching, and card sources.

Port of Second-Mind ``frontend/src-tauri/src/vault`` and the vault-facing half
of ``fs``. CozoDB access goes through :mod:`src.agents.knowledge`.
"""

from __future__ import annotations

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
    "backlinks",
    "conflicts",
    "create_node",
    "delete_node",
    "get_node",
    "list_nodes",
    "move_node",
    "reconcile",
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
