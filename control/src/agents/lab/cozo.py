"""Cozo index seam for Lab claims (ADR-001: Cozo is a rebuildable index).

Control is stdlib-only; pycozo / cozo-embedded run in the knowledge worker.
The default index is ``src.knowledge.adapters.CozoLabIndex``. Tests may install
an :class:`Index` implementation with :func:`set_index`; :class:`MemoryIndex`
records upserts in memory for assertions.

The migrated Claim supertag schema lives next to this module at
``schemas/018_claim_supertag.cozo``.
"""

from __future__ import annotations

import threading
from pathlib import Path
from typing import Protocol

SCHEMA_PATH = Path(__file__).resolve().parent / "schemas" / "018_claim_supertag.cozo"


class Index(Protocol):
    def upsert_claim(self, report: dict) -> None: ...

    def upsert_goal(self, goal: dict) -> None: ...

    def upsert_proposal(self, proposal: dict) -> None: ...


class MemoryIndex:
    """In-process test double for the Cozo-backed default index."""

    def __init__(self) -> None:
        self.claims: list[dict] = []
        self.goals: list[dict] = []
        self.proposals: list[dict] = []

    def upsert_claim(self, report: dict) -> None:
        self.claims.append(report)

    def upsert_goal(self, goal: dict) -> None:
        self.goals.append(goal)

    def upsert_proposal(self, proposal: dict) -> None:
        self.proposals.append(proposal)


_lock = threading.Lock()
_index: Index | None = None


def set_index(index: Index | None) -> None:
    global _index
    with _lock:
        _index = index


def index() -> Index:
    global _index
    with _lock:
        if _index is None:
            from src.knowledge.adapters import CozoLabIndex

            _index = CozoLabIndex()
        return _index


def schema_text() -> str:
    return SCHEMA_PATH.read_text(encoding="utf-8")
