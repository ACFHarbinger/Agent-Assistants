"""Planner / review graph matching Cozo schemas 002, 003, 012, 021.

``KnowledgeStore`` is the in-memory test double. ``open_store()`` persists
through ``src.knowledge.store`` when the knowledge worker is available, and
falls back to the in-memory store when it is not. Time-travel is assertion
history: ``@ 'NOW'`` is the live row.
"""

from __future__ import annotations

import math
import threading
from dataclasses import dataclass, field
from uuid import UUID, uuid4

from src.agents import paths
from src.agents.planner.errors import constraint, invalid, not_found

CONTAINS = "CONTAINS"
DEPENDS_ON = "DEPENDS_ON"
CONCERNS = "CONCERNS"
PURSUES = "PURSUES"

EDGE_TYPES = {
    CONTAINS: {"acyclic": True, "single_parent": True},
    DEPENDS_ON: {"acyclic": True, "single_parent": False},
    CONCERNS: {"acyclic": False, "single_parent": False},
    PURSUES: {"acyclic": False, "single_parent": False},
}

STATUSES = ("todo", "in_progress", "paused", "done", "dropped")
OPEN_STATUSES = {"todo", "in_progress", "paused"}


@dataclass
class Node:
    id: UUID
    title: str
    node_type: str
    created_at: float
    updated_at: float
    path: str = ""
    supertags: list[str] = field(default_factory=list)
    links: list[str] = field(default_factory=list)
    live: bool = True
    versions: int = 1


@dataclass
class Edge:
    id: UUID
    from_id: UUID
    to_id: UUID
    edge_type: str
    created_at: float
    live: bool = True
    versions: int = 1


@dataclass
class WorkItemRow:
    node_id: UUID
    priority: int = 0
    estimate_min: int | None = None


@dataclass
class ScheduleRow:
    node_id: UUID
    starts_at: float | None = None
    ends_at: float | None = None
    due_at: float | None = None
    all_day: bool = False
    tz: str = "UTC"
    location: str = ""
    live: bool = True
    versions: int = 1


@dataclass
class RecurrenceRow:
    id: UUID
    node_id: UUID
    rrule: str
    dtstart: float
    tz: str = "UTC"
    mode: str = "schedule"


@dataclass
class ExceptionRow:
    recurrence_id: UUID
    occurrence_key: str
    kind: str
    starts_at: float | None = None
    ends_at: float | None = None


@dataclass
class OccurrenceLogRow:
    recurrence_id: UUID
    occurrence_key: str
    outcome: str
    at: float


@dataclass
class ReviewCardRow:
    id: UUID
    note_id: UUID
    anchor_slug: str
    starred: bool
    front: str
    back: str
    created_at: float
    updated_at: float
    lane: str = "recall"


@dataclass
class ReviewStateRow:
    card_id: UUID
    state: str = "new"
    stability: float = 0.0
    difficulty: float = 0.0
    due: float = 0.0
    last_review: float | None = None
    reps: int = 0
    lapses: int = 0
    suspended: bool = False
    buried_until: float | None = None
    leech: bool = False
    params: str = "default"


@dataclass
class ReviewLogRow:
    id: UUID
    card_id: UUID
    rating: int
    at: float
    state_before: str
    elapsed_days: float
    scheduled_days: float
    stability: float
    difficulty: float


@dataclass
class RevisitRow:
    id: UUID
    idea_id: UUID
    target_id: UUID
    reason: str
    created_at: float
    dismissed_at: float | None = None
    buried_until: float | None = None


@dataclass
class ResurfaceRow:
    note_id: UUID
    last_seen_at: float | None = None
    buried_until: float | None = None


class KnowledgeStore:
    """The subset of Cozo relations planner / recurrence / review need."""

    def __init__(self) -> None:
        self._lock = threading.RLock()
        self.nodes: dict[UUID, Node] = {}
        self.edges: dict[UUID, Edge] = {}
        self.work_items: dict[UUID, WorkItemRow] = {}
        self.schedules: dict[UUID, ScheduleRow] = {}
        self.status_events: dict[UUID, list[tuple[float, str]]] = {}
        self.anchors: dict[tuple[UUID, str], str] = {}
        self.recurrences: dict[UUID, RecurrenceRow] = {}
        self.exceptions: dict[tuple[UUID, str], ExceptionRow] = {}
        self.occurrence_logs: dict[tuple[UUID, str], OccurrenceLogRow] = {}
        self.preferences: dict[str, str] = {}
        self.review_cards: dict[UUID, ReviewCardRow] = {}
        self.review_state: dict[UUID, ReviewStateRow] = {}
        self.review_logs: list[ReviewLogRow] = []
        self.review_weights: dict[str, list[float]] = {}
        self.resurface: dict[UUID, ResurfaceRow] = {}
        self.revisits: dict[UUID, RevisitRow] = {}

    # ------------------------------------------------------------------ notes

    def create_note(self, title: str, at: float, note_id: UUID | None = None) -> UUID:
        nid = note_id or uuid4()
        self.nodes[nid] = Node(
            id=nid, title=title, node_type="note", created_at=at, updated_at=at
        )
        return nid

    def put_anchor(self, note_id: UUID, slug: str, excerpt: str) -> None:
        self.anchors[(note_id, slug)] = excerpt

    def note_title(self, note_id: UUID) -> str | None:
        node = self.nodes.get(note_id)
        if node is None or not node.live or node.node_type != "note":
            return None
        return node.title

    def anchor_excerpt(self, note_id: UUID, slug: str) -> str | None:
        return self.anchors.get((note_id, slug))

    def live_notes(self) -> list[Node]:
        return [n for n in self.nodes.values() if n.live and n.node_type == "note"]

    # ------------------------------------------------------------------ edges

    def link(self, from_id: UUID, to_id: UUID, edge_type: str, now: float) -> UUID:
        flags = EDGE_TYPES.get(edge_type)
        if flags is None:
            raise invalid(f"unknown edge type `{edge_type}`")
        for edge in self.live_edges():
            if edge.from_id == from_id and edge.to_id == to_id and edge.edge_type == edge_type:
                return edge.id
        if flags["acyclic"]:
            if from_id == to_id or self._reaches(to_id, from_id, edge_type):
                raise constraint(f"{edge_type} {from_id} -> {to_id} would create a cycle")
        if flags["single_parent"]:
            for edge in self.live_edges():
                if edge.to_id == to_id and edge.edge_type == edge_type:
                    raise constraint(f"{to_id} already has the {edge_type} parent {edge.from_id}")
        eid = uuid4()
        self.edges[eid] = Edge(eid, from_id, to_id, edge_type, now)
        return eid

    def unlink(self, edge_id: UUID) -> None:
        edge = self.edges.get(edge_id)
        if edge is None:
            return
        edge.live = False
        edge.versions += 1

    def live_edges(self) -> list[Edge]:
        return [e for e in self.edges.values() if e.live]

    def _reaches(self, start: UUID, target: UUID, edge_type: str) -> bool:
        seen: set[UUID] = set()
        stack = [start]
        while stack:
            node = stack.pop()
            if node in seen:
                continue
            seen.add(node)
            for edge in self.live_edges():
                if edge.from_id == node and edge.edge_type == edge_type:
                    if edge.to_id == target:
                        return True
                    stack.append(edge.to_id)
        return False

    def contains_children(self, parent: UUID) -> list[UUID]:
        return [e.to_id for e in self.live_edges() if e.from_id == parent and e.edge_type == CONTAINS]

    def contains_parent(self, child: UUID) -> tuple[UUID, UUID] | None:
        for edge in self.live_edges():
            if edge.to_id == child and edge.edge_type == CONTAINS:
                return edge.id, edge.from_id
        return None

    def descendants(self, root: UUID) -> set[UUID]:
        out: set[UUID] = set()
        stack = list(self.contains_children(root))
        while stack:
            node = stack.pop()
            if node in out:
                continue
            out.add(node)
            stack.extend(self.contains_children(node))
        return out

    def prereq_ids(self, node: UUID) -> list[UUID]:
        direct = [e.to_id for e in self.live_edges() if e.from_id == node and e.edge_type == DEPENDS_ON]
        seen: set[UUID] = set()
        stack = list(direct)
        while stack:
            p = stack.pop()
            if p in seen:
                continue
            seen.add(p)
            stack.extend(
                e.to_id for e in self.live_edges() if e.from_id == p and e.edge_type == DEPENDS_ON
            )
        return list(seen)

    def direct_prereqs(self, node: UUID) -> list[UUID]:
        return [e.to_id for e in self.live_edges() if e.from_id == node and e.edge_type == DEPENDS_ON]

    def concerns_from(self, item: UUID) -> list[UUID]:
        return [e.to_id for e in self.live_edges() if e.from_id == item and e.edge_type == CONCERNS]

    def concerns_to(self, note: UUID) -> list[UUID]:
        return [e.from_id for e in self.live_edges() if e.to_id == note and e.edge_type == CONCERNS]

    # ------------------------------------------------------------------ status

    def set_status(self, node: UUID, status: str, at: float) -> None:
        if not math.isfinite(at):
            raise invalid("status time must be finite")
        if status not in STATUSES:
            raise invalid(f"unknown status `{status}`")
        events = self.status_events.setdefault(node, [])
        for when, previous in events:
            if when == at:
                if previous == status:
                    return
                raise constraint("a status event already exists at this time")
        events.append((at, status))

    def current_status(self, node: UUID) -> str | None:
        events = self.status_events.get(node)
        if not events:
            return None
        return max(events, key=lambda e: e[0])[1]

    def is_open(self, node: UUID) -> bool:
        status = self.current_status(node)
        return status is not None and status in OPEN_STATUSES

    # ------------------------------------------------------------------ work items / nodes

    def put_node(self, node: Node) -> None:
        existing = self.nodes.get(node.id)
        if existing is not None:
            node.versions = existing.versions + 1
        self.nodes[node.id] = node

    def retract_node(self, node_id: UUID) -> None:
        node = self.nodes.get(node_id)
        if node is None or not node.live:
            return
        node.live = False
        node.versions += 1

    def put_work_item(self, row: WorkItemRow) -> None:
        self.work_items[row.node_id] = row

    def live_node(self, node_id: UUID) -> Node | None:
        node = self.nodes.get(node_id)
        if node is None or not node.live:
            return None
        return node

    # ------------------------------------------------------------------ schedule / recurrence

    def put_schedule(self, row: ScheduleRow) -> None:
        existing = self.schedules.get(row.node_id)
        if existing is not None:
            row.versions = existing.versions + 1
        self.schedules[row.node_id] = row

    def retract_schedule(self, node_id: UUID) -> None:
        row = self.schedules.get(node_id)
        if row is None or not row.live:
            return
        row.live = False
        row.versions += 1

    def live_schedule(self, node_id: UUID) -> ScheduleRow | None:
        row = self.schedules.get(node_id)
        if row is None or not row.live:
            return None
        return row

    def recurrences_for(self, node_id: UUID) -> list[RecurrenceRow]:
        return [r for r in self.recurrences.values() if r.node_id == node_id]

    def remove_recurrence_for(self, node_id: UUID) -> None:
        drop = [rid for rid, row in self.recurrences.items() if row.node_id == node_id]
        for rid in drop:
            self.recurrences.pop(rid, None)
            for key in [k for k in self.exceptions if k[0] == rid]:
                self.exceptions.pop(key, None)
            for key in [k for k in self.occurrence_logs if k[0] == rid]:
                self.occurrence_logs.pop(key, None)

    def get_preference(self, key: str) -> str | None:
        return self.preferences.get(key)

    def set_preference(self, key: str, value: str) -> None:
        self.preferences[key] = value

    def version_count(self, relation: str, key: UUID) -> int:
        if relation == "node":
            node = self.nodes.get(key)
            return 0 if node is None else node.versions
        if relation == "schedule":
            row = self.schedules.get(key)
            return 0 if row is None else row.versions
        if relation == "edge":
            edge = self.edges.get(key)
            return 0 if edge is None else edge.versions
        return 0


_STORES: dict[str, KnowledgeStore] = {}
_LOCK = threading.Lock()


def open_store() -> KnowledgeStore:
    home = str(paths.data_root())
    with _LOCK:
        store = _STORES.get(home)
        if store is None:
            store = _open_fresh()
            _STORES[home] = store
        return store


def _open_fresh() -> KnowledgeStore:
    try:
        from src.agents.planner.persist import open_persistent
        from src.knowledge.planner_persist import available
    except ImportError:
        return KnowledgeStore()
    if not available():
        return KnowledgeStore()
    return open_persistent()


def reset_stores() -> None:
    with _LOCK:
        _STORES.clear()
