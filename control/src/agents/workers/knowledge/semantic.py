"""Semantic index (migration 28) and hashed-word or MiniLM embeddings."""

from __future__ import annotations

import hashlib
from typing import Any

from src.agents.workers.knowledge.embedder import current_embedder, current_model_id
from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_uuid
from src.knowledge.embeddings import DIM, has_words, note_text
from src.shared.errors import JobError

SEARCH_EF = 48


def _digest(title: str, body: str, path: str) -> str:
    payload = f"{path}\n{title}\n{body}".encode()
    return hashlib.sha256(payload).hexdigest()


def stored_models(engine: KnowledgeEngine) -> set[str]:
    rows = engine.rows("?[model] := *semantic_index{id, anchor: '', model}")
    return {str(row.get("model") or "") for row in rows}


def require_matching_index(engine: KnowledgeEngine, model_id: str | None = None) -> None:
    """Refuse MiniLM queries against FakeEmbedder rows, and the reverse."""
    wanted = model_id if model_id is not None else current_model_id()
    stored = stored_models(engine)
    mixed = {name for name in stored if name and name != wanted}
    if mixed:
        found = ", ".join(sorted(mixed))
        raise JobError(
            f"semantic index model {found} does not match {wanted}; reindex required",
            409,
        )


def remove_note(engine: KnowledgeEngine, note_id: str) -> None:
    engine.run(
        "?[id, anchor] := *semantic_index{id, anchor}, id = to_uuid($id) "
        ":rm semantic_index { id, anchor }",
        {"id": note_id},
    )


def index_note(engine: KnowledgeEngine, note: dict[str, Any], *, check_mix: bool = True) -> None:
    """Embed a note's title+body into ``semantic_index``. Empty text is stored as kind=empty."""
    embedder = current_embedder()
    if check_mix:
        require_matching_index(engine, embedder.model_id)
    note_id = note["id"]
    text = note_text(str(note.get("title") or ""), str(note.get("body") or ""))
    digest = _digest(
        str(note.get("title") or ""), str(note.get("body") or ""), str(note.get("path") or "")
    )
    kind = "journal" if str(note.get("path") or "").startswith("journal/") else "note"
    if has_words(text):
        vector = embedder.embed(text)
        stored_kind = kind
    else:
        vector = [0.0] * DIM
        vector[0] = 1.0
        stored_kind = "empty"
    now = engine.now()
    remove_note(engine, note_id)
    engine.run(
        "?[id, anchor, kind, digest, model, indexed_at, embedding] := "
        "id = to_uuid($id), anchor = '', kind = $kind, digest = $digest, model = $model, "
        "indexed_at = $now, embedding = $vec "
        ":put semantic_index { id, anchor => kind, digest, model, indexed_at, embedding }",
        {
            "id": note_id,
            "kind": stored_kind,
            "digest": digest,
            "model": embedder.model_id,
            "now": now,
            "vec": vector,
        },
    )


def similar_notes(engine: KnowledgeEngine, note_id: str, k: int = 10) -> list[dict[str, Any]]:
    require_matching_index(engine)
    k = max(1, min(int(k), 50))
    rows = engine.rows(
        "?[other, title, path, dist] := "
        "*semantic_index{id: to_uuid($id), anchor: '', kind, embedding: q}, kind != 'empty', "
        "~semantic_index:notes{id: other | query: q, k: $k, ef: $ef, bind_distance: dist}, "
        "other != to_uuid($id), "
        "*node{id: other, title, path, node_type @ 'NOW'}, node_type = 'note' "
        ":order dist",
        {"id": note_id, "k": k + 1, "ef": max(SEARCH_EF, k * 2)},
    )
    out = []
    for row in rows[:k]:
        dist = as_float(row.get("dist"), 1.0)
        out.append(
            {
                "id": as_uuid(row.get("other")),
                "title": str(row.get("title") or ""),
                "path": str(row.get("path") or ""),
                "similarity": max(0.0, min(1.0, 1.0 - dist)),
            }
        )
    return out


def search_semantic(engine: KnowledgeEngine, query: str, limit: int = 10) -> list[dict[str, Any]]:
    require_matching_index(engine)
    query = query.strip()
    if not query:
        return []
    limit = max(1, min(int(limit), 50))
    if not has_words(query):
        return []
    vector = current_embedder().embed(query)
    rows = engine.rows(
        "?[id, title, path, dist] := "
        "~semantic_index:notes{id | query: vec($q), k: $k, ef: $ef, bind_distance: dist}, "
        "*node{id, title, path, node_type @ 'NOW'}, node_type = 'note' "
        ":order dist",
        {"q": vector, "k": limit, "ef": max(SEARCH_EF, limit * 2)},
    )
    out = []
    for row in rows[:limit]:
        dist = as_float(row.get("dist"), 1.0)
        out.append(
            {
                "id": as_uuid(row.get("id")),
                "title": str(row.get("title") or ""),
                "path": str(row.get("path") or ""),
                "similarity": max(0.0, min(1.0, 1.0 - dist)),
                "score": max(0.0, min(1.0, 1.0 - dist)),
            }
        )
    return out


def reindex(engine: KnowledgeEngine) -> dict[str, Any]:
    from src.agents.workers.knowledge.notes import list_notes

    notes = list_notes(engine, node_type="note")
    indexed = 0
    for note in notes:
        index_note(engine, note, check_mix=False)
        indexed += 1
    live = {note["id"] for note in notes}
    stored = engine.rows("?[id] := *semantic_index{id, anchor: ''}")
    removed = 0
    for row in stored:
        note_id = as_uuid(row.get("id"))
        if note_id not in live:
            remove_note(engine, note_id)
            removed += 1
    return {"indexed": indexed, "removed": removed, "model": current_model_id()}


def coverage(engine: KnowledgeEngine) -> dict[str, Any]:
    from src.agents.workers.knowledge.notes import list_notes

    model_id = current_model_id()
    notes = list_notes(engine, node_type="note")
    indexed = engine.rows(
        "?[id] := *semantic_index{id, anchor: '', kind, model}, kind != 'empty', model = $m",
        {"m": model_id},
    )
    return {"notes": len(notes), "indexed": len(indexed), "model": model_id}
