"""Work items: tasks, projects, areas. Port of ``planner/items.rs``."""

from __future__ import annotations

from math import inf
from uuid import UUID, uuid4

from src.agents.knowledge.errors import constraint, invalid, not_found
from src.agents.knowledge.store import (
    CONCERNS,
    CONTAINS,
    DEPENDS_ON,
    STATUSES as ITEM_STATUSES,
    KnowledgeStore,
    Node,
    WorkItemRow,
)
from src.agents.planner import calendar as cal
from src.agents.planner import graph
from src.agents.planner.calendar import Schedule, schedule_from_json

MAX_PRIORITY = 9
KINDS = ("task", "project", "area")
SUPERTAG = {"task": "Task", "project": "Project", "area": "Area"}


def _fits_under(kind: str, parent: str) -> bool:
    if kind == "area":
        return False
    if kind == "project":
        return parent in ("project", "area")
    return True  # task under anything that is a work item


def _kind_of(store: KnowledgeStore, item_id: UUID) -> str:
    node = store.live_node(item_id)
    if node is None or item_id not in store.work_items or node.node_type not in KINDS:
        raise not_found(f"work item `{item_id}`")
    return node.node_type


def create(
    store: KnowledgeStore,
    kind: str,
    title: str,
    parent: UUID | None,
    priority: int,
    now: float,
) -> dict:
    title = title.strip()
    if not title:
        raise invalid("title is empty")
    if kind not in KINDS:
        raise invalid(f"unknown kind `{kind}`")
    if parent is not None:
        _check_parent(store, kind, parent)
    nid = uuid4()
    store.put_node(
        Node(
            id=nid,
            title=title,
            node_type=kind,
            created_at=now,
            updated_at=now,
            supertags=[SUPERTAG[kind]],
        )
    )
    store.put_work_item(WorkItemRow(node_id=nid, priority=priority))
    store.set_status(nid, "todo", now)
    if parent is not None:
        store.link(parent, nid, CONTAINS, now)
    return get(store, nid)


def _check_parent(store: KnowledgeStore, kind: str, parent: UUID) -> None:
    parent_kind = _kind_of(store, parent)
    if not _fits_under(kind, parent_kind):
        raise constraint(f"a {kind} cannot sit under a {parent_kind}")


def get(store: KnowledgeStore, item_id: UUID) -> dict:
    items = load(store)
    if item_id not in items:
        raise not_found(f"work item `{item_id}`")
    return items[item_id]


def change_status(store: KnowledgeStore, item_id: UUID, status: str, at: float) -> dict:
    if status not in ITEM_STATUSES:
        raise invalid(f"unknown status `{status}`")
    items = load(store)
    if item_id not in items:
        raise not_found(f"work item `{item_id}`")
    if status == "done":
        open_prereqs = [p for p in store.direct_prereqs(item_id) if store.is_open(p)]
        if open_prereqs:
            blockers = [items[p] for p in open_prereqs if p in items]
            blockers.sort(key=_order_key)
            return {"outcome": "blocked", "blockers": blockers}
    store.set_status(item_id, status, at)
    return {"outcome": "applied", "item": get(store, item_id)}


def set_schedule(store: KnowledgeStore, item_id: UUID, schedule: Schedule | None) -> dict:
    _kind_of(store, item_id)
    location = ""
    current = store.live_schedule(item_id)
    if current is not None:
        location = current.location
    cal.put_schedule_locked(store, item_id, schedule, location)
    return get(store, item_id)


def set_priority(store: KnowledgeStore, item_id: UUID, priority: int) -> dict:
    if not 0 <= priority <= MAX_PRIORITY:
        raise invalid(f"priority must be between 0 and {MAX_PRIORITY}")
    _kind_of(store, item_id)
    row = store.work_items[item_id]
    row.priority = priority
    return get(store, item_id)


def move_item(store: KnowledgeStore, item_id: UUID, parent: UUID | None, now: float) -> dict:
    kind = _kind_of(store, item_id)
    if kind == "area" and parent is not None:
        raise constraint("an area has no parent")
    current = store.contains_parent(item_id)
    if (None if current is None else current[1]) == parent:
        return get(store, item_id)
    if parent is not None:
        _check_parent(store, kind, parent)
        if parent == item_id or parent in store.descendants(item_id):
            raise constraint(f"moving {item_id} under {parent} would create a cycle")
    if current is not None:
        store.unlink(current[0])
    if parent is not None:
        store.link(parent, item_id, CONTAINS, now)
    return get(store, item_id)


def add_prerequisite(store: KnowledgeStore, item: UUID, prerequisite: UUID, now: float) -> None:
    _kind_of(store, item)
    _kind_of(store, prerequisite)
    store.link(item, prerequisite, DEPENDS_ON, now)


def remove_prerequisite(store: KnowledgeStore, item: UUID, prerequisite: UUID) -> None:
    for edge in list(store.live_edges()):
        if edge.from_id == item and edge.to_id == prerequisite and edge.edge_type == DEPENDS_ON:
            store.unlink(edge.id)


def list_items(store: KnowledgeStore, filt: dict | None = None) -> list[dict]:
    filt = filt or {}
    kind = filt.get("kind")
    status = filt.get("status")
    parent = filt.get("parent")
    inbox = bool(filt.get("inbox"))
    ready_only = bool(filt.get("ready"))
    blocked_only = bool(filt.get("blocked"))
    due_through = filt.get("due_through")
    linked_note = filt.get("linked_note")
    matching_notes = None
    if linked_note is not None:
        matching_notes = set(store.concerns_to(linked_note))
    items = []
    for item in load(store).values():
        open_ = item["status"] not in ("done", "dropped")
        due = (item["schedule"] or {}).get("due_at") if item["schedule"] else None
        if kind is not None and item["kind"] != kind:
            continue
        if status is not None and item["status"] != status:
            continue
        if parent is not None and item["parent"] != str(parent) and item["parent"] != parent:
            continue
        if parent is not None:
            if item["parent"] is None:
                continue
            if str(item["parent"]) != str(parent):
                continue
        if inbox and not (
            item["parent"] is None
            and item["kind"] == "task"
            and (status is not None or open_)
        ):
            continue
        if ready_only and not (open_ and not item["blocked"]):
            continue
        if blocked_only and not item["blocked"]:
            continue
        if due_through is not None and not (due is not None and due <= due_through):
            continue
        if matching_notes is not None and item["id"] not in {str(x) for x in matching_notes} and UUID(item["id"]) not in matching_notes:
            continue
        items.append(item)
    items.sort(key=_order_key)
    return items


def ready_items(store: KnowledgeStore) -> list[dict]:
    return list_items(store, {"ready": True})


def prerequisites_of(store: KnowledgeStore, item_id: UUID) -> list[dict]:
    _kind_of(store, item_id)
    ids = store.prereq_ids(item_id)
    all_items = load(store)
    items = [all_items[i] for i in ids if i in all_items]
    items.sort(key=_order_key)
    return items


def tree(store: KnowledgeStore, item_id: UUID) -> dict:
    items = load(store)
    by_id = {item["id"]: item for item in items.values()}
    children: dict[str, list[str]] = {}
    for item in by_id.values():
        if item["parent"]:
            children.setdefault(item["parent"], []).append(item["id"])
    seen: set[str] = set()

    def build(nid: str) -> dict | None:
        if nid in seen:
            return None
        seen.add(nid)
        item = by_id.get(nid)
        if item is None:
            return None
        nodes = [build(cid) for cid in children.get(nid, [])]
        nodes = [n for n in nodes if n is not None]
        nodes.sort(key=lambda n: _order_key(n["item"]))
        return {"item": item, "children": nodes}

    root = build(str(item_id))
    if root is None:
        raise not_found(f"work item `{item_id}`")
    return root


def link_note(store: KnowledgeStore, item: UUID, note: UUID, now: float) -> None:
    _kind_of(store, item)
    store.link(item, note, CONCERNS, now)


def unlink_note(store: KnowledgeStore, item: UUID, note: UUID) -> None:
    for edge in list(store.live_edges()):
        if edge.from_id == item and edge.to_id == note and edge.edge_type == CONCERNS:
            store.unlink(edge.id)


def linked_notes(store: KnowledgeStore, item: UUID) -> list[UUID]:
    return store.concerns_from(item)


def dismiss_inbox_item(store: KnowledgeStore, item_id: UUID, now: float) -> dict:
    result = change_status(store, item_id, "dropped", now)
    if result["outcome"] == "applied":
        return result["item"]
    return get(store, item_id)


def approaching_overdue_work(store: KnowledgeStore, now: float, window_seconds: float) -> dict:
    through = now + window_seconds
    all_items = list_items(store, {"due_through": through})
    overdue, approaching = [], []
    for item in all_items:
        if item["status"] in ("done", "dropped"):
            continue
        due = (item["schedule"] or {}).get("due_at")
        if due is None:
            continue
        if due <= now:
            overdue.append(item)
        elif due <= through:
            approaching.append(item)

    def due_key(item: dict) -> float:
        return (item["schedule"] or {}).get("due_at") or 0.0

    overdue.sort(key=due_key)
    approaching.sort(key=due_key)
    return {"overdue": overdue, "approaching": approaching}


def load(store: KnowledgeStore) -> dict[UUID, dict]:
    items: dict[UUID, dict] = {}
    for item_id, row in store.work_items.items():
        node = store.live_node(item_id)
        if node is None or node.node_type not in KINDS:
            continue
        status = store.current_status(item_id) or "todo"
        items[item_id] = {
            "id": str(item_id),
            "title": node.title,
            "kind": node.node_type,
            "status": status,
            "priority": row.priority,
            "parent": None,
            "schedule": None,
            "blocked": False,
            "progress": None,
            "created_at": node.created_at,
            "plan": None,
            "effort": None,
        }
    for item_id, item in items.items():
        parent = store.contains_parent(item_id)
        if parent is not None:
            item["parent"] = str(parent[1])
        sched = store.live_schedule(item_id)
        if sched is not None:
            item["schedule"] = {
                "starts_at": sched.starts_at,
                "ends_at": sched.ends_at,
                "due_at": sched.due_at,
                "all_day": sched.all_day,
                "tz": sched.tz,
            }
    for item_id in graph.blocked(store):
        if item_id in items:
            items[item_id]["blocked"] = True
    for item_id, prog in graph.progress(store).items():
        if item_id in items:
            items[item_id]["progress"] = prog
    return items


def _order_key(item: dict) -> tuple:
    due = inf
    if item.get("schedule") and item["schedule"].get("due_at") is not None:
        due = item["schedule"]["due_at"]
    return (-item["priority"], due, item["title"], item["id"])
