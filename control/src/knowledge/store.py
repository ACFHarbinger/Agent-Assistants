"""Stdlib client for the Cozo knowledge worker. Other lanes call this.

Control stays standard-library only. pycozo, HNSW and the embedding model run
in ``src.agents.workers.knowledge``. Every method is one JSON-RPC call.

Default database: ``<CA_HOME>/knowledge/store.db``. Pass ``db`` to use another
file, or ``":memory:"`` for a throwaway store (tests).
"""

from __future__ import annotations

from pathlib import Path
from typing import Any

from src.agents import paths, workers

WORKER = "knowledge"
DEFAULT_TIMEOUT = 60.0


def db_path() -> Path:
    return paths.data_root() / "knowledge" / "store.db"


def _db(db: str | Path | None) -> str:
    if db is None:
        path = db_path()
        path.parent.mkdir(parents=True, exist_ok=True)
        return str(path)
    text = str(db)
    if text != ":memory:":
        Path(text).parent.mkdir(parents=True, exist_ok=True)
    return text


def call(
    method: str,
    params: dict[str, Any] | None = None,
    *,
    db: str | Path | None = None,
    timeout: float = DEFAULT_TIMEOUT,
) -> Any:
    payload = dict(params or {})
    payload.setdefault("db", _db(db))
    return workers.call(WORKER, method, payload, timeout=timeout)


# ---- status / migrations -----------------------------------------------------


def status(*, db: str | Path | None = None) -> dict:
    return call("status", db=db)


def migrate(*, db: str | Path | None = None) -> dict:
    return call("migrate", db=db)


# ---- notes -------------------------------------------------------------------


def list_notes(*, node_type: str | None = "note", db: str | Path | None = None) -> list[dict]:
    return call("notes_list", {"node_type": node_type}, db=db)


def get_note(note_id: str, *, db: str | Path | None = None) -> dict:
    return call("notes_get", {"id": note_id}, db=db)


def create_note(
    title: str,
    body: str = "",
    *,
    path: str = "",
    supertags: list[str] | None = None,
    node_type: str = "note",
    note_id: str | None = None,
    db: str | Path | None = None,
) -> dict:
    return call(
        "notes_create",
        {
            "title": title,
            "body": body,
            "path": path,
            "supertags": supertags or [],
            "node_type": node_type,
            "id": note_id,
        },
        db=db,
    )


def update_note(
    note_id: str,
    *,
    title: str | None = None,
    body: str | None = None,
    path: str | None = None,
    supertags: list[str] | None = None,
    db: str | Path | None = None,
) -> dict:
    return call(
        "notes_update",
        {
            "id": note_id,
            "title": title,
            "body": body,
            "path": path,
            "supertags": supertags,
        },
        db=db,
    )


def delete_note(note_id: str, *, db: str | Path | None = None) -> None:
    call("notes_delete", {"id": note_id}, db=db)


# ---- cards -------------------------------------------------------------------


def list_cards(*, note_id: str | None = None, db: str | Path | None = None) -> list[dict]:
    return call("cards_list", {"note_id": note_id}, db=db)


def get_card(card_id: str, *, db: str | Path | None = None) -> dict:
    return call("cards_get", {"id": card_id}, db=db)


def create_card(
    note_id: str,
    front: str,
    back: str = "",
    *,
    anchor_slug: str = "",
    lane: str = "recall",
    card_id: str | None = None,
    db: str | Path | None = None,
) -> dict:
    return call(
        "cards_create",
        {
            "note_id": note_id,
            "front": front,
            "back": back,
            "anchor_slug": anchor_slug,
            "lane": lane,
            "id": card_id,
        },
        db=db,
    )


def update_card(
    card_id: str,
    *,
    front: str | None = None,
    back: str | None = None,
    starred: bool | None = None,
    lane: str | None = None,
    db: str | Path | None = None,
) -> dict:
    return call(
        "cards_update",
        {
            "id": card_id,
            "front": front,
            "back": back,
            "starred": starred,
            "lane": lane,
        },
        db=db,
    )


def delete_card(card_id: str, *, db: str | Path | None = None) -> None:
    call("cards_delete", {"id": card_id}, db=db)


# ---- links / hyperedges ------------------------------------------------------


def vocabulary(*, db: str | Path | None = None) -> list[dict]:
    return call("vocabulary", db=db)


def list_links(node_id: str, *, db: str | Path | None = None) -> dict:
    return call("links_list", {"node_id": node_id}, db=db)


def create_link(from_id: str, to_id: str, edge_type: str, *, db: str | Path | None = None) -> dict:
    return call("links_create", {"from_id": from_id, "to_id": to_id, "edge_type": edge_type}, db=db)


def delete_link(from_id: str, to_id: str, edge_type: str, *, db: str | Path | None = None) -> None:
    call("links_delete", {"from_id": from_id, "to_id": to_id, "edge_type": edge_type}, db=db)


def delete_link_by_id(edge_id: str, *, db: str | Path | None = None) -> None:
    call("links_delete_id", {"id": edge_id}, db=db)


def create_hyperedge(
    member_ids: list[str],
    *,
    title: str = "",
    relation: str = "HYPEREDGE_MEMBER",
    hyperedge_id: str | None = None,
    db: str | Path | None = None,
) -> dict:
    return call(
        "hyperedges_create",
        {
            "member_ids": member_ids,
            "title": title,
            "relation": relation,
            "id": hyperedge_id,
        },
        db=db,
    )


def get_hyperedge(hyperedge_id: str, *, db: str | Path | None = None) -> dict:
    return call("hyperedges_get", {"id": hyperedge_id}, db=db)


def delete_hyperedge(hyperedge_id: str, *, db: str | Path | None = None) -> None:
    call("hyperedges_delete", {"id": hyperedge_id}, db=db)


def neighborhood(node_id: str, *, depth: int = 1, db: str | Path | None = None) -> dict:
    return call("graph", {"node_id": node_id, "depth": depth}, db=db)


# ---- search ------------------------------------------------------------------


def search(query: str, *, db: str | Path | None = None) -> list[dict]:
    return call("search", {"query": query}, db=db)


def search_semantic(query: str, *, limit: int = 10, db: str | Path | None = None) -> list[dict]:
    return call("search_semantic", {"query": query, "limit": limit}, db=db)


def similar_notes(note_id: str, *, k: int = 10, db: str | Path | None = None) -> list[dict]:
    return call("similar_notes", {"id": note_id, "k": k}, db=db)


def reindex(*, db: str | Path | None = None) -> dict:
    return call("reindex", db=db, timeout=120.0)


# ---- native protocol adapters ------------------------------------------------


def vault(
    operation: str, data: dict[str, Any] | None = None, *, db: str | Path | None = None
) -> Any:
    return call("vault", {"op": operation, "data": data if data is not None else {}}, db=db)


def lab_upsert(
    kind: str, note_id: str, payload: dict[str, Any], *, db: str | Path | None = None
) -> None:
    call("lab_upsert", {"kind": kind, "id": note_id, "payload": payload}, db=db)


def query(
    script: str, params: dict[str, Any] | None = None, *, db: str | Path | None = None
) -> dict:
    return call("query", {"script": script, "params": params if params is not None else {}}, db=db)


# ---- today habits ------------------------------------------------------------


def habits_seed(*, db: str | Path | None = None) -> list[dict]:
    return call("habits_seed", db=db)


def habits_load(*, db: str | Path | None = None) -> dict:
    return call("habits_load", db=db)


def habits_checkin(habit_id: str, now: float, done: bool, *, db: str | Path | None = None) -> dict:
    return call(
        "habits_checkin",
        {"habit_id": habit_id, "now": now, "done": done},
        db=db,
    )


def habits_restore(logs: dict[str, Any], *, db: str | Path | None = None) -> dict:
    return call("habits_restore", {"logs": logs}, db=db)


def habits_reset(*, db: str | Path | None = None) -> dict:
    return call("habits_reset", db=db)


# ---- XP award log ------------------------------------------------------------


def xp(operation: str, data: dict[str, Any] | None = None, *, db: str | Path | None = None) -> Any:
    payload = dict(data or {})
    payload["op"] = operation
    return call("xp", payload, db=db)
