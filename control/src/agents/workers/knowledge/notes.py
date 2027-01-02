"""Notes (Cozo ``node`` + ``note_search``) and FTS. Vault file IO is another lane."""

from __future__ import annotations

import uuid
from typing import Any

from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_str_list, as_uuid
from src.shared.errors import JobError

NOTE_GET = """?[id, title, path, created_at, updated_at, node_type, supertags, links] :=
     *node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'},
     id = to_uuid($id)"""

NOTE_LIST = """?[id, title, path, created_at, updated_at, node_type, supertags, links] :=
     *node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'}"""


def _note(row: dict[str, Any], body: str = "") -> dict[str, Any]:
    return {
        "id": as_uuid(row.get("id")),
        "title": str(row.get("title") or ""),
        "path": str(row.get("path") or ""),
        "body": body,
        "created_at": as_float(row.get("created_at")),
        "updated_at": as_float(row.get("updated_at")),
        "node_type": str(row.get("node_type") or "note"),
        "supertags": as_str_list(row.get("supertags")),
        "links": as_str_list(row.get("links")),
    }


def _body_of(engine: KnowledgeEngine, note_id: str) -> str:
    found = engine.one("?[text] := *note_search{id: to_uuid($id), text}", {"id": note_id})
    if not found:
        return ""
    text = str(found.get("text") or "")
    # note_search holds "{title}\n{body}"; strip the title line when present.
    if "\n" in text:
        return text.split("\n", 1)[1]
    return text


def _index_search(engine: KnowledgeEngine, note_id: str, title: str, body: str) -> None:
    engine.run(
        "?[id, text] := id = to_uuid($id), text = $text :put note_search { id => text }",
        {"id": note_id, "text": f"{title}\n{body}"},
    )


def get_note(engine: KnowledgeEngine, note_id: str) -> dict[str, Any]:
    row = engine.one(NOTE_GET, {"id": note_id})
    if row is None:
        raise JobError(f"not found: {note_id}", 404)
    return _note(row, _body_of(engine, note_id))


def require_node(engine: KnowledgeEngine, note_id: str) -> None:
    if engine.one("?[id] := *node{id @ 'NOW'}, id = to_uuid($id)", {"id": note_id}) is None:
        raise JobError(f"not found: {note_id}", 404)


def list_notes(engine: KnowledgeEngine, node_type: str | None = "note") -> list[dict[str, Any]]:
    rows = engine.rows(NOTE_LIST)
    out = []
    for row in rows:
        note = _note(row)
        if node_type and note["node_type"] != node_type:
            continue
        note["body"] = _body_of(engine, note["id"])
        out.append(note)
    out.sort(key=lambda n: (n["title"].lower(), n["path"], n["id"]))
    return out


def create_note(
    engine: KnowledgeEngine,
    title: str,
    body: str = "",
    *,
    path: str = "",
    supertags: list[str] | None = None,
    node_type: str = "note",
    note_id: str | None = None,
) -> dict[str, Any]:
    title = title.strip()
    if not title:
        raise JobError("title must be a non-empty string", 400)
    from src.agents.workers.knowledge import semantic

    semantic.require_matching_index(engine)
    note_id = note_id or str(uuid.uuid4())
    now = engine.now()
    tags = list(supertags or [])
    rel = path or f"{note_id}.md"
    with engine.write_lock():
        if engine.one("?[id] := *node{id @ 'NOW'}, id = to_uuid($id)", {"id": note_id}):
            raise JobError(f"node `{note_id}` already exists", 409)
        engine.run(
            "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
            "id = to_uuid($id), title = $title, path = $path, created_at = $created, "
            "updated_at = $updated, node_type = $type, supertags = $tags, links = [] "
            ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
            {
                "id": note_id,
                "title": title,
                "path": rel,
                "created": now,
                "updated": now,
                "type": node_type or "note",
                "tags": tags,
            },
        )
        _index_search(engine, note_id, title, body)
    note = get_note(engine, note_id)
    semantic.index_note(engine, note)
    return get_note(engine, note_id)


def update_note(
    engine: KnowledgeEngine,
    note_id: str,
    *,
    title: str | None = None,
    body: str | None = None,
    path: str | None = None,
    supertags: list[str] | None = None,
) -> dict[str, Any]:
    current = get_note(engine, note_id)
    new_title = current["title"] if title is None else title.strip()
    if not new_title:
        raise JobError("title must be a non-empty string", 400)
    from src.agents.workers.knowledge import semantic

    semantic.require_matching_index(engine)
    new_body = current["body"] if body is None else body
    new_path = current["path"] if path is None else path
    new_tags = current["supertags"] if supertags is None else list(supertags)
    now = engine.now()
    with engine.write_lock():
        engine.run(
            "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
            "id = to_uuid($id), title = $title, path = $path, created_at = $created, "
            "updated_at = $updated, node_type = $type, supertags = $tags, links = $links "
            ":put node { id => title, path, created_at, updated_at, node_type, supertags, links }",
            {
                "id": note_id,
                "title": new_title,
                "path": new_path,
                "created": current["created_at"],
                "updated": now,
                "type": current["node_type"],
                "tags": new_tags,
                "links": current["links"],
            },
        )
        _index_search(engine, note_id, new_title, new_body)
    note = get_note(engine, note_id)
    semantic.index_note(engine, note)
    return get_note(engine, note_id)


def delete_note(engine: KnowledgeEngine, note_id: str) -> None:
    get_note(engine, note_id)
    with engine.write_lock():
        engine.run(
            "?[id, vld, title, path, created_at, updated_at, node_type, supertags, links] := "
            "*node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'}, "
            "id = to_uuid($id), vld = 'RETRACT' "
            ":put node { id, vld => title, path, created_at, updated_at, node_type, supertags, links }",
            {"id": note_id},
        )
        engine.run("?[id] := id = to_uuid($id) :rm note_search { id }", {"id": note_id})
        from src.agents.workers.knowledge import semantic

        semantic.remove_note(engine, note_id)


def search_fts(engine: KnowledgeEngine, query: str, limit: int = 50) -> list[dict[str, Any]]:
    query = query.strip()
    if not query:
        return []
    if limit < 1 or limit > 1000:
        raise JobError("search limit must be from 1 to 1000", 400)
    rows = engine.rows(
        "?[id, title, path, score] := "
        "~note_search:body { id, text | query: $q, k: $limit, bind_score: score }, "
        "*node{id, title, path @ 'NOW'} "
        ":order -score",
        {"q": query, "limit": limit},
    )
    return [
        {
            "id": as_uuid(row.get("id")),
            "title": str(row.get("title") or ""),
            "path": str(row.get("path") or ""),
            "score": as_float(row.get("score")),
        }
        for row in rows
    ]
