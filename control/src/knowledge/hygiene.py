"""Stdlib client for graph hygiene, dormant search, and duplicate dismissal.

Reads go through ``store.query``. Writes go through ``store.call`` so the
knowledge worker can apply them once ``__main__.py`` dispatches the hygiene
methods. Control stays standard-library only.
"""

from __future__ import annotations

import re
import uuid
from pathlib import Path
from typing import Any

from src.knowledge import store
from src.knowledge.embeddings import DUPLICATE_SIMILARITY, cosine
from src.shared.errors import JobError

_SLUG = re.compile(r"^[A-Za-z0-9][A-Za-z0-9-]*$")
_WORD = re.compile(r"[0-9A-Za-z]+")
_OUTCOME = re.compile(r"(?im)^outcome:\s*(failed|partial|succeeded)\s*$")
_TAG = re.compile(r"(?<![A-Za-z0-9_])#([A-Za-z][A-Za-z0-9_-]*)")
STOPWORDS = frozenset(
    {
        "about",
        "after",
        "again",
        "all",
        "also",
        "and",
        "any",
        "are",
        "because",
        "been",
        "before",
        "being",
        "but",
        "can",
        "cannot",
        "could",
        "did",
        "does",
        "doing",
        "for",
        "from",
        "had",
        "has",
        "have",
        "how",
        "into",
        "its",
        "just",
        "more",
        "most",
        "not",
        "now",
        "once",
        "only",
        "other",
        "our",
        "out",
        "over",
        "same",
        "should",
        "some",
        "such",
        "than",
        "that",
        "the",
        "their",
        "them",
        "then",
        "there",
        "these",
        "they",
        "this",
        "those",
        "through",
        "too",
        "under",
        "until",
        "very",
        "was",
        "were",
        "what",
        "when",
        "where",
        "which",
        "while",
        "who",
        "why",
        "will",
        "with",
        "would",
        "you",
        "your",
    }
)


def _require_id(value: object, key: str) -> str:
    if not isinstance(value, str) or not value:
        raise JobError(f"{key} must be a non-empty string", 400)
    try:
        uuid.UUID(value)
    except ValueError as exc:
        raise JobError(f"{key} must be a UUID", 400) from exc
    return value


def _text(value: object, key: str, *, allow_empty: bool = False) -> str:
    if not isinstance(value, str):
        raise JobError(f"{key} must be a string", 400)
    if not allow_empty and not value:
        raise JobError(f"{key} must be a non-empty string", 400)
    return value


def _uuid(value: object) -> str:
    return "" if value is None else str(value)


def _float(value: object, default: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return default
    return float(value)


def _str_list(value: object) -> list[str]:
    if isinstance(value, list):
        return [str(item) for item in value]
    return []


def _rows(result: object) -> list[dict[str, Any]]:
    if not isinstance(result, dict):
        return []
    headers = result.get("headers")
    raw = result.get("rows")
    if not isinstance(raw, list):
        return []
    names = [str(item) for item in headers] if isinstance(headers, list) else []
    out: list[dict[str, Any]] = []
    for row in raw:
        if isinstance(row, dict):
            out.append(row)
            continue
        if not isinstance(row, list):
            continue
        out.append({names[i]: row[i] if i < len(row) else None for i in range(len(names))})
    return out


def query(
    script: str, params: dict[str, Any] | None = None, *, db: str | Path | None = None
) -> list[dict[str, Any]]:
    return _rows(store.query(script, params, db=db))


def valid_slug(slug: str) -> bool:
    return bool(slug) and _SLUG.fullmatch(slug) is not None


def same_title(left: str, right: str) -> bool:
    return left.lower() == right.lower()


def wikilink_targets(body: str) -> list[str]:
    targets: list[str] = []
    rest = body
    while True:
        start = rest.find("[[")
        if start < 0:
            break
        after = rest[start + 2 :]
        end = after.find("]]")
        if end < 0:
            break
        inner = after[:end]
        target = inner.split("|", 1)[0]
        if "#^" in target:
            target = target.split("#^", 1)[0]
        else:
            target = target.split("#", 1)[0]
        target = target.strip()
        if target:
            targets.append(target)
        rest = after[end + 2 :]
    return targets


def terms(text: str) -> set[str]:
    found: set[str] = set()
    for word in _WORD.findall(text):
        token = word.lower()
        if len(token) < 3 or token in STOPWORDS:
            continue
        if len(token) > 4 and token.endswith("s") and not token.endswith("ss"):
            token = token[:-1]
        found.add(token)
    return found


def _body_of(title: str, text: str) -> str:
    prefix = f"{title}\n"
    if text.startswith(prefix):
        return text[len(prefix) :]
    if "\n" in text:
        return text.split("\n", 1)[1]
    return text


def list_note_rows(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    nodes = query(
        "?[id, title, path, node_type, supertags, links] := "
        "*node{id, title, path, node_type, supertags, links @ 'NOW'}",
        db=db,
    )
    bodies = {
        _uuid(row.get("id")): str(row.get("text") or "")
        for row in query("?[id, text] := *note_search{id, text}", db=db)
    }
    out = []
    for row in nodes:
        note_id = _uuid(row.get("id"))
        title = str(row.get("title") or "")
        body = _body_of(title, bodies.get(note_id, ""))
        links = _str_list(row.get("links")) or wikilink_targets(body)
        out.append(
            {
                "id": note_id,
                "title": title,
                "path": str(row.get("path") or ""),
                "node_type": str(row.get("node_type") or "note"),
                "supertags": _str_list(row.get("supertags")),
                "links": links,
                "body": body,
            }
        )
    return out


def _title_taken(notes_rows: list[dict[str, Any]], renamed: str, title: str) -> bool:
    return any(note["id"] != renamed and same_title(note["title"], title) for note in notes_rows)


def linking_notes(notes_rows: list[dict[str, Any]], title: str) -> list[dict[str, str]]:
    found = []
    for note in notes_rows:
        names = list(note.get("links") or []) + wikilink_targets(str(note.get("body") or ""))
        if any(same_title(link, title) for link in names):
            found.append({"id": note["id"], "title": note["title"]})
    return found


def list_stale_renames(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    rows = query(
        "?[note_id, old_title, new_title, renamed_at, dismissed] := "
        "*hygiene_rename{note_id, old_title, new_title, renamed_at, dismissed}, "
        "dismissed == false",
        db=db,
    )
    notes_rows = list_note_rows(db=db)
    by_id = {note["id"]: note for note in notes_rows}
    proposals = []
    for row in rows:
        note_id = _uuid(row.get("note_id"))
        current = by_id.get(note_id)
        if current is None or current["node_type"] != "note":
            continue
        old_title = str(row.get("old_title") or "")
        new_title = current["title"]
        if same_title(old_title, new_title) or _title_taken(notes_rows, note_id, old_title):
            continue
        linked = linking_notes(notes_rows, old_title)
        if not linked:
            continue
        proposals.append(
            {
                "note_id": note_id,
                "old_title": old_title,
                "new_title": new_title,
                "renamed_at": _float(row.get("renamed_at")),
                "notes": linked,
            }
        )
    proposals.sort(key=lambda item: item["renamed_at"], reverse=True)
    return proposals


def record_rename(
    note_id: str, old_title: str, new_title: str, *, db: str | Path | None = None
) -> Any:
    return store.call(
        "hygiene_record",
        {
            "note_id": _require_id(note_id, "note_id"),
            "old_title": _text(old_title, "old_title"),
            "new_title": _text(new_title, "new_title"),
        },
        db=db,
    )


def apply_rewrite(note_id: str, old_title: str, *, db: str | Path | None = None) -> Any:
    return store.call(
        "hygiene_apply",
        {
            "note_id": _require_id(note_id, "note_id"),
            "old_title": _text(old_title, "old_title"),
        },
        db=db,
    )


def dismiss_rewrite(note_id: str, old_title: str, *, db: str | Path | None = None) -> None:
    store.call(
        "hygiene_dismiss",
        {
            "note_id": _require_id(note_id, "note_id"),
            "old_title": _text(old_title, "old_title"),
        },
        db=db,
    )


def list_log(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    rows = query(
        "?[id, at, action, note_id, automatic, summary, undone] := "
        "*hygiene_log{id, at, action, note_id, automatic, summary, undone}",
        db=db,
    )
    entries = []
    for row in rows:
        summary = row.get("summary") if isinstance(row.get("summary"), dict) else {}
        entries.append(
            {
                "id": _uuid(row.get("id")),
                "at": _float(row.get("at")),
                "action": str(row.get("action") or ""),
                "note_id": _uuid(row.get("note_id")),
                "automatic": bool(row.get("automatic")),
                "old_title": str(summary.get("old_title") or ""),
                "new_title": str(summary.get("new_title") or ""),
                "touched": list(summary.get("touched") or []),
                "skipped": list(summary.get("skipped") or []),
                "undone": bool(row.get("undone")),
            }
        )
    entries.sort(key=lambda item: item["at"], reverse=True)
    return entries[:50]


def undo_rewrite(log_id: str, *, db: str | Path | None = None) -> Any:
    return store.call("hygiene_undo", {"id": _require_id(log_id, "id")}, db=db)


def _has_tag(note: dict[str, Any], tag: str) -> bool:
    wanted = tag.lower()
    if any(str(item).lower() == wanted for item in note.get("supertags") or []):
        return True
    return any(found.lower() == wanted for found in _TAG.findall(str(note.get("body") or "")))


def _outcome_of(note: dict[str, Any], *, db: str | Path | None = None) -> str:
    rows = query(
        "?[outcome] := *research_note{note_id: to_uuid($id), outcome}",
        {"id": note["id"]},
        db=db,
    )
    if rows and rows[0].get("outcome"):
        return str(rows[0].get("outcome") or "")
    match = _OUTCOME.search(str(note.get("body") or ""))
    return match.group(1).lower() if match else ""


def _limitations_from_body(note: dict[str, Any]) -> list[dict[str, Any]]:
    body = str(note.get("body") or "")
    found: list[dict[str, Any]] = []
    position = 0
    for block in re.split(r"\n\s*\n", body):
        if "#limitation" not in block.lower():
            continue
        slug = ""
        for token in block.split():
            if token.startswith("^") and valid_slug(token[1:]):
                slug = token[1:]
        sentence = " ".join(
            word
            for word in block.replace("\n", " ").split()
            if word.lower() != "#limitation" and not (word.startswith("^") and valid_slug(word[1:]))
        ).strip()
        if not sentence:
            continue
        found.append(
            {
                "note_id": note["id"],
                "note_title": note["title"],
                "note_path": note["path"],
                "slug": slug,
                "sentence": sentence,
                "position": position,
            }
        )
        position += 1
    return found


def dormant_limitations(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    notes_rows = [note for note in list_note_rows(db=db) if note["node_type"] == "note"]
    by_id = {note["id"]: note for note in notes_rows}
    indexed = query(
        "?[note_id, slug, sentence, one_sentence, position] := "
        "*limitation{note_id, slug, sentence, one_sentence, position}",
        db=db,
    )
    rows: list[dict[str, Any]] = []
    if indexed:
        for row in indexed:
            if row.get("one_sentence") is False:
                continue
            note = by_id.get(_uuid(row.get("note_id")))
            if note is None:
                continue
            sentence = str(row.get("sentence") or "").strip()
            if not sentence:
                continue
            rows.append(
                {
                    "note_id": note["id"],
                    "note_title": note["title"],
                    "note_path": note["path"],
                    "slug": str(row.get("slug") or ""),
                    "sentence": sentence,
                    "position": int(row.get("position") or 0),
                    "outcome": _outcome_of(note, db=db),
                }
            )
    else:
        for note in notes_rows:
            for item in _limitations_from_body(note):
                item["outcome"] = _outcome_of(note, db=db)
                rows.append(item)
    kept = []
    for row in rows:
        note = by_id.get(row["note_id"])
        if note is None or not _has_tag(note, "Experiment"):
            continue
        if row.get("outcome") not in {"failed", "partial"}:
            continue
        kept.append(row)
    kept.sort(key=lambda item: (item["note_title"], item["note_id"], item["position"]))
    return kept


def search_dormant(query_text: str = "", *, db: str | Path | None = None) -> list[dict[str, Any]]:
    wanted = terms(query_text)
    hits = []
    for limitation in dormant_limitations(db=db):
        if not wanted:
            hits.append({"limitation": limitation, "score": 0.0})
            continue
        own = terms(f"{limitation['sentence']} {limitation['note_title']}")
        shared = len(wanted & own)
        if shared:
            hits.append({"limitation": limitation, "score": shared / len(wanted)})
    hits.sort(
        key=lambda item: (
            -item["score"],
            item["limitation"]["note_title"],
            item["limitation"]["slug"],
        )
    )
    return hits


def _enough(shared: int, limitation: set[str]) -> bool:
    return bool(limitation) and shared >= min(len(limitation), 2)


def list_unblock_suggestions(idea_id: str, *, db: str | Path | None = None) -> list[dict[str, Any]]:
    idea_id = _require_id(idea_id, "idea_id")
    notes_rows = {note["id"]: note for note in list_note_rows(db=db)}
    idea = notes_rows.get(idea_id)
    if idea is None:
        raise JobError(f"not found: {idea_id}", 404)
    dormant = [row for row in dormant_limitations(db=db) if row["note_id"] != idea_id]
    linked: set[tuple[str, str]] = set()
    for row in query(
        "?[to_id] := *edge{from_id, to_id, edge_type @ 'NOW'}, "
        "from_id = to_uuid($id), edge_type = 'MIGHT_UNBLOCK'",
        {"id": idea_id},
        db=db,
    ):
        linked.add((_uuid(row.get("to_id")), ""))
    for row in query(
        "?[to_id, to_anchor] := *unblock_link{from_id: to_uuid($id), to_id, to_anchor}",
        {"id": idea_id},
        db=db,
    ):
        linked.add((_uuid(row.get("to_id")), str(row.get("to_anchor") or "")))
    dismissed = {
        (_uuid(row.get("to_id")), str(row.get("to_anchor") or ""))
        for row in query(
            "?[to_id, to_anchor] := *unblock_dismissal{idea_id: to_uuid($id), to_id, to_anchor}",
            {"id": idea_id},
            db=db,
        )
    }
    whole = terms(f"{idea['title']}\n{idea['body']}")
    suggestions = []
    for limitation in dormant:
        key_whole = (limitation["note_id"], "")
        key_one = (limitation["note_id"], limitation["slug"])
        if key_whole in dismissed or key_one in dismissed:
            continue
        if any(
            to_id == limitation["note_id"] and (not anchor or anchor == limitation["slug"])
            for to_id, anchor in linked
        ):
            continue
        wanted = terms(limitation["sentence"])
        shared = len(wanted & whole)
        if not _enough(shared, wanted):
            continue
        suggestions.append(
            {
                "idea_id": idea_id,
                "from_anchor": "",
                "limitation": limitation,
                "score": shared / len(wanted) if wanted else 0.0,
                "source": "text",
            }
        )
    suggestions.sort(
        key=lambda item: (
            -item["score"],
            item["limitation"]["note_title"],
            item["limitation"]["slug"],
        )
    )
    return suggestions


def dismiss_suggestion(
    idea_id: str, to_id: str, to_anchor: str = "", *, db: str | Path | None = None
) -> None:
    to_anchor = _text(to_anchor, "to_anchor", allow_empty=True)
    if to_anchor and not valid_slug(to_anchor):
        raise JobError(f"`{to_anchor}` is not a block id", 400)
    store.call(
        "hygiene_unblock_dismiss",
        {
            "idea_id": _require_id(idea_id, "idea_id"),
            "to_id": _require_id(to_id, "to_id"),
            "to_anchor": to_anchor,
        },
        db=db,
    )


def _pair(a_id: str, b_id: str) -> tuple[str, str]:
    if a_id == b_id:
        raise JobError("a note is not a duplicate of itself", 400)
    return (a_id, b_id) if a_id < b_id else (b_id, a_id)


def list_duplicate_proposals(*, db: str | Path | None = None) -> list[dict[str, Any]]:
    dismissed = {
        (_uuid(row.get("a_id")), _uuid(row.get("b_id")))
        for row in query("?[a_id, b_id] := *duplicate_dismissal{a_id, b_id}", db=db)
    }
    notes_rows = {note["id"]: note for note in list_note_rows(db=db) if note["node_type"] == "note"}
    vectors: dict[str, list[float]] = {}
    for row in query(
        "?[id, embedding] := *semantic_index{id, anchor: '', kind, embedding}, kind == 'note'",
        db=db,
    ):
        embedding = row.get("embedding")
        if isinstance(embedding, list) and embedding:
            vectors[_uuid(row.get("id"))] = [float(value) for value in embedding]
    ids = sorted(note_id for note_id in vectors if note_id in notes_rows)
    proposals = []
    for index, a_id in enumerate(ids):
        for b_id in ids[index + 1 :]:
            pair = _pair(a_id, b_id)
            if pair in dismissed:
                continue
            similarity = cosine(vectors[a_id], vectors[b_id])
            if similarity < DUPLICATE_SIMILARITY:
                continue
            proposals.append(
                {
                    "a": {"id": a_id, "title": notes_rows[a_id]["title"]},
                    "b": {"id": b_id, "title": notes_rows[b_id]["title"]},
                    "similarity": similarity,
                }
            )
    proposals.sort(key=lambda item: item["similarity"], reverse=True)
    return proposals


def dismiss_duplicate(a_id: str, b_id: str, *, db: str | Path | None = None) -> None:
    a_id = _require_id(a_id, "a_id")
    b_id = _require_id(b_id, "b_id")
    _pair(a_id, b_id)
    store.call(
        "hygiene_duplicate_dismiss",
        {"a_id": a_id, "b_id": b_id},
        db=db,
    )
