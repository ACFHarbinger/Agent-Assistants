"""Vault file IO, folder watch, and local interchange.

Second-Mind's ``frontend/src-tauri/src/fs/`` holds ICS and Cozo JSON export;
those belong to the planner and graph lanes. This module is the vault-facing
half named in that crate: atomic Markdown writes, a recursive ``.md`` walk that
skips dotfiles and symlinks, SHA-256 digests, and the poll watcher.
"""

from __future__ import annotations

from src.agents.vault.paths import markdown_files, sha256_hex, write_atomic
from src.agents.vault.sync import (
    DEBOUNCE_SECS,
    POLL_INTERVAL_SECS,
    EventBurst,
    VaultWatcher,
    reconcile,
    watcher,
)

__all__ = [
    "DEBOUNCE_SECS",
    "POLL_INTERVAL_SECS",
    "EventBurst",
    "VaultWatcher",
    "markdown_files",
    "reconcile",
    "sha256_hex",
    "watcher",
    "write_atomic",
]
