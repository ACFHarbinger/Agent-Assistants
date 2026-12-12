"""Typed edges and star-topology hyperedges over the Cozo ``edge`` / ``node`` relations."""

from __future__ import annotations

import uuid
from collections import deque
from typing import Any

from src.agents.workers.knowledge.engine import (
    HYPEREDGE_NODE,
    HYPEREDGE_TYPE,
    V1_EDGE_TYPES,
    KnowledgeEngine,
    as_float,
    as_uuid,
)
from src.agents.workers.knowledge.notes import get_note, require_node
from src.shared.errors import JobError

GRAPH_DEPTH_MAX = 3
GRAPH_NODE_LIMIT = 200


def vocabulary(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[name, description, acyclic, single_parent] := "
        "*edge_type{name, description, acyclic, single_parent}",
    )
    by_name = {str(row.get("name") or ""): row for row in rows}
    out = []
    for name in V1_EDGE_TYPES:
        row = by_name.get(name)
        if row is None:
            continue
        out.append({
            "name": name,
            "description": str(row.get("description") or ""),
            "acyclic": bool(row.get("acyclic")),
            "single_parent": bool(row.get("single_parent")),
        })
    return out


def _view(row: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": as_uuid(row.get("id")),
        "from_id": as_uuid(row.get("from_id")),
        "from_title": str(row.get("from_title") or ""),
        "to_id": as_uuid(row.get("to_id")),
        "to_title": str(row.get("to_title") or ""),
        "edge_type": str(row.get("edge_type") or ""),
        "created_at": as_float(row.get("created_at")),
    }


def find_edge(engine: KnowledgeEngine, from_id: str, to_id: str, edge_type: str) -> dict[str, Any] | None:
    row = engine.one(
        "?[id, from_id, from_title, to_id, to_title, edge_type, created_at] := "
        "*edge{id, from_id, to_id, edge_type, created_at @ 'NOW'}, "
        "from_id = to_uuid($from), to_id = to_uuid($to), edge_type = $t, "
        "*node{id: from_id, title: from_title @ 'NOW'}, "
        "*node{id: to_id, title: to_title @ 'NOW'}",
        {"from": from_id, "to": to_id, "t": edge_type},
    )
    return None if row is None else _view(row)


def list_links(engine: KnowledgeEngine, node_id: str) -> dict[str, Any]:
    require_node(engine, node_id)
    rows = engine.rows(
        "?[id, from_id, from_title, to_id, to_title, edge_type, created_at] := "
        "*edge{id, from_id, to_id, edge_type, created_at @ 'NOW'}, "
        "(from_id == to_uuid($id) || to_id == to_uuid($id)), "
        "*node{id: from_id, title: from_title @ 'NOW'}, "
        "*node{id: to_id, title: to_title @ 'NOW'}",
        {"id": node_id},
    )
    outgoing = []
    incoming = []
    rank = {name: i for i, name in enumerate(V1_EDGE_TYPES)}
    for row in rows:
        view = _view(row)
        if view["from_id"] == node_id:
            outgoing.append(view)
        else:
            incoming.append(view)
    outgoing.sort(key=lambda e: (rank.get(e["edge_type"], 99), e["to_title"], e["to_id"]))
    incoming.sort(key=lambda e: (rank.get(e["edge_type"], 99), e["from_title"], e["from_id"]))
    return {"outgoing": outgoing, "incoming": incoming}


def _check_link(engine: KnowledgeEngine, from_id: str, to_id: str, edge_type: str) -> str | None:
    """Return an existing edge id, or None if the edge may be created."""
    flags = engine.one(
        "?[acyclic, single_parent] := *edge_type{name: $t, acyclic, single_parent}",
        {"t": edge_type},
    )
    if flags is None:
        raise JobError(f"unknown edge type `{edge_type}`", 400)
    existing = find_edge(engine, from_id, to_id, edge_type)
    if existing is not None:
        return existing["id"]
    if flags.get("acyclic"):
        if from_id == to_id:
            raise JobError(f"{edge_type} {from_id} -> {to_id} would create a cycle", 409)
        cycle = engine.one(
            "reach[b] := *edge{from_id: to_uuid($to), to_id: b, edge_type: $t @ 'NOW'} "
            "reach[b] := reach[m], *edge{from_id: m, to_id: b, edge_type: $t @ 'NOW'} "
            "?[b] := reach[b], b = to_uuid($from)",
            {"from": from_id, "to": to_id, "t": edge_type},
        )
        if cycle is not None:
            raise JobError(f"{edge_type} {from_id} -> {to_id} would create a cycle", 409)
    if flags.get("single_parent"):
        parent = engine.one(
            "?[p] := *edge{from_id: p, to_id: to_uuid($to), edge_type: $t @ 'NOW'}",
            {"to": to_id, "t": edge_type},
        )
        if parent is not None:
            raise JobError(
                f"{to_id} already has the {edge_type} parent {as_uuid(parent.get('p'))}", 409,
            )
    return None


def create_link(engine: KnowledgeEngine, from_id: str, to_id: str, edge_type: str) -> dict[str, Any]:
    if from_id == to_id:
        raise JobError("a node cannot be linked to itself", 400)
    require_node(engine, from_id)
    require_node(engine, to_id)
    with engine.write_lock():
        existing = _check_link(engine, from_id, to_id, edge_type)
        if existing is not None:
            return find_edge(engine, from_id, to_id, edge_type) or {"id": existing}
        edge_id = str(uuid.uuid4())
        now = engine.now()
        engine.run(
            "?[id, from_id, to_id, edge_type, created_at] := "
            "id = to_uuid($id), from_id = to_uuid($from), to_id = to_uuid($to), "
            "edge_type = $t, created_at = $now "
            ":put edge { id => from_id, to_id, edge_type, created_at }",
            {"id": edge_id, "from": from_id, "to": to_id, "t": edge_type, "now": now},
        )
    found = find_edge(engine, from_id, to_id, edge_type)
    if found is None:
        raise JobError("edge was not stored", 500)
    return found


def _retract_edge(engine: KnowledgeEngine, edge_id: str) -> None:
    engine.run(
        "?[id, vld, from_id, to_id, edge_type, weight, metadata, created_at, note] := "
        "*edge{id, from_id, to_id, edge_type, weight, metadata, created_at, note @ 'NOW'}, "
        "id = to_uuid($id), vld = 'RETRACT' "
        ":put edge { id, vld => from_id, to_id, edge_type, weight, metadata, created_at, note }",
        {"id": edge_id},
    )


def delete_link(engine: KnowledgeEngine, from_id: str, to_id: str, edge_type: str) -> None:
    found = find_edge(engine, from_id, to_id, edge_type)
    if found is None:
        raise JobError(f"no {edge_type} edge {from_id} -> {to_id}", 404)
    with engine.write_lock():
        _retract_edge(engine, found["id"])


def delete_link_by_id(engine: KnowledgeEngine, edge_id: str) -> None:
    found = engine.one(
        "?[id, from_id, to_id, edge_type] := "
        "*edge{id, from_id, to_id, edge_type @ 'NOW'}, id = to_uuid($id)",
        {"id": edge_id},
    )
    if found is None:
        raise JobError(f"not found: {edge_id}", 404)
    with engine.write_lock():
        _retract_edge(engine, edge_id)


def create_hyperedge(engine: KnowledgeEngine, member_ids: list[str], *, title: str = "",
                     relation: str = HYPEREDGE_TYPE, hyperedge_id: str | None = None) -> dict[str, Any]:
    members = list(dict.fromkeys(member_ids))
    if len(members) < 2:
        raise JobError("a hyperedge needs at least two members", 400)
    for member in members:
        require_node(engine, member)
    hub_id = hyperedge_id or str(uuid.uuid4())
    now = engine.now()
    label = title.strip() or "hyperedge"
    with engine.write_lock():
        engine.run(
            "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
            "id = to_uuid($id), title = $title, path = '', created_at = $now, "
            "updated_at = $now, node_type = $type, supertags = [], links = [] "
            ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
            {"id": hub_id, "title": label, "now": now, "type": HYPEREDGE_NODE},
        )
        for member in members:
            edge_id = str(uuid.uuid4())
            engine.run(
                "?[id, from_id, to_id, edge_type, created_at] := "
                "id = to_uuid($id), from_id = to_uuid($from), to_id = to_uuid($to), "
                "edge_type = $t, created_at = $now "
                ":put edge { id => from_id, to_id, edge_type, created_at }",
                {
                    "id": edge_id,
                    "from": hub_id,
                    "to": member,
                    "t": relation or HYPEREDGE_TYPE,
                    "now": now,
                },
            )
    return get_hyperedge(engine, hub_id)


def get_hyperedge(engine: KnowledgeEngine, hyperedge_id: str) -> dict[str, Any]:
    hub = get_note(engine, hyperedge_id)
    if hub["node_type"] != HYPEREDGE_NODE:
        raise JobError(f"`{hyperedge_id}` is not a hyperedge", 404)
    rows = engine.rows(
        "?[to_id, title, edge_type] := "
        "*edge{from_id: to_uuid($id), to_id, edge_type @ 'NOW'}, "
        "*node{id: to_id, title @ 'NOW'}",
        {"id": hyperedge_id},
    )
    members = [
        {"id": as_uuid(row.get("to_id")), "title": str(row.get("title") or ""),
         "edge_type": str(row.get("edge_type") or HYPEREDGE_TYPE)}
        for row in rows
    ]
    return {
        "id": hub["id"],
        "title": hub["title"],
        "node_type": HYPEREDGE_NODE,
        "members": members,
        "created_at": hub["created_at"],
    }


def delete_hyperedge(engine: KnowledgeEngine, hyperedge_id: str) -> None:
    get_hyperedge(engine, hyperedge_id)
    with engine.write_lock():
        edges = engine.rows(
            "?[id] := *edge{id, from_id: to_uuid($id) @ 'NOW'}",
            {"id": hyperedge_id},
        )
        for row in edges:
            engine.run(
                "?[id, vld, from_id, to_id, edge_type, weight, metadata, created_at, note] := "
                "*edge{id, from_id, to_id, edge_type, weight, metadata, created_at, note @ 'NOW'}, "
                "id = to_uuid($eid), vld = 'RETRACT' "
                ":put edge { id, vld => from_id, to_id, edge_type, weight, metadata, created_at, note }",
                {"eid": as_uuid(row.get("id"))},
            )
        engine.run(
            "?[id, vld, title, path, created_at, updated_at, node_type, supertags, links] := "
            "*node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'}, "
            "id = to_uuid($id), vld = 'RETRACT' "
            ":put node { id, vld => title, path, created_at, updated_at, node_type, supertags, links }",
            {"id": hyperedge_id},
        )


def neighborhood(engine: KnowledgeEngine, node_id: str, depth: int = 1) -> dict[str, Any]:
    require_node(engine, node_id)
    depth = max(1, min(int(depth), GRAPH_DEPTH_MAX))
    hops: dict[str, int] = {node_id: 0}
    frontier: deque[tuple[str, int]] = deque([(node_id, 0)])
    edges: dict[str, dict[str, Any]] = {}
    truncated = False
    while frontier:
        current, d = frontier.popleft()
        if d >= depth:
            continue
        listed = list_links(engine, current)
        for view in listed["outgoing"] + listed["incoming"]:
            edges[view["id"]] = view
            other = view["to_id"] if view["from_id"] == current else view["from_id"]
            if other in hops:
                continue
            if len(hops) >= GRAPH_NODE_LIMIT:
                truncated = True
                continue
            hops[other] = d + 1
            frontier.append((other, d + 1))
    nodes = []
    for nid, hop in hops.items():
        note = get_note(engine, nid)
        note["hops"] = hop
        nodes.append(note)
    nodes.sort(key=lambda n: (n["hops"], n["title"].lower(), n["id"]))
    # Centre first.
    nodes.sort(key=lambda n: 0 if n["id"] == node_id else 1)
    hyperedges = [n for n in nodes if n["node_type"] == HYPEREDGE_NODE]
    return {
        "node_id": node_id,
        "depth": depth,
        "nodes": nodes,
        "edges": sorted(edges.values(), key=lambda e: (e["edge_type"], e["id"])),
        "hyperedges": [{"id": h["id"], "title": h["title"], "member_ids": [
            e["to_id"] for e in edges.values() if e["from_id"] == h["id"]
        ]} for h in hyperedges],
        "total_nodes": len(nodes),
        "node_limit": GRAPH_NODE_LIMIT,
        "truncated": truncated,
    }
