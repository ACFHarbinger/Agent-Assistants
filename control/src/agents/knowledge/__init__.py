"""In-memory knowledge graph that mirrors the Second-Mind Cozo schema.

The durable CozoDB backend is a worker (``src.agents.workers.knowledge``); this
module is stdlib-only so planner, recurrence and review can run in control
tests without pycozo. ``open_store()`` is keyed by ``CA_HOME``.
"""

from __future__ import annotations

from src.agents.knowledge.errors import KnowledgeError, constraint, invalid, not_found
from src.agents.knowledge.store import KnowledgeStore, open_store, reset_stores

__all__ = [
    "KnowledgeError",
    "KnowledgeStore",
    "constraint",
    "invalid",
    "not_found",
    "open_store",
    "reset_stores",
]
