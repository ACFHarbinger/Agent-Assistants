"""Planner graph, work items and calendar, ``/ca/planner`` (Second-Mind merge).

Reads are ANY. Writes are OVERSEER. Work items live in the in-memory planner
store (``src.agents.planner.store.open_store``, keyed by ``CA_HOME``) until
they are wired onto the knowledge lane's Cozo engine.
"""

from __future__ import annotations

import time
from uuid import UUID

from src.agents.planner import calendar as cal
from src.agents.planner import ics, items
from src.agents.planner.calendar import schedule_from_json
from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import open_store
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request

ICS_BODY_LIMIT = ics.MAX_BYTES + 65_536


def _run(work):
    try:
        return work(open_store())
    except KnowledgeError as err:
        raise err.job_error() from err


def _uuid(value: str, label: str = "id") -> UUID:
    try:
        return UUID(value)
    except ValueError as exc:
        # Path DELETEs name nothing with ``nope``; the inventory test wants 404
        # ``not found: <id>``. A bad UUID in the path is the same miss.
        raise JobError(f"not found: {value}", 404) from exc


def _now(request: Request, data: dict | None = None) -> float:
    if data is not None and data.get("now") is not None:
        value = b.number_arg(data, "now")
        assert value is not None
        return value
    raw = request.q("now", None)
    if raw:
        try:
            value = float(raw)
        except ValueError as exc:
            raise JobError("now must be a number") from exc
        if value != value or value in (float("inf"), float("-inf")):
            raise JobError("now must be a number")
        return value
    return time.time()


def _opt_uuid_query(request: Request, key: str) -> UUID | None:
    raw = request.q(key, None)
    if not raw:
        return None
    return _uuid(raw, key)


def list_items(request: Request) -> list[dict]:
    filt: dict = {}
    kind = request.q("kind", None)
    if kind:
        filt["kind"] = kind
    status = request.q("status", None)
    if status:
        filt["status"] = status
    parent = _opt_uuid_query(request, "parent")
    if parent is not None:
        filt["parent"] = parent
    if b.query_bool(request, "inbox"):
        filt["inbox"] = True
    if b.query_bool(request, "ready"):
        filt["ready"] = True
    if b.query_bool(request, "blocked"):
        filt["blocked"] = True
    due = request.q("due_through", None)
    if due:
        try:
            filt["due_through"] = float(due)
        except ValueError as exc:
            raise JobError("due_through must be a number") from exc
    linked = _opt_uuid_query(request, "linked_note")
    if linked is not None:
        filt["linked_note"] = linked
    return _run(lambda store: items.list_items(store, filt))


def create_item(request: Request) -> dict:
    data = b.body_of(request)
    kind = b.text_arg(data, "kind")
    title = b.text_arg(data, "title")
    parent_raw = data.get("parent")
    parent = None if parent_raw is None else _uuid(str(parent_raw), "parent")
    priority = b.int_arg(data, "priority", 0, items.MAX_PRIORITY, optional=True) or 0
    now = _now(request, data)
    return _run(lambda store: items.create(store, kind, title, parent, priority, now))


def get_item(request: Request) -> dict:
    item_id = _uuid(request.args[0] or "")
    return _run(lambda store: items.get(store, item_id))


def change_status(request: Request) -> dict:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    status = b.text_arg(data, "status")
    now = _now(request, data)
    return _run(lambda store: items.change_status(store, item_id, status, now))


def set_schedule(request: Request) -> dict:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    schedule = None if data.get("schedule") is None else schedule_from_json(data.get("schedule"))
    return _run(lambda store: items.set_schedule(store, item_id, schedule))


def set_priority(request: Request) -> dict:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    priority = b.int_arg(data, "priority", 0, items.MAX_PRIORITY)
    assert priority is not None
    return _run(lambda store: items.set_priority(store, item_id, priority))


def move_item(request: Request) -> dict:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    parent_raw = data.get("parent")
    parent = None if parent_raw is None else _uuid(str(parent_raw), "parent")
    now = _now(request, data)
    return _run(lambda store: items.move_item(store, item_id, parent, now))


def add_prerequisite(request: Request) -> None:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    prereq = _uuid(str(data.get("prerequisite") or ""), "prerequisite")
    now = _now(request, data)
    _run(lambda store: items.add_prerequisite(store, item_id, prereq, now))


def remove_prerequisite(request: Request) -> None:
    item_id = _uuid(request.args[0] or "")
    prereq = _uuid(request.args[1] or "", "prerequisite")
    _run(lambda store: items.remove_prerequisite(store, item_id, prereq))


def list_prerequisites(request: Request) -> list[dict]:
    item_id = _uuid(request.args[0] or "")
    return _run(lambda store: items.prerequisites_of(store, item_id))


def tree(request: Request) -> dict:
    item_id = _uuid(request.args[0] or "")
    return _run(lambda store: items.tree(store, item_id))


def link_note(request: Request) -> None:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    note_id = _uuid(str(data.get("note_id") or ""), "note_id")
    now = _now(request, data)
    _run(lambda store: items.link_note(store, item_id, note_id, now))


def unlink_note(request: Request) -> None:
    item_id = _uuid(request.args[0] or "")
    note_id = _uuid(request.args[1] or "", "note_id")
    _run(lambda store: items.unlink_note(store, item_id, note_id))


def ready_items(_request: Request) -> list[dict]:
    return _run(items.ready_items)


def calendar_window(request: Request) -> list[dict]:
    start = request.q("from", None)
    end = request.q("to", None)
    if not start or not end:
        raise JobError("from and to are required")
    try:
        from_ = float(start)
        to = float(end)
    except ValueError as exc:
        raise JobError("from and to must be numbers") from exc
    return _run(lambda store: cal.window(store, from_, to))


def create_event(request: Request) -> dict:
    data = b.body_of(request)
    title = b.text_arg(data, "title")
    schedule = schedule_from_json(data.get("schedule"))
    now = _now(request, data)
    event_id = _run(lambda store: cal.create_event(store, title, schedule, now))
    return {"id": str(event_id)}


def set_event_schedule(request: Request) -> None:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    schedule = schedule_from_json(data.get("schedule"))
    _run(lambda store: cal.set_event_schedule(store, item_id, schedule))


def set_recurrence(request: Request) -> dict:
    data = b.body_of(request)
    item_id = _uuid(request.args[0] or "")
    rrule = b.text_arg(data, "rrule")
    mode = b.text_arg(data, "mode") if data.get("mode") is not None else "schedule"
    rid = _run(lambda store: cal.set_recurrence(store, item_id, rrule, mode))
    return {"id": str(rid)}


def clear_recurrence(request: Request) -> None:
    item_id = _uuid(request.args[0] or "")
    _run(lambda store: cal.clear_recurrence(store, item_id))


def set_exception(request: Request) -> None:
    data = b.body_of(request)
    rid = _uuid(request.args[0] or "")
    key = b.text_arg(data, "occurrence_key")
    kind = b.text_arg(data, "kind")
    starts = b.number_arg(data, "starts_at", optional=True)
    ends = b.number_arg(data, "ends_at", optional=True)
    _run(lambda store: cal.set_exception(store, rid, key, kind, starts, ends))


def clear_exception(request: Request) -> None:
    rid = _uuid(request.args[0] or "")
    key = request.q("occurrence_key", None)
    if not key:
        data = b.body_of(request) if request.json else {}
        if data:
            key = b.text_arg(data, "occurrence_key")
    if not key:
        raise JobError("occurrence_key is required")
    _run(lambda store: cal.clear_exception(store, rid, key))


def log_occurrence(request: Request) -> None:
    data = b.body_of(request)
    rid = _uuid(request.args[0] or "")
    key = b.text_arg(data, "occurrence_key")
    outcome = b.text_arg(data, "outcome")
    at = _now(request, data)
    _run(lambda store: cal.log_occurrence(store, rid, key, outcome, at))


def split_series_route(request: Request) -> dict:
    data = b.body_of(request)
    rid = _uuid(request.args[0] or "")
    key = b.text_arg(data, "occurrence_key")
    now = _now(request, data)
    return _run(lambda store: cal.split_recurrence(store, rid, key, now))


def _import_args(request: Request) -> tuple[str | None, str | None, str, float]:
    if request.json:
        data = b.body_of(request)
        path = b.opt_text_arg(data, "path")
        text = b.opt_text_arg(data, "text")
        timezone = b.opt_text_arg(data, "timezone") or "UTC"
        now = _now(request, data)
        return path, text, timezone, now
    path = request.q("path", None)
    text = request.q("text", None)
    timezone = request.q("timezone", None) or "UTC"
    return path, text, timezone, _now(request)


def import_ics(request: Request) -> dict:
    path, text, timezone, now = _import_args(request)
    if bool(path) == bool(text):
        raise JobError("provide exactly one of path or text")

    def work(store):
        if path:
            return ics.import_file(store, path, timezone, now).as_dict()
        assert text is not None
        return ics.import_text(store, text, timezone, now).as_dict()

    return _run(work)


def _export_path(request: Request) -> str | None:
    if request.json:
        data = b.body_of(request)
        return b.opt_text_arg(data, "path")
    return request.q("path", None)


def export_ics(request: Request) -> dict:
    return _export_ics(request, write=False)


def export_ics_file(request: Request) -> dict:
    return _export_ics(request, write=True)


def _export_ics(request: Request, *, write: bool) -> dict:
    path = _export_path(request)
    if path and not write:
        raise JobError("GET export returns ICS text; POST a path to write a file")
    if write and not path:
        raise JobError("path is required")

    def work(store):
        text, report = ics.export_text(store)
        payload = report.as_dict()
        payload["ics"] = text
        if write:
            written = ics.export_file(store, path or "")
            payload["events"] = written.events
            payload["path"] = str(ics.checked_ics_path(path or "", must_exist=True))
        return payload

    return _run(work)


ROUTES = (
    Route("GET", "/ca/planner/items", ANY, list_items),
    Route("POST", "/ca/planner/items", OVERSEER, create_item),
    Route("GET", "/ca/planner/items/{id}", ANY, get_item),
    Route("POST", "/ca/planner/items/{id}/status", OVERSEER, change_status),
    Route("POST", "/ca/planner/items/{id}/schedule", OVERSEER, set_schedule),
    Route("POST", "/ca/planner/items/{id}/priority", OVERSEER, set_priority),
    Route("POST", "/ca/planner/items/{id}/move", OVERSEER, move_item),
    Route("POST", "/ca/planner/items/{id}/prerequisites", OVERSEER, add_prerequisite),
    Route("DELETE", "/ca/planner/items/{id}/prerequisites/{id}", OVERSEER, remove_prerequisite),
    Route("GET", "/ca/planner/items/{id}/prerequisites", ANY, list_prerequisites),
    Route("GET", "/ca/planner/items/{id}/tree", ANY, tree),
    Route("POST", "/ca/planner/items/{id}/notes", OVERSEER, link_note),
    Route("DELETE", "/ca/planner/items/{id}/notes/{id}", OVERSEER, unlink_note),
    Route("GET", "/ca/planner/ready", ANY, ready_items),
    Route("GET", "/ca/planner/calendar", ANY, calendar_window),
    Route("POST", "/ca/planner/events", OVERSEER, create_event),
    Route("POST", "/ca/planner/events/{id}/schedule", OVERSEER, set_event_schedule),
    Route("POST", "/ca/planner/events/{id}/recurrence", OVERSEER, set_recurrence),
    Route("DELETE", "/ca/planner/events/{id}/recurrence", OVERSEER, clear_recurrence),
    Route("POST", "/ca/planner/recurrence/{id}/exceptions", OVERSEER, set_exception),
    Route("DELETE", "/ca/planner/recurrence/{id}/exceptions", OVERSEER, clear_exception),
    Route("POST", "/ca/planner/recurrence/{id}/log", OVERSEER, log_occurrence),
    Route("POST", "/ca/planner/recurrence/{id}/split", OVERSEER, split_series_route),
    Route("GET", "/ca/planner/ics/import", OVERSEER, import_ics),
    Route("POST", "/ca/planner/ics/import", OVERSEER, import_ics),
    Route("GET", "/ca/planner/ics/export", ANY, export_ics),
    Route("POST", "/ca/planner/ics/export", OVERSEER, export_ics_file),
)

BODY_LIMITS = {
    ("POST", "/ca/planner/ics/import"): ICS_BODY_LIMIT,
}
