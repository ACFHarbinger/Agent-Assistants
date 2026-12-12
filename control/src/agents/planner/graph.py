"""Typed edges, status log, readiness and progress. Port of ``planner/mod.rs``."""

from __future__ import annotations

from uuid import UUID

from src.agents.knowledge.errors import KnowledgeError
from src.agents.knowledge.store import CONTAINS, KnowledgeStore, OPEN_STATUSES


class Progress(dict):
    """``{"done": float, "total": int}`` plus attribute access."""

    @property
    def done(self) -> float:
        return float(self["done"])

    @property
    def total(self) -> int:
        return int(self["total"])


def progress_dict(done: float, total: int) -> dict:
    return {"done": done, "total": total}


def link(store: KnowledgeStore, from_id: UUID, to_id: UUID, edge_type: str, now: float) -> UUID:
    return store.link(from_id, to_id, edge_type, now)


def unlink(store: KnowledgeStore, edge_id: UUID) -> None:
    store.unlink(edge_id)


def set_status(store: KnowledgeStore, node: UUID, status: str, at: float) -> None:
    store.set_status(node, status, at)


def current_status(store: KnowledgeStore, node: UUID) -> str | None:
    return store.current_status(node)


def prerequisites(store: KnowledgeStore, node: UUID) -> list[UUID]:
    return store.prereq_ids(node)


def ready(store: KnowledgeStore) -> list[UUID]:
    out = []
    for item_id in store.work_items:
        if not store.is_open(item_id):
            continue
        if any(store.is_open(p) for p in store.direct_prereqs(item_id)):
            continue
        out.append(item_id)
    return out


def blocked(store: KnowledgeStore) -> list[UUID]:
    out = []
    for item_id in store.work_items:
        if not store.is_open(item_id):
            continue
        if any(store.is_open(p) for p in store.direct_prereqs(item_id)):
            out.append(item_id)
    return out


def progress(store: KnowledgeStore) -> dict[UUID, dict]:
    """Done leaves over active leaves. Dropped leaves leave the total; a childless
    item scores itself. An item whose leaves are all dropped has no entry."""
    is_parent = {e.from_id for e in store.live_edges() if e.edge_type == CONTAINS}
    result: dict[UUID, dict] = {}
    for item_id in store.work_items:
        leaves: list[tuple[UUID, float]] = []
        if item_id in is_parent:
            for child in store.descendants(item_id):
                if child in is_parent:
                    continue
                status = store.current_status(child)
                if status == "done":
                    leaves.append((child, 1.0))
                elif status in OPEN_STATUSES:
                    leaves.append((child, 0.0))
        else:
            status = store.current_status(item_id)
            if status == "done":
                leaves.append((item_id, 1.0))
            elif status in OPEN_STATUSES:
                leaves.append((item_id, 0.0))
        if not leaves:
            continue
        result[item_id] = progress_dict(sum(v for _, v in leaves), len(leaves))
    return result


def due_count(store: KnowledgeStore, through: float) -> int:
    count = 0
    for item_id in store.work_items:
        if not store.is_open(item_id):
            continue
        schedule = store.live_schedule(item_id)
        if schedule is None or schedule.due_at is None:
            continue
        if schedule.due_at <= through:
            count += 1
    return count


def as_job(err: KnowledgeError):
    return err.job_error()
