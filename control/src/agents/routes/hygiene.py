"""Graph hygiene routes, ``/ca/hygiene``.

Reads are ANY. Writes that apply a rewrite, dismiss a proposal, or undo a
logged edit are OVERSEER. The stdlib client reads through ``store.query``;
writes call the knowledge worker.
"""

from __future__ import annotations

from src.agents import events
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.knowledge import hygiene
from src.shared.errors import JobError
from src.shared.request import Request

TOPIC = "hub:knowledge-changed"


def _changed(kind: str, payload: object) -> object:
    events.publish(TOPIC, {"kind": kind, "payload": payload})
    return payload


def _id(request: Request) -> str:
    value = request.args[0] if request.args else ""
    if not value:
        raise JobError("id must be a string", 400)
    return value


def list_renames(_request: Request) -> list:
    return hygiene.list_stale_renames()


def record_rename(request: Request) -> object:
    data = b.body(request)
    recorded = hygiene.record_rename(
        b.text(data, "note_id"),
        b.text(data, "old_title"),
        b.text(data, "new_title"),
    )
    return _changed("hygiene_rename", recorded)


def apply_rename(request: Request) -> object:
    data = b.body(request)
    entry = hygiene.apply_rewrite(b.text(data, "note_id"), b.text(data, "old_title"))
    return _changed("hygiene_apply", entry)


def dismiss_rename(request: Request) -> None:
    data = b.body(request)
    hygiene.dismiss_rewrite(b.text(data, "note_id"), b.text(data, "old_title"))
    _changed(
        "hygiene_dismiss", {"note_id": data.get("note_id"), "old_title": data.get("old_title")}
    )


def list_hygiene_log(_request: Request) -> list:
    return hygiene.list_log()


def undo_rename(request: Request) -> object:
    report = hygiene.undo_rewrite(_id(request))
    return _changed("hygiene_undo", report)


def search_dormant(request: Request) -> list:
    return hygiene.search_dormant(request.q("query") or "")


def list_unblock(request: Request) -> list:
    idea_id = request.q("idea_id", None)
    if not idea_id:
        raise JobError("idea_id must be a string", 400)
    return hygiene.list_unblock_suggestions(idea_id)


def dismiss_unblock(request: Request) -> None:
    data = b.body(request)
    hygiene.dismiss_suggestion(
        b.text(data, "idea_id"),
        b.text(data, "to_id"),
        b.opt_text(data, "to_anchor") or "",
    )
    _changed(
        "hygiene_unblock_dismiss",
        {
            "idea_id": data.get("idea_id"),
            "to_id": data.get("to_id"),
            "to_anchor": data.get("to_anchor") or "",
        },
    )


def list_duplicates(_request: Request) -> list:
    return hygiene.list_duplicate_proposals()


def dismiss_duplicate(request: Request) -> None:
    data = b.body(request)
    hygiene.dismiss_duplicate(b.text(data, "a_id"), b.text(data, "b_id"))
    _changed("hygiene_duplicate_dismiss", {"a_id": data.get("a_id"), "b_id": data.get("b_id")})


ROUTES = (
    Route("GET", "/ca/hygiene/renames", ANY, list_renames),
    Route("POST", "/ca/hygiene/renames", OVERSEER, record_rename),
    Route("POST", "/ca/hygiene/renames/apply", OVERSEER, apply_rename),
    Route("POST", "/ca/hygiene/renames/dismiss", OVERSEER, dismiss_rename),
    Route("GET", "/ca/hygiene/log", ANY, list_hygiene_log),
    Route("POST", "/ca/hygiene/log/{id}/undo", OVERSEER, undo_rename),
    Route("GET", "/ca/hygiene/dormant", ANY, search_dormant),
    Route("GET", "/ca/hygiene/unblock", ANY, list_unblock),
    Route("POST", "/ca/hygiene/unblock/dismiss", OVERSEER, dismiss_unblock),
    Route("GET", "/ca/hygiene/duplicates", ANY, list_duplicates),
    Route("POST", "/ca/hygiene/duplicates/dismiss", OVERSEER, dismiss_duplicate),
)
