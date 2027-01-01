"""Knowledge-store seam. Vault notes talk to this; lane m2 supplies CozoDB."""

from __future__ import annotations

import threading

from src.agents.knowledge.memory import InMemoryKnowledgeStore
from src.agents.knowledge.store import KnowledgeStore
from src.agents.knowledge.types import (
    CardSource,
    IndexedAnchor,
    NoteHit,
    NoteIndex,
    VaultConflict,
)

_lock = threading.Lock()
_store: KnowledgeStore | None = None


def get_store() -> KnowledgeStore:
    """Process-wide store. Tests call :func:`reset` so they do not share notes."""
    global _store
    with _lock:
        if _store is None:
            from src.knowledge.adapters import CozoVaultStore

            _store = CozoVaultStore()
        return _store


def reset() -> KnowledgeStore:
    """Replace the process store with an empty in-memory stub."""
    global _store
    with _lock:
        _store = InMemoryKnowledgeStore()
        return _store


def set_store(store: KnowledgeStore) -> None:
    """Inject a store (tests, and later the Cozo-backed implementation)."""
    global _store
    with _lock:
        _store = store


__all__ = [
    "CardSource",
    "InMemoryKnowledgeStore",
    "IndexedAnchor",
    "KnowledgeStore",
    "NoteHit",
    "NoteIndex",
    "VaultConflict",
    "get_store",
    "reset",
    "set_store",
]
