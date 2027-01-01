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
        text = f"{record.get('title') or ''}\n{record.get('search_text') or ''}"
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
