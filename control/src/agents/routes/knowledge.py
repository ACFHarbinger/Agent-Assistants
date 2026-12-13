"""Knowledge-store routes, ``/ca/knowledge`` (Second-Mind Cozo graph + embeddings).

Notes, review cards, typed links, star-topology hyperedges, FTS and semantic
search. The Cozo engine runs in the ``knowledge`` worker. Reads are ANY; writes
are ANY (same as memory); reindex is OVERSEER. Writes publish ``hub:knowledge-changed``.
"""

from __future__ import annotations

from src.agents import events
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.knowledge import store
from src.shared.errors import JobError
from src.shared.request import Request

TOPIC = "hub:knowledge-changed"


def _id(request: Request) -> str:
    value = request.args[0] if request.args else ""
    if not value:
        raise JobError("id must be a string", 400)
    return value


def _query_int(request: Request, key: str, default: int, *, low: int, high: int) -> int:
    raw = request.q(key, None)
    if raw is None:
        return default
    if not raw.isascii() or not raw.isdigit():
        raise JobError(f"{key} must be an integer from {low} to {high}", 400)
    value = int(raw)
    if not low <= value <= high:
        raise JobError(f"{key} must be an integer from {low} to {high}", 400)
    return value


def _changed(kind: str, payload: object) -> object:
    events.publish(TOPIC, {"kind": kind, "payload": payload})
    return payload


def status(_request: Request) -> dict:
    return store.status()


def vocabulary(_request: Request) -> list:
    return store.vocabulary()


def list_notes(request: Request) -> list:
    node_type = request.q("node_type", "note")
    return store.list_notes(node_type=node_type or None)


def create_note(request: Request) -> dict:
    data = b.body(request)
    note = store.create_note(
        b.text(data, "title"),
        b.opt_text(data, "body") or "",
        path=b.opt_text(data, "path") or "",
        supertags=_opt_tags(data),
        node_type=b.opt_text(data, "node_type") or "note",
        note_id=b.opt_text(data, "id"),
    )
    return _changed("note", note)


def get_note(request: Request) -> dict:
    return store.get_note(_id(request))


def update_note(request: Request) -> dict:
    data = b.body(request)
    note = store.update_note(
        _id(request),
        title=b.opt_text(data, "title"),
        body=b.opt_text(data, "body"),
        path=b.opt_text(data, "path"),
        supertags=_opt_tags(data, missing_ok=True),
    )
    return _changed("note", note)


def delete_note(request: Request) -> None:
    note_id = _id(request)
    store.delete_note(note_id)
    _changed("note_deleted", {"id": note_id})
    return None


def similar_notes(request: Request) -> list:
    return store.similar_notes(_id(request), k=_query_int(request, "k", 10, low=1, high=50))


def list_cards(request: Request) -> list:
    return store.list_cards(note_id=request.q("note_id", None) or None)


def create_card(request: Request) -> dict:
    data = b.body(request)
    card = store.create_card(
        b.text(data, "note_id"),
        b.text(data, "front"),
        b.opt_text(data, "back") or "",
        anchor_slug=b.opt_text(data, "anchor_slug") or "",
        lane=b.opt_text(data, "lane") or "recall",
        card_id=b.opt_text(data, "id"),
    )
    return _changed("card", card)


def get_card(request: Request) -> dict:
    return store.get_card(_id(request))


def update_card(request: Request) -> dict:
    data = b.body(request)
    starred = data.get("starred") if "starred" in data else None
    if starred is not None and not isinstance(starred, bool):
        raise JobError("starred must be a boolean or null", 400)
    card = store.update_card(
        _id(request),
        front=b.opt_text(data, "front"),
        back=b.opt_text(data, "back"),
        starred=starred,
        lane=b.opt_text(data, "lane"),
    )
    return _changed("card", card)


def delete_card(request: Request) -> None:
    card_id = _id(request)
    store.delete_card(card_id)
    _changed("card_deleted", {"id": card_id})
    return None


def list_links(request: Request) -> dict:
    node_id = request.q("node_id", None)
    if not node_id:
        raise JobError("node_id must be a string", 400)
    return store.list_links(node_id)


def create_link(request: Request) -> dict:
    data = b.body(request)
    edge = store.create_link(b.text(data, "from_id"), b.text(data, "to_id"), b.text(data, "edge_type"))
    return _changed("link", edge)


def delete_link(request: Request) -> None:
    store.delete_link_by_id(_id(request))
    _changed("link_deleted", {"id": _id(request)})
    return None


def create_hyperedge(request: Request) -> dict:
    data = b.body(request)
    members = data.get("member_ids")
    if not isinstance(members, list) or not all(isinstance(item, str) for item in members):
        raise JobError("member_ids must be a list of strings", 400)
    edge = store.create_hyperedge(
        members,
        title=b.opt_text(data, "title") or "",
        relation=b.opt_text(data, "relation") or "",
        hyperedge_id=b.opt_text(data, "id"),
    )
    return _changed("hyperedge", edge)


def get_hyperedge(request: Request) -> dict:
    return store.get_hyperedge(_id(request))


def delete_hyperedge(request: Request) -> None:
    hyperedge_id = _id(request)
    store.delete_hyperedge(hyperedge_id)
    _changed("hyperedge_deleted", {"id": hyperedge_id})
    return None


def neighborhood(request: Request) -> dict:
    node_id = request.q("node_id", None)
    if not node_id:
        raise JobError("node_id must be a string", 400)
    return store.neighborhood(node_id, depth=_query_int(request, "depth", 1, low=1, high=3))


def search(request: Request) -> list:
    return store.search(request.q("query") or "")


def search_semantic(request: Request) -> list:
    return store.search_semantic(
        request.q("query") or "",
        limit=_query_int(request, "limit", 10, low=1, high=50),
    )


def reindex(_request: Request) -> dict:
    return _changed("reindex", store.reindex())


def _opt_tags(data: dict, *, missing_ok: bool = False) -> list[str] | None:
    if "supertags" not in data:
        return [] if not missing_ok else None
    value = data.get("supertags")
    if value is None:
        return [] if not missing_ok else None
    if not isinstance(value, list) or not all(isinstance(tag, str) for tag in value):
        raise JobError("supertags must be a list of strings or null", 400)
    return value


ROUTES = (
    Route("GET", "/ca/knowledge/status", ANY, status),
    Route("GET", "/ca/knowledge/vocabulary", ANY, vocabulary),
    Route("GET", "/ca/knowledge/search/semantic", ANY, search_semantic),
    Route("GET", "/ca/knowledge/search", ANY, search),
    Route("GET", "/ca/knowledge/graph", ANY, neighborhood),
    Route("GET", "/ca/knowledge/notes", ANY, list_notes),
    Route("POST", "/ca/knowledge/notes", ANY, create_note),
    Route("GET", "/ca/knowledge/notes/{id}/similar", ANY, similar_notes),
    Route("GET", "/ca/knowledge/notes/{id}", ANY, get_note),
    Route("PATCH", "/ca/knowledge/notes/{id}", ANY, update_note),
    Route("DELETE", "/ca/knowledge/notes/{id}", ANY, delete_note),
    Route("GET", "/ca/knowledge/cards", ANY, list_cards),
    Route("POST", "/ca/knowledge/cards", ANY, create_card),
    Route("GET", "/ca/knowledge/cards/{id}", ANY, get_card),
    Route("PATCH", "/ca/knowledge/cards/{id}", ANY, update_card),
    Route("DELETE", "/ca/knowledge/cards/{id}", ANY, delete_card),
    Route("GET", "/ca/knowledge/links", ANY, list_links),
    Route("POST", "/ca/knowledge/links", ANY, create_link),
    Route("DELETE", "/ca/knowledge/links/{id}", ANY, delete_link),
    Route("POST", "/ca/knowledge/hyperedges", ANY, create_hyperedge),
    Route("GET", "/ca/knowledge/hyperedges/{id}", ANY, get_hyperedge),
    Route("DELETE", "/ca/knowledge/hyperedges/{id}", ANY, delete_hyperedge),
    Route("POST", "/ca/knowledge/reindex", OVERSEER, reindex),
)
