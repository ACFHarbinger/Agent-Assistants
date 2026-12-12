"""Spatial whiteboard, ``/ca/whiteboard``.

Port of Second-Mind ``frontend/src/whiteboard`` plus the Rust vault sidecar
(``whiteboard_layout_read`` / ``write`` / ``export``). Notes and layouts go
through the knowledge-store interface in ``src.agents.whiteboard.knowledge``.

| Second-Mind | Route |
| --- | --- |
| list ``#Whiteboard`` notes | ``GET /ca/whiteboard`` |
| ``createNode(title, "", "Boards", ["Whiteboard"])`` | ``POST /ca/whiteboard`` ``{title}`` |
| ``getNode`` | ``GET /ca/whiteboard/{id}`` |
| ``updateNode`` (board concerns) | ``PATCH /ca/whiteboard/{id}`` |
| ``whiteboard_layout_read`` | ``GET /ca/whiteboard/{id}/layout`` |
| ``whiteboard_layout_write`` | ``PUT /ca/whiteboard/{id}/layout`` ``{layout}`` |
| ``whiteboard_export_write`` | ``POST /ca/whiteboard/{id}/export`` ``{format, data}`` |
| ``searchNodesFts`` | ``GET /ca/whiteboard/search?query=`` |
| ``getNode`` (palette card) | ``GET /ca/whiteboard/notes/{id}`` |
| ``updateNode`` (relation lists) | ``PATCH /ca/whiteboard/notes/{id}`` |
| ``noteAnchorView`` | ``GET /ca/whiteboard/notes/{id}/anchors`` |
| ``getPaper`` | ``GET /ca/whiteboard/papers/{id}`` |
"""

from __future__ import annotations

import base64
import json

from src.agents import events
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.agents.whiteboard.canvas import parse_layout
from src.agents.whiteboard.knowledge import MAX_LAYOUT_BYTES, open_knowledge
from src.agents.whiteboard.relations import is_board_note, is_relation_kind
from src.shared.errors import JobError
from src.shared.request import Request

BASE = "/ca/whiteboard"
TOPIC = "whiteboard-changed"
LAYOUT_BODY_LIMIT = MAX_LAYOUT_BYTES + 4096
BODY_LIMITS = {
    ("PUT", f"{BASE}/{{id}}/layout"): LAYOUT_BODY_LIMIT,
    ("POST", f"{BASE}/{{id}}/export"): LAYOUT_BODY_LIMIT,
}


def _id(request: Request) -> str:
    return request.args[0] or ""


def _store():
    return open_knowledge()


def _publish(action: str, payload: dict) -> None:
    events.publish(TOPIC, {"action": action, **payload})


def list_boards(_request: Request) -> list[dict]:
    return [note for note in _store().list_notes() if is_board_note(note)]


def create_board(request: Request) -> dict:
    body = b.body(request)
    title = b.text(body, "title").strip()
    if not title:
        raise JobError("title must be a string")
    note = _store().create_note(title, "", "Boards", ["Whiteboard"])
    _publish("create", {"id": note["id"]})
    return note


def get_board(request: Request) -> dict:
    return _store().get_note(_id(request))


def patch_board(request: Request) -> dict:
    body = b.body(request)
    fields: dict = {}
    if "concerns" in body:
        value = body["concerns"]
        if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
            raise JobError("concerns must be a list of strings")
        fields["concerns"] = value
    if "title" in body:
        fields["title"] = b.text(body, "title")
    if not fields:
        raise JobError("nothing to update")
    note = _store().update_note(_id(request), fields)
    _publish("update", {"id": note["id"]})
    return note


def read_layout(request: Request) -> dict:
    layout = _store().read_layout(_id(request))
    return {"layout": None if layout is None else json.loads(layout)}


def write_layout(request: Request) -> dict:
    body = b.body(request)
    layout = body.get("layout")
    if layout is None:
        raise JobError("layout is required")
    try:
        if isinstance(layout, str):
            parse_layout(layout)
            text = layout
        elif isinstance(layout, dict):
            parse_layout(layout)
            text = json.dumps(layout, ensure_ascii=False)
        else:
            raise JobError("layout must be a JSON object or a JSON string")
    except ValueError as err:
        raise JobError(str(err) or "whiteboard layout is not JSON") from err
    board_id = _id(request)
    _store().write_layout(board_id, text)
    _publish("layout", {"id": board_id})
    return {"ok": True}


def export_board(request: Request) -> dict:
    body = b.body(request)
    fmt = b.text(body, "format").strip().lower()
    data = b.text(body, "data")
    try:
        raw = base64.b64decode(data.strip(), validate=False)
    except (ValueError, TypeError) as err:
        raise JobError("export data is not valid base64") from err
    path = _store().write_export(_id(request), fmt, raw)
    _publish("export", {"id": _id(request), "path": path})
    return {"path": path}


def search_notes(request: Request) -> list[dict]:
    query = request.q("query", "") or ""
    return _store().search_notes(query)


def get_note(request: Request) -> dict:
    return _store().get_note(_id(request))


def patch_note(request: Request) -> dict:
    body = b.body(request)
    fields: dict = {}
    for key in ("related", "concerns", "might_unblock"):
        if key not in body:
            continue
        value = body[key]
        if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
            raise JobError(f"{key} must be a list of strings")
        if key != "related" and key != "concerns" and not is_relation_kind(key):
            raise JobError(f"{key} must be a list of strings")
        fields[key] = value
    if "title" in body:
        fields["title"] = b.text(body, "title")
    if "body" in body:
        fields["body"] = b.text(body, "body")
    if "supertags" in body:
        tags = body["supertags"]
        if not isinstance(tags, list) or not all(isinstance(tag, str) for tag in tags):
            raise JobError("supertags must be a list of strings")
        fields["supertags"] = tags
    if not fields:
        raise JobError("nothing to update")
    note = _store().update_note(_id(request), fields)
    _publish("note", {"id": note["id"]})
    return note


def list_anchors(request: Request) -> dict:
    return {"anchors": _store().note_anchors(_id(request)), "unresolved": [], "incoming": []}


def get_paper(request: Request) -> dict:
    paper_id = _id(request)
    return {"id": paper_id, "paper_path": _store().paper_path(paper_id)}


ROUTES = (
    Route("GET", BASE, ANY, list_boards),
    Route("POST", BASE, ANY, create_board),
    Route("GET", f"{BASE}/search", ANY, search_notes),
    Route("GET", f"{BASE}/notes/{{id}}", ANY, get_note),
    Route("PATCH", f"{BASE}/notes/{{id}}", ANY, patch_note),
    Route("GET", f"{BASE}/notes/{{id}}/anchors", ANY, list_anchors),
    Route("GET", f"{BASE}/papers/{{id}}", ANY, get_paper),
    Route("GET", f"{BASE}/{{id}}", ANY, get_board),
    Route("PATCH", f"{BASE}/{{id}}", ANY, patch_board),
    Route("GET", f"{BASE}/{{id}}/layout", ANY, read_layout),
    Route("PUT", f"{BASE}/{{id}}/layout", ANY, write_layout),
    Route("POST", f"{BASE}/{{id}}/export", OVERSEER, export_board),
)
