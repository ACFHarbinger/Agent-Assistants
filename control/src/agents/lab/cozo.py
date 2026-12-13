"""Cozo index seam for Lab claims (ADR-001: Cozo is a rebuildable index).

This lane does not open a Cozo engine. Control is stdlib-only; pycozo /
cozo-embedded belong in a worker under ``control/src/agents/workers/``, owned
by the knowledge-store lane. Callers may install an :class:`Index`
implementation with :func:`set_index`. The default records upserts in memory
so tests can assert the seam was called.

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
    """In-process stand-in until the knowledge-store lane wires pycozo."""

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
_index: Index = MemoryIndex()


def set_index(index: Index | None) -> None:
    global _index
    with _lock:
        _index = index if index is not None else MemoryIndex()


def index() -> Index:
    with _lock:
        return _index


def schema_text() -> str:
    return SCHEMA_PATH.read_text(encoding="utf-8")
