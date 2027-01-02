"""Vault and Lab protocol operations inside the Cozo worker."""

from __future__ import annotations

import json
import re
import uuid
from typing import Any

from src.agents.workers.knowledge import notes, semantic
from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_str_list, as_uuid
from src.shared.errors import JobError


def _required_id(data: dict[str, Any], key: str = "id") -> str:
    value = data.get(key)
    if not isinstance(value, str) or not value:
        raise JobError(f"{key} must be a non-empty string", 400)
    try:
        uuid.UUID(value)
    except ValueError as exc:
        raise JobError(f"{key} must be a UUID", 400) from exc
    return value


def _note(row: dict[str, Any], search_text: str = "") -> dict[str, Any]:
    return {
        "id": as_uuid(row.get("id")),
        "title": str(row.get("title") or ""),
        "path": str(row.get("path") or ""),
        "node_type": str(row.get("node_type") or "note"),
        "supertags": as_str_list(row.get("supertags")),
        "links": as_str_list(row.get("links")),
        "created_at": as_float(row.get("created_at")),
        "updated_at": as_float(row.get("updated_at")),
        "search_text": search_text,
    }


def _get_note(engine: KnowledgeEngine, note_id: str) -> dict[str, Any] | None:
    row = engine.one(notes.NOTE_GET, {"id": note_id})
    if row is None:
        return None
    found = engine.one("?[text] := *note_search{id: to_uuid($id), text}", {"id": note_id})
    text = str(found.get("text") or "") if found else ""
    return _note(row, text.split("\n", 1)[1] if "\n" in text else text)


def _put_note(engine: KnowledgeEngine, record: dict[str, Any]) -> None:
    note_id = _required_id(record)
    semantic.require_matching_index(engine)
    with engine.write_lock():
        engine.run(
            "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
            "id = to_uuid($id), title = $title, path = $path, created_at = $created, "
            "updated_at = $updated, node_type = $type, supertags = $tags, links = $links "
            ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
            {
                "id": note_id,
                "title": str(record.get("title") or ""),
                "path": str(record.get("path") or ""),
                "created": as_float(record.get("created_at")),
                "updated": as_float(record.get("updated_at")),
                "type": str(record.get("node_type") or "note"),
                "tags": list(record.get("supertags") or []),
                "links": list(record.get("links") or []),
            },
        )
        title = str(record.get("title") or "")
        if "search_text" in record:
            body = str(record.get("search_text") or "")
        else:
            found = engine.one("?[text] := *note_search{id: to_uuid($id), text}", {"id": note_id})
            existing = str(found.get("text") or "") if found else ""
            body = existing.split("\n", 1)[1] if "\n" in existing else existing
        text = f"{title}\n{body}"
        engine.run(
            "?[id, text] := id = to_uuid($id), text = $text :put note_search { id => text }",
            {"id": note_id, "text": text},
        )
    note = _get_note(engine, note_id)
    if note is not None:
        semantic.index_note(engine, {**note, "body": note["search_text"]})


def _list_notes(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    return [_note(row, str(row.get("body") or "")) for row in notes.list_notes(engine)]


def _setting(engine: KnowledgeEngine, data: dict[str, Any], write: bool) -> Any:
    key = str(data.get("key") or "")
    if not key:
        raise JobError("setting key must not be empty", 400)
    if write:
        engine.run(
            "?[key, value] := key = $key, value = $value :put app_setting { key => value }",
            {"key": key, "value": str(data.get("value") or "")},
        )
        return None
    found = engine.one("?[value] := *app_setting{key, value}, key = $key", {"key": key})
    return None if found is None else str(found.get("value") or "")


def _digest(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    note_id = _required_id(data)
    if op == "digest_put":
        engine.run(
            "?[id, sha256] := id = to_uuid($id), sha256 = $sha :put note_digest { id => sha256 }",
            {"id": note_id, "sha": str(data.get("sha256") or "")},
        )
        return None
    if op == "digest_forget":
        engine.run("?[id] := id = to_uuid($id) :rm note_digest { id }", {"id": note_id})
        return None
    found = engine.one("?[sha256] := *note_digest{id, sha256}, id = to_uuid($id)", {"id": note_id})
    return None if found is None else str(found.get("sha256") or "")


def _conflict_row(row: dict[str, Any]) -> dict[str, Any]:
    return {
        "id": as_uuid(row.get("id")),
        "path": str(row.get("path") or ""),
        "mine": str(row.get("mine") or ""),
        "theirs": str(row.get("theirs") or ""),
    }


def _conflict(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    note_id = "" if op == "conflict_list" else _required_id(data)
    if op == "conflict_list":
        return [
            _conflict_row(row)
            for row in engine.rows(
                "?[id, path, mine, theirs] := *vault_conflict{id, path, mine, theirs}"
            )
        ]
    if op == "conflict_put":
        engine.run(
            "?[id, path, mine, theirs] := id = to_uuid($id), path = $path, mine = $mine, theirs = $theirs "
            ":put vault_conflict { id => path, mine, theirs }",
            {
                "id": note_id,
                "path": str(data.get("path") or ""),
                "mine": str(data.get("mine") or ""),
                "theirs": str(data.get("theirs") or ""),
            },
        )
        return None
    if op == "conflict_clear":
        engine.run("?[id] := id = to_uuid($id) :rm vault_conflict { id }", {"id": note_id})
        return None
    found = engine.one(
        "?[id, path, mine, theirs] := *vault_conflict{id, path, mine, theirs}, id = to_uuid($id)",
        {"id": note_id},
    )
    return None if found is None else _conflict_row(found)


def _clear_relation_for_note(
    engine: KnowledgeEngine, relation: str, key: str, note_id: str
) -> None:
    rows = engine.rows(
        f"?[{key}] := *{relation}{{note_id, {key}}}, note_id = to_uuid($id)", {"id": note_id}
    )
    for row in rows:
        engine.run(
            f"?[note_id, {key}] := note_id = to_uuid($id), {key} = $key :rm {relation} {{note_id, {key}}}",
            {"id": note_id, "key": row[key]},
        )


def _anchors(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    note_id = _required_id(data)
    if op == "anchors_clear":
        _clear_relation_for_note(engine, "anchor", "slug", note_id)
        _clear_relation_for_note(engine, "vault_anchor_detail", "slug", note_id)
        return None
    if op == "anchors_put":
        raw_anchors = data.get("anchors") or []
        if not isinstance(raw_anchors, list) or any(
            not isinstance(anchor, dict) for anchor in raw_anchors
        ):
            raise JobError("anchors must be a list of objects", 400)
        prepared = []
        for anchor in raw_anchors:
            try:
                offset = int(anchor.get("offset") or 0)
            except (TypeError, ValueError) as exc:
                raise JobError("anchor offset must be an integer", 400) from exc
            prepared.append({**anchor, "offset": offset})
        with engine.write_lock():
            _anchors(engine, data, "anchors_clear")
            for anchor in prepared:
                params = {
                    "id": note_id,
                    "slug": str(anchor.get("slug") or ""),
                    "kind": str(anchor.get("kind") or ""),
                    "excerpt": str(anchor.get("excerpt") or ""),
                    "starred": bool(anchor.get("starred")),
                    "offset": anchor["offset"],
                    "text": str(anchor.get("text") or ""),
                }
                engine.run(
                    "?[note_id, slug, kind, excerpt] := note_id = to_uuid($id), slug = $slug, kind = $kind, excerpt = $excerpt "
                    ":put anchor { note_id, slug => kind, excerpt }",
                    params,
                )
                engine.run(
                    "?[note_id, slug, starred, offset, text] := note_id = to_uuid($id), slug = $slug, "
                    "starred = $starred, offset = $offset, text = $text "
                    ":put vault_anchor_detail { note_id, slug => starred, offset, text }",
                    params,
                )
        return None
    rows = engine.rows(
        "?[slug, kind, excerpt] := *anchor{note_id, slug, kind, excerpt}, note_id = to_uuid($id)",
        {"id": note_id},
    )
    out = []
    for row in rows:
        detail = (
            engine.one(
                "?[starred, offset, text] := *vault_anchor_detail{note_id, slug, starred, offset, text}, "
                "note_id = to_uuid($id), slug = $slug",
                {"id": note_id, "slug": row["slug"]},
            )
            or {}
        )
        out.append(
            {
                "slug": str(row.get("slug") or ""),
                "kind": str(row.get("kind") or ""),
                "excerpt": str(row.get("excerpt") or ""),
                "starred": bool(detail.get("starred")),
                "offset": int(detail.get("offset") or 0),
                "text": str(detail.get("text") or ""),
            }
        )
    return out


def _card_sources(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    card_id = "" if op in {"card_delete_note", "card_for_note"} else _required_id(data)
    if op in {"card_delete", "card_delete_note"}:
        if op == "card_delete_note":
            rows = engine.rows(
                "?[card_id] := *review_card_source_detail{card_id, note_id}, note_id = to_uuid($id)",
                {"id": _required_id(data, "note_id")},
            )
        else:
            rows = [{"card_id": card_id}]
        with engine.write_lock():
            for row in rows:
                if not row:
                    continue
                engine.run(
                    "?[card_id] := card_id = to_uuid($id) :rm review_card_source { card_id }",
                    {"id": row["card_id"]},
                )
                engine.run(
                    "?[card_id] := card_id = to_uuid($id) :rm review_card_source_detail { card_id }",
                    {"id": row["card_id"]},
                )
        return None
    if op == "card_put":
        now = engine.now()
        status = str(data.get("status") or "in_sync")
        params = {
            "id": card_id,
            "slug": str(data.get("slug") or ""),
            "title": str(data.get("title") or ""),
            "text": str(data.get("text") or ""),
            "unresolved": status == "unresolved",
            "now": now,
        }
        with engine.write_lock():
            engine.run(
                "?[card_id, slug, title, text, unresolved, synced_at] := card_id = to_uuid($id), slug = $slug, "
                "title = $title, text = $text, unresolved = $unresolved, synced_at = $now "
                ":put review_card_source { card_id => slug, title, text, unresolved, synced_at }",
                params,
            )
            engine.run(
                "?[card_id, note_id, status, starred, renamed, edited, previous_slug, previous_title, previous_text] := "
                "card_id = to_uuid($id), note_id = to_uuid($note), status = $status, starred = $starred, renamed = $renamed, "
                "edited = $edited, previous_slug = $previous_slug, previous_title = $previous_title, previous_text = $previous_text "
                ":put review_card_source_detail { card_id => note_id, status, starred, renamed, edited, previous_slug, previous_title, previous_text }",
                {
                    "id": card_id,
                    "note": _required_id(data, "note_id"),
                    "status": status,
                    "starred": bool(data.get("starred", True)),
                    "renamed": bool(data.get("renamed")),
                    "edited": bool(data.get("edited")),
                    "previous_slug": str(data.get("previous_slug") or ""),
                    "previous_title": str(data.get("previous_title") or ""),
                    "previous_text": str(data.get("previous_text") or ""),
                },
            )
        return None
    if op == "card_get":
        rows = engine.rows(
            "?[card_id, note_id] := *review_card_source_detail{card_id, note_id}, card_id = to_uuid($id)",
            {"id": card_id},
        )
    elif op == "card_for_note":
        rows = engine.rows(
            "?[card_id, note_id] := *review_card_source_detail{card_id, note_id}, note_id = to_uuid($id)",
            {"id": _required_id(data, "note_id")},
        )
    else:
        raise JobError(f"unknown card-source operation {op}", 400)
    out = []
    for row in rows:
        found = engine.one(
            "?[slug, title, text, unresolved] := *review_card_source{card_id, slug, title, text, unresolved}, card_id = to_uuid($id)",
            {"id": row["card_id"]},
        )
        detail = engine.one(
            "?[status, starred, renamed, edited, previous_slug, previous_title, previous_text] := "
            "*review_card_source_detail{card_id, status, starred, renamed, edited, previous_slug, previous_title, previous_text}, card_id = to_uuid($id)",
            {"id": row["card_id"]},
        )
        if found and detail:
            out.append(
                {
                    "id": as_uuid(row["card_id"]),
                    "note_id": as_uuid(row["note_id"]),
                    "slug": found["slug"],
                    "title": found["title"],
                    "text": found["text"],
                    **detail,
                }
            )
    return out


def _opt_float(value: object) -> float | None:
    if value is None or value == "":
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise JobError("timestamp must be a number", 400)
    return float(value)


def _opt_int(value: object) -> int | None:
    if value is None or value == "":
        return None
    try:
        return int(value)
    except (TypeError, ValueError) as exc:
        raise JobError("integer field must be an integer", 400) from exc


def _planner_work(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    node_id = _required_id(data, "node_id")
    if op == "planner_work_rm":
        engine.run(
            "?[node_id] := node_id = to_uuid($id) :rm work_item { node_id }", {"id": node_id}
        )
        return None
    engine.run(
        "?[node_id, priority, estimate_min] := node_id = to_uuid($id), priority = $priority, "
        "estimate_min = $estimate :put work_item { node_id => priority, estimate_min }",
        {
            "id": node_id,
            "priority": int(data.get("priority") or 0),
            "estimate": _opt_int(data.get("estimate_min")),
        },
    )
    return None


def _planner_schedule(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    node_id = _required_id(data, "node_id")
    live = bool(data.get("live", True))
    engine.run(
        "?[node_id, vld, starts_at, ends_at, due_at, all_day, tz, location] := "
        "node_id = to_uuid($id), vld = $vld, starts_at = $starts, ends_at = $ends, "
        "due_at = $due, all_day = $all_day, tz = $tz, location = $location "
        ":put schedule { node_id, vld => starts_at, ends_at, due_at, all_day, tz, location }",
        {
            "id": node_id,
            "vld": "ASSERT" if live else "RETRACT",
            "starts": _opt_float(data.get("starts_at")),
            "ends": _opt_float(data.get("ends_at")),
            "due": _opt_float(data.get("due_at")),
            "all_day": bool(data.get("all_day")),
            "tz": str(data.get("tz") or "UTC"),
            "location": str(data.get("location") or ""),
        },
    )
    return None


def _planner_status(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    node_id = _required_id(data, "node_id")
    at = _opt_float(data.get("at"))
    if at is None:
        raise JobError("status time must be a number", 400)
    status = str(data.get("status") or "")
    if not status:
        raise JobError("status must not be empty", 400)
    engine.run(
        "?[node_id, at, status] := node_id = to_uuid($id), at = $at, status = $status "
        ":put status_event { node_id, at => status }",
        {"id": node_id, "at": at, "status": status},
    )
    return None


def _planner_recurrence(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    rec_id = _required_id(data)
    if op == "planner_recurrence_rm":
        with engine.write_lock():
            engine.run("?[id] := id = to_uuid($id) :rm recurrence { id }", {"id": rec_id})
            for row in engine.rows(
                "?[occurrence_key] := *recurrence_exception{recurrence_id, occurrence_key}, "
                "recurrence_id = to_uuid($id)",
                {"id": rec_id},
            ):
                engine.run(
                    "?[recurrence_id, occurrence_key] := recurrence_id = to_uuid($id), "
                    "occurrence_key = $key :rm recurrence_exception { recurrence_id, occurrence_key }",
                    {"id": rec_id, "key": row["occurrence_key"]},
                )
            for row in engine.rows(
                "?[occurrence_key] := *occurrence_log{recurrence_id, occurrence_key}, "
                "recurrence_id = to_uuid($id)",
                {"id": rec_id},
            ):
                engine.run(
                    "?[recurrence_id, occurrence_key] := recurrence_id = to_uuid($id), "
                    "occurrence_key = $key :rm occurrence_log { recurrence_id, occurrence_key }",
                    {"id": rec_id, "key": row["occurrence_key"]},
                )
        return None
    engine.run(
        "?[id, node_id, rrule, dtstart, tz, mode] := id = to_uuid($id), node_id = to_uuid($node), "
        "rrule = $rrule, dtstart = $dtstart, tz = $tz, mode = $mode "
        ":put recurrence { id => node_id, rrule, dtstart, tz, mode }",
        {
            "id": rec_id,
            "node": _required_id(data, "node_id"),
            "rrule": str(data.get("rrule") or ""),
            "dtstart": as_float(data.get("dtstart")),
            "tz": str(data.get("tz") or "UTC"),
            "mode": str(data.get("mode") or "schedule"),
        },
    )
    return None


def _planner_exception(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    rec_id = _required_id(data, "recurrence_id")
    key = str(data.get("occurrence_key") or "")
    if not key:
        raise JobError("occurrence_key must not be empty", 400)
    if op == "planner_exception_rm":
        engine.run(
            "?[recurrence_id, occurrence_key] := recurrence_id = to_uuid($id), "
            "occurrence_key = $key :rm recurrence_exception { recurrence_id, occurrence_key }",
            {"id": rec_id, "key": key},
        )
        return None
    engine.run(
        "?[recurrence_id, occurrence_key, kind, starts_at, ends_at] := "
        "recurrence_id = to_uuid($id), occurrence_key = $key, kind = $kind, "
        "starts_at = $starts, ends_at = $ends "
        ":put recurrence_exception { recurrence_id, occurrence_key => kind, starts_at, ends_at }",
        {
            "id": rec_id,
            "key": key,
            "kind": str(data.get("kind") or ""),
            "starts": _opt_float(data.get("starts_at")),
            "ends": _opt_float(data.get("ends_at")),
        },
    )
    return None


def _planner_occurrence(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    rec_id = _required_id(data, "recurrence_id")
    key = str(data.get("occurrence_key") or "")
    if not key:
        raise JobError("occurrence_key must not be empty", 400)
    if op == "planner_occurrence_rm":
        engine.run(
            "?[recurrence_id, occurrence_key] := recurrence_id = to_uuid($id), "
            "occurrence_key = $key :rm occurrence_log { recurrence_id, occurrence_key }",
            {"id": rec_id, "key": key},
        )
        return None
    at = _opt_float(data.get("at"))
    if at is None:
        raise JobError("occurrence time must be a number", 400)
    engine.run(
        "?[recurrence_id, occurrence_key, outcome, at] := recurrence_id = to_uuid($id), "
        "occurrence_key = $key, outcome = $outcome, at = $at "
        ":put occurrence_log { recurrence_id, occurrence_key => outcome, at }",
        {
            "id": rec_id,
            "key": key,
            "outcome": str(data.get("outcome") or ""),
            "at": at,
        },
    )
    return None


def _planner_pref(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    key = str(data.get("key") or "")
    if not key:
        raise JobError("preference key must not be empty", 400)
    if op == "planner_pref_rm":
        engine.run("?[key] := key = $key :rm planner_preference { key }", {"key": key})
        return None
    engine.run(
        "?[key, value] := key = $key, value = $value :put planner_preference { key => value }",
        {"key": key, "value": str(data.get("value") or "")},
    )
    return None


def _planner_card(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    card_id = _required_id(data)
    engine.run(
        "?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] := "
        "id = to_uuid($id), note_id = to_uuid($note), anchor_slug = $slug, lane = $lane, "
        "starred = $starred, front = $front, back = $back, created_at = $created, "
        "updated_at = $updated "
        ":put review_card { id => note_id, anchor_slug, lane, starred, front, back, "
        "created_at, updated_at }",
        {
            "id": card_id,
            "note": _required_id(data, "note_id"),
            "slug": str(data.get("anchor_slug") or ""),
            "lane": str(data.get("lane") or "recall"),
            "starred": bool(data.get("starred", True)),
            "front": str(data.get("front") or ""),
            "back": str(data.get("back") or ""),
            "created": as_float(data.get("created_at")),
            "updated": as_float(data.get("updated_at")),
        },
    )
    return None


def _planner_state(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    card_id = _required_id(data, "card_id")
    due = _opt_float(data.get("due"))
    if due is None:
        raise JobError("due must be a number", 400)
    engine.run(
        "?[card_id, state, stability, difficulty, due, last_review, reps, lapses, "
        "suspended, buried_until, leech, params] := card_id = to_uuid($id), state = $state, "
        "stability = $stability, difficulty = $difficulty, due = $due, last_review = $last, "
        "reps = $reps, lapses = $lapses, suspended = $suspended, buried_until = $buried, "
        "leech = $leech, params = $params "
        ":put review_card_state { card_id => state, stability, difficulty, due, last_review, "
        "reps, lapses, suspended, buried_until, leech, params }",
        {
            "id": card_id,
            "state": str(data.get("state") or "new"),
            "stability": as_float(data.get("stability")),
            "difficulty": as_float(data.get("difficulty")),
            "due": due,
            "last": _opt_float(data.get("last_review")),
            "reps": int(data.get("reps") or 0),
            "lapses": int(data.get("lapses") or 0),
            "suspended": bool(data.get("suspended")),
            "buried": _opt_float(data.get("buried_until")),
            "leech": bool(data.get("leech")),
            "params": str(data.get("params") or "default"),
        },
    )
    return None


def _planner_log(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    log_id = _required_id(data)
    if op == "planner_log_rm":
        engine.run("?[id] := id = to_uuid($id) :rm review_log { id }", {"id": log_id})
        return None
    at = _opt_float(data.get("at"))
    if at is None:
        raise JobError("review time must be a number", 400)
    engine.run(
        "?[id, card_id, rating, at, state_before, elapsed_days, scheduled_days, "
        "stability, difficulty] := id = to_uuid($id), card_id = to_uuid($card), "
        "rating = $rating, at = $at, state_before = $before, elapsed_days = $elapsed, "
        "scheduled_days = $scheduled, stability = $stability, difficulty = $difficulty "
        ":put review_log { id => card_id, rating, at, state_before, elapsed_days, "
        "scheduled_days, stability, difficulty }",
        {
            "id": log_id,
            "card": _required_id(data, "card_id"),
            "rating": int(data.get("rating") or 0),
            "at": at,
            "before": str(data.get("state_before") or "new"),
            "elapsed": as_float(data.get("elapsed_days")),
            "scheduled": as_float(data.get("scheduled_days")),
            "stability": as_float(data.get("stability")),
            "difficulty": as_float(data.get("difficulty")),
        },
    )
    return None


def _planner_edge(engine: KnowledgeEngine, data: dict[str, Any], op: str) -> Any:
    edge_id = _required_id(data)
    if op == "planner_edge_retract":
        found = engine.one(
            "?[id] := *edge{id @ 'NOW'}, id = to_uuid($id)",
            {"id": edge_id},
        )
        if found is None:
            return None
        engine.run(
            "?[id, vld, from_id, to_id, edge_type, weight, metadata, created_at, note] := "
            "*edge{id, from_id, to_id, edge_type, weight, metadata, created_at, note @ 'NOW'}, "
            "id = to_uuid($id), vld = 'RETRACT' "
            ":put edge { id, vld => from_id, to_id, edge_type, weight, metadata, created_at, note }",
            {"id": edge_id},
        )
        return None
    from_id = _required_id(data, "from_id")
    to_id = _required_id(data, "to_id")
    edge_type = str(data.get("edge_type") or "")
    if not edge_type:
        raise JobError("edge_type must not be empty", 400)
    created = as_float(data.get("created_at"))
    with engine.write_lock():
        existing = engine.one(
            "?[id] := *edge{id, from_id, to_id, edge_type @ 'NOW'}, "
            "from_id = to_uuid($from), to_id = to_uuid($to), edge_type = $t",
            {"from": from_id, "to": to_id, "t": edge_type},
        )
        if existing is not None:
            existing_id = as_uuid(existing.get("id"))
            if existing_id and existing_id != edge_id:
                return {"id": existing_id}
        engine.run(
            "?[id, from_id, to_id, edge_type, created_at] := id = to_uuid($id), "
            "from_id = to_uuid($from), to_id = to_uuid($to), edge_type = $t, created_at = $at "
            ":put edge { id => from_id, to_id, edge_type, created_at }",
            {"id": edge_id, "from": from_id, "to": to_id, "t": edge_type, "at": created},
        )
    return {"id": edge_id}


def _planner_resurface(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    note_id = _required_id(data, "note_id")
    engine.run(
        "?[note_id, last_seen_at, buried_until] := note_id = to_uuid($id), "
        "last_seen_at = $seen, buried_until = $buried "
        ":put review_resurface { note_id => last_seen_at, buried_until }",
        {
            "id": note_id,
            "seen": _opt_float(data.get("last_seen_at")),
            "buried": _opt_float(data.get("buried_until")),
        },
    )
    return None


def _planner_revisit(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    revisit_id = _required_id(data)
    engine.run(
        "?[id, idea_id, target_id, reason, created_at, dismissed_at, buried_until] := "
        "id = to_uuid($id), idea_id = to_uuid($idea), target_id = to_uuid($target), "
        "reason = $reason, created_at = $created, dismissed_at = $dismissed, "
        "buried_until = $buried "
        ":put review_revisit { id => idea_id, target_id, reason, created_at, dismissed_at, "
        "buried_until }",
        {
            "id": revisit_id,
            "idea": _required_id(data, "idea_id"),
            "target": _required_id(data, "target_id"),
            "reason": str(data.get("reason") or ""),
            "created": as_float(data.get("created_at")),
            "dismissed": _opt_float(data.get("dismissed_at")),
            "buried": _opt_float(data.get("buried_until")),
        },
    )
    return None


def _planner_weights(engine: KnowledgeEngine, data: dict[str, Any]) -> Any:
    name = str(data.get("name") or "")
    if not name:
        raise JobError("weight set name must not be empty", 400)
    raw = data.get("weights") or []
    if not isinstance(raw, list):
        raise JobError("weights must be a list", 400)
    engine.run(
        "?[name, weights, updated_at] := name = $name, weights = $weights, updated_at = $at "
        ":put review_parameters { name => weights, updated_at }",
        {
            "name": name,
            "weights": [float(item) for item in raw],
            "at": as_float(data.get("updated_at")),
        },
    )
    return None


def dispatch(engine: KnowledgeEngine, params: dict[str, Any]) -> Any:
    op = str(params.get("op") or "")
    data = params.get("data") or {}
    if not isinstance(data, dict):
        raise JobError("data must be an object", 400)
    if op == "setting_get":
        return _setting(engine, data, False)
    if op == "setting_set":
        return _setting(engine, data, True)
    if op == "note_put":
        return _put_note(engine, data)
    if op == "note_get":
        return _get_note(engine, _required_id(data))
    if op == "note_list":
        return _list_notes(engine)
    if op == "note_retract":
        note_id = _required_id(data)
        with engine.write_lock():
            if _get_note(engine, note_id) is not None:
                notes.delete_note(engine, note_id)
            _digest(engine, data, "digest_forget")
            _conflict(engine, data, "conflict_clear")
            _anchors(engine, data, "anchors_clear")
            _card_sources(engine, {"note_id": note_id}, "card_delete_note")
        return None
    if op == "note_search":
        try:
            raw_limit = data.get("limit")
            limit = 50 if raw_limit is None else int(raw_limit)
        except (TypeError, ValueError) as exc:
            raise JobError("search limit must be an integer", 400) from exc
        if limit < 0 or limit > 1000:
            raise JobError("search limit must be from 0 to 1000", 400)
        if limit == 0:
            return []
        return notes.search_fts(engine, str(data.get("query") or ""), limit=limit)
    if op.startswith("digest_"):
        return _digest(engine, data, op)
    if op.startswith("conflict_"):
        return _conflict(engine, data, op)
    if op.startswith("anchors_"):
        return _anchors(engine, data, op)
    if op.startswith("card_"):
        return _card_sources(engine, data, op)
    if op in {"planner_work_put", "planner_work_rm"}:
        return _planner_work(engine, data, op)
    if op == "planner_schedule_put":
        return _planner_schedule(engine, data)
    if op == "planner_status_put":
        return _planner_status(engine, data)
    if op in {"planner_recurrence_put", "planner_recurrence_rm"}:
        return _planner_recurrence(engine, data, op)
    if op in {"planner_exception_put", "planner_exception_rm"}:
        return _planner_exception(engine, data, op)
    if op in {"planner_occurrence_put", "planner_occurrence_rm"}:
        return _planner_occurrence(engine, data, op)
    if op in {"planner_pref_put", "planner_pref_rm"}:
        return _planner_pref(engine, data, op)
    if op == "planner_card_put":
        return _planner_card(engine, data)
    if op == "planner_state_put":
        return _planner_state(engine, data)
    if op in {"planner_log_put", "planner_log_rm"}:
        return _planner_log(engine, data, op)
    if op in {"planner_edge_put", "planner_edge_retract"}:
        return _planner_edge(engine, data, op)
    if op == "planner_resurface_put":
        return _planner_resurface(engine, data)
    if op == "planner_revisit_put":
        return _planner_revisit(engine, data)
    if op == "planner_weights_put":
        return _planner_weights(engine, data)
    raise JobError(f"unknown vault operation {op}", 400)


def read_query(engine: KnowledgeEngine, params: dict[str, Any]) -> dict:
    script = params.get("script")
    if not isinstance(script, str) or not script.lstrip().startswith("?["):
        raise JobError("query must be a read-only Datalog query", 400)
    options = re.findall(r"(?<![A-Za-z0-9_]):([A-Za-z_][A-Za-z0-9_]*)", script, re.IGNORECASE)
    allowed = {"limit", "offset", "order", "sort", "timeout"}
    if "::" in script or any(option.lower() not in allowed for option in options):
        raise JobError("query must not mutate the knowledge store", 400)
    query_params = params.get("params") or {}
    if not isinstance(query_params, dict):
        raise JobError("query params must be an object", 400)
    return engine.query(script, query_params)


def lab_upsert(engine: KnowledgeEngine, params: dict[str, Any]) -> None:
    kind = str(params.get("kind") or "")
    if kind not in {"claim", "goal", "proposal"}:
        raise JobError("lab index kind must be claim, goal or proposal", 400)
    note_id = str(params.get("id") or "")
    payload = params.get("payload")
    if not note_id or not isinstance(payload, dict):
        raise JobError("lab index needs an id and payload object", 400)
    engine.run(
        f"?[id, payload] := id = $id, payload = $payload :put lab_{kind} {{ id => payload }}",
        {"id": note_id, "payload": json.dumps(payload, sort_keys=True)},
    )
