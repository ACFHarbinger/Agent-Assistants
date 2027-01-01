"""Graph hygiene, dormant search, and duplicate dismissal inside the Cozo worker.

Port of Second-Mind ``vault/hygiene.rs`` and ``vault/dormant.rs``. The control
server never imports this module. Dispatch from ``__main__.py`` is a separate
change: until that lands, the stdlib client reads through ``store.query`` and
writes through ``store.call``, which the worker does not yet route here.
"""

from __future__ import annotations

import hashlib
import re
import uuid
from typing import Any

from src.agents.workers.knowledge import notes
from src.agents.workers.knowledge.engine import KnowledgeEngine, as_float, as_str_list, as_uuid
from src.knowledge.embeddings import DUPLICATE_SIMILARITY, cosine
from src.shared.errors import JobError

RENAME_PROPAGATION = "rename_propagation"
LOG_LIMIT = 50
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
_SLUG = re.compile(r"^[A-Za-z0-9][A-Za-z0-9-]*$")
_WORD = re.compile(r"[0-9A-Za-z]+")
_OUTCOME = re.compile(r"(?im)^outcome:\s*(failed|partial|succeeded)\s*$")
_TAG = re.compile(r"(?<![A-Za-z0-9_])#([A-Za-z][A-Za-z0-9_-]*)")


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


def valid_slug(slug: str) -> bool:
    return bool(slug) and _SLUG.fullmatch(slug) is not None


def same_title(left: str, right: str) -> bool:
    return left.lower() == right.lower()


def link_safe(title: str) -> bool:
    return not any(ch in title for ch in "#|^[]")


def body_sha256(body: str) -> str:
    return hashlib.sha256(body.encode("utf-8")).hexdigest()


def rewrite_wikilinks(body: str, old: str, new: str) -> tuple[str, int]:
    """Rewrite ``[[old]]`` / ``![[old]]`` targets, keeping heading, block, and alias."""
    old = old.strip()
    out: list[str] = []
    count = 0
    rest = body
    while True:
        start = rest.find("[[")
        if start < 0:
            out.append(rest)
            break
        after = rest[start + 2 :]
        end = after.find("]]")
        if end < 0:
            out.append(rest)
            break
        inner = after[:end]
        out.append(rest[: start + 2])
        split = len(inner)
        for mark in ("|", "#"):
            found = inner.find(mark)
            if found >= 0:
                split = min(split, found)
        target = inner[:split].strip()
        if old and same_title(target, old):
            out.append(new)
            out.append(inner[split:])
            count += 1
        else:
            out.append(inner)
        out.append("]]")
        rest = after[end + 2 :]
    return "".join(out), count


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


def _note_body(engine: KnowledgeEngine, note_id: str, title: str) -> str:
    found = engine.one("?[text] := *note_search{id: to_uuid($id), text}", {"id": note_id})
    if not found:
        return ""
    text = str(found.get("text") or "")
    prefix = f"{title}\n"
    if text.startswith(prefix):
        return text[len(prefix) :]
    if "\n" in text:
        return text.split("\n", 1)[1]
    return text


def list_note_rows(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[id, title, path, node_type, supertags, links] := "
        "*node{id, title, path, node_type, supertags, links @ 'NOW'}"
    )
    out = []
    for row in rows:
        note_id = as_uuid(row.get("id"))
        title = str(row.get("title") or "")
        body = _note_body(engine, note_id, title)
        links = as_str_list(row.get("links")) or wikilink_targets(body)
        out.append(
            {
                "id": note_id,
                "title": title,
                "path": str(row.get("path") or ""),
                "node_type": str(row.get("node_type") or "note"),
                "supertags": as_str_list(row.get("supertags")),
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


def record_rename(
    engine: KnowledgeEngine, note_id: str, old_title: str, new_title: str
) -> dict[str, Any] | None:
    note_id = _require_id(note_id, "note_id")
    old_title = _text(old_title, "old_title")
    new_title = _text(new_title, "new_title")
    notes.require_node(engine, note_id)
    if same_title(old_title, new_title):
        return None
    now = engine.now()
    with engine.write_lock():
        engine.run(
            "?[note_id, old_title, new_title, renamed_at, dismissed] <- "
            "[[to_uuid($id), $old, $new, $at, false]] "
            ":put hygiene_rename { note_id, old_title => new_title, renamed_at, dismissed }",
            {"id": note_id, "old": old_title, "new": new_title, "at": now},
        )
    return {
        "note_id": note_id,
        "old_title": old_title,
        "new_title": new_title,
        "renamed_at": now,
        "dismissed": False,
    }


def list_stale_renames(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[note_id, old_title, new_title, renamed_at, dismissed] := "
        "*hygiene_rename{note_id, old_title, new_title, renamed_at, dismissed}, "
        "dismissed == false"
    )
    notes_rows = list_note_rows(engine)
    by_id = {note["id"]: note for note in notes_rows}
    proposals = []
    for row in rows:
        note_id = as_uuid(row.get("note_id"))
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
                "renamed_at": as_float(row.get("renamed_at")),
                "notes": linked,
            }
        )
    proposals.sort(key=lambda item: item["renamed_at"], reverse=True)
    return proposals


def _conflicted_ids(engine: KnowledgeEngine) -> set[str]:
    try:
        rows = engine.rows("?[id] := *vault_conflict{id}")
    except JobError:
        return set()
    return {as_uuid(row.get("id")) for row in rows}


def apply_rewrite(
    engine: KnowledgeEngine, note_id: str, old_title: str, *, automatic: bool = False
) -> dict[str, Any]:
    note_id = _require_id(note_id, "note_id")
    old_title = _text(old_title, "old_title")
    current = notes.get_note(engine, note_id)
    new_title = current["title"]
    if not link_safe(new_title):
        raise JobError(f"`{new_title}` cannot be a wikilink target; edit the links by hand", 400)
    if same_title(new_title, old_title):
        raise JobError(f"`{old_title}` is the note's current title", 400)
    notes_rows = list_note_rows(engine)
    if _title_taken(notes_rows, note_id, old_title):
        raise JobError(f"another note is titled `{old_title}`; its links are not dead", 409)
    sources = linking_notes(notes_rows, old_title)
    if not sources:
        raise JobError(f"no links name `{old_title}`", 400)
    conflicted = _conflicted_ids(engine)
    log_id = str(uuid.uuid4())
    touched: list[dict[str, str]] = []
    skipped: list[dict[str, str]] = []
    by_id = {note["id"]: note for note in notes_rows}
    for source in sources:
        source_id = source["id"]
        if source_id in conflicted:
            skipped.append(
                {
                    "id": source_id,
                    "title": source["title"],
                    "reason": "the note has an open conflict",
                }
            )
            continue
        note = by_id.get(source_id)
        if note is None:
            skipped.append({"id": source_id, "title": source["title"], "reason": "note is missing"})
            continue
        body, count = rewrite_wikilinks(note["body"], old_title, new_title)
        if count == 0:
            continue
        try:
            notes.update_note(engine, source_id, body=body)
        except JobError as exc:
            skipped.append({"id": source_id, "title": source["title"], "reason": str(exc)})
            continue
        with engine.write_lock():
            engine.run(
                "?[log_id, note_id, before_body, after_sha256] <- "
                "[[to_uuid($log), to_uuid($note), $before, $after]] "
                ":put hygiene_log_change { log_id, note_id => before_body, after_sha256 }",
                {
                    "log": log_id,
                    "note": source_id,
                    "before": note["body"],
                    "after": body_sha256(body),
                },
            )
        touched.append({"id": source_id, "title": source["title"]})
    entry = {
        "id": log_id,
        "at": engine.now(),
        "action": RENAME_PROPAGATION,
        "note_id": note_id,
        "automatic": automatic,
        "old_title": old_title,
        "new_title": new_title,
        "touched": touched,
        "skipped": skipped,
        "undone": False,
    }
    _write_log(engine, entry)
    return entry


def dismiss_rewrite(engine: KnowledgeEngine, note_id: str, old_title: str) -> None:
    note_id = _require_id(note_id, "note_id")
    old_title = _text(old_title, "old_title")
    with engine.write_lock():
        found = engine.one(
            "?[new_title, renamed_at] := "
            "*hygiene_rename{note_id: to_uuid($id), old_title: $old, new_title, renamed_at}",
            {"id": note_id, "old": old_title},
        )
        if found is None:
            raise JobError(f"no rename proposal for `{old_title}`", 404)
        engine.run(
            "?[note_id, old_title, new_title, renamed_at, dismissed] := "
            "*hygiene_rename{note_id, old_title, new_title, renamed_at}, "
            "note_id = to_uuid($id), old_title = $old, dismissed = true "
            ":put hygiene_rename { note_id, old_title => new_title, renamed_at, dismissed }",
            {"id": note_id, "old": old_title},
        )


def _write_log(engine: KnowledgeEngine, entry: dict[str, Any]) -> None:
    summary = {
        "old_title": entry["old_title"],
        "new_title": entry["new_title"],
        "touched": entry["touched"],
        "skipped": entry["skipped"],
    }
    with engine.write_lock():
        engine.run(
            "?[id, at, action, note_id, automatic, summary, undone] <- "
            "[[to_uuid($id), $at, $action, to_uuid($note), $automatic, $summary, $undone]] "
            ":put hygiene_log { id => at, action, note_id, automatic, summary, undone }",
            {
                "id": entry["id"],
                "at": entry["at"],
                "action": entry["action"],
                "note": entry["note_id"],
                "automatic": entry["automatic"],
                "summary": summary,
                "undone": entry["undone"],
            },
        )


def _log_from_row(row: dict[str, Any]) -> dict[str, Any]:
    summary = row.get("summary") if isinstance(row.get("summary"), dict) else {}
    return {
        "id": as_uuid(row.get("id")),
        "at": as_float(row.get("at")),
        "action": str(row.get("action") or ""),
        "note_id": as_uuid(row.get("note_id")),
        "automatic": bool(row.get("automatic")),
        "old_title": str(summary.get("old_title") or ""),
        "new_title": str(summary.get("new_title") or ""),
        "touched": list(summary.get("touched") or []),
        "skipped": list(summary.get("skipped") or []),
        "undone": bool(row.get("undone")),
    }


def list_log(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    rows = engine.rows(
        "?[id, at, action, note_id, automatic, summary, undone] := "
        "*hygiene_log{id, at, action, note_id, automatic, summary, undone}"
    )
    entries = [_log_from_row(row) for row in rows]
    entries.sort(key=lambda item: item["at"], reverse=True)
    return entries[:LOG_LIMIT]


def undo_rewrite(engine: KnowledgeEngine, log_id: str) -> dict[str, Any]:
    log_id = _require_id(log_id, "id")
    found = engine.one(
        "?[id, at, action, note_id, automatic, summary, undone] := "
        "*hygiene_log{id, at, action, note_id, automatic, summary, undone}, "
        "id = to_uuid($id)",
        {"id": log_id},
    )
    if found is None:
        raise JobError(f"no graph hygiene edit `{log_id}`", 404)
    entry = _log_from_row(found)
    if entry["undone"]:
        raise JobError(f"graph hygiene edit `{log_id}` is already undone", 409)
    changes = engine.rows(
        "?[note_id, before_body, after_sha256] := "
        "*hygiene_log_change{log_id: to_uuid($log), note_id, before_body, after_sha256}",
        {"log": log_id},
    )
    restored: list[dict[str, str]] = []
    skipped: list[dict[str, str]] = []
    for change in changes:
        note_id = as_uuid(change.get("note_id"))
        try:
            current = notes.get_note(engine, note_id)
        except JobError as exc:
            skipped.append({"id": note_id, "title": "", "reason": str(exc)})
            continue
        if body_sha256(current["body"]) != str(change.get("after_sha256") or ""):
            skipped.append(
                {
                    "id": note_id,
                    "title": current["title"],
                    "reason": "the note changed since the rewrite",
                }
            )
            continue
        notes.update_note(engine, note_id, body=str(change.get("before_body") or ""))
        restored.append({"id": note_id, "title": current["title"]})
    with engine.write_lock():
        engine.run(
            "?[id, at, action, note_id, automatic, summary, undone] := "
            "*hygiene_log{id, at, action, note_id, automatic, summary}, "
            "id = to_uuid($id), undone = true "
            ":put hygiene_log { id => at, action, note_id, automatic, summary, undone }",
            {"id": log_id},
        )
    return {"restored": restored, "skipped": skipped}


def _has_tag(note: dict[str, Any], tag: str) -> bool:
    wanted = tag.lower()
    if any(str(item).lower() == wanted for item in note.get("supertags") or []):
        return True
    return any(found.lower() == wanted for found in _TAG.findall(str(note.get("body") or "")))


def _outcome_of(engine: KnowledgeEngine, note: dict[str, Any]) -> str:
    row = engine.one(
        "?[outcome] := *research_note{note_id: to_uuid($id), outcome}",
        {"id": note["id"]},
    )
    if row and row.get("outcome"):
        return str(row.get("outcome") or "")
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


def dormant_limitations(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    notes_rows = [note for note in list_note_rows(engine) if note["node_type"] == "note"]
    by_id = {note["id"]: note for note in notes_rows}
    indexed = engine.rows(
        "?[note_id, slug, sentence, one_sentence, position] := "
        "*limitation{note_id, slug, sentence, one_sentence, position}"
    )
    rows: list[dict[str, Any]] = []
    if indexed:
        for row in indexed:
            if not row.get("one_sentence", True):
                continue
            note = by_id.get(as_uuid(row.get("note_id")))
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
                    "outcome": _outcome_of(engine, note),
                }
            )
    else:
        for note in notes_rows:
            for item in _limitations_from_body(note):
                item["outcome"] = _outcome_of(engine, note)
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


def search_dormant(engine: KnowledgeEngine, query: str = "") -> list[dict[str, Any]]:
    wanted = terms(query)
    hits = []
    for limitation in dormant_limitations(engine):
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


def _linked_targets(engine: KnowledgeEngine, idea_id: str) -> set[tuple[str, str]]:
    linked: set[tuple[str, str]] = set()
    for row in engine.rows(
        "?[to_id] := *edge{from_id, to_id, edge_type @ 'NOW'}, "
        "from_id = to_uuid($id), edge_type = 'MIGHT_UNBLOCK'",
        {"id": idea_id},
    ):
        linked.add((as_uuid(row.get("to_id")), ""))
    for row in engine.rows(
        "?[to_id, to_anchor] := *unblock_link{from_id: to_uuid($id), to_id, to_anchor}",
        {"id": idea_id},
    ):
        linked.add((as_uuid(row.get("to_id")), str(row.get("to_anchor") or "")))
    return linked


def _dismissed_targets(engine: KnowledgeEngine, idea_id: str) -> set[tuple[str, str]]:
    return {
        (as_uuid(row.get("to_id")), str(row.get("to_anchor") or ""))
        for row in engine.rows(
            "?[to_id, to_anchor] := *unblock_dismissal{idea_id: to_uuid($id), to_id, to_anchor}",
            {"id": idea_id},
        )
    }


def list_unblock_suggestions(engine: KnowledgeEngine, idea_id: str) -> list[dict[str, Any]]:
    idea_id = _require_id(idea_id, "idea_id")
    idea = notes.get_note(engine, idea_id)
    dormant = [row for row in dormant_limitations(engine) if row["note_id"] != idea_id]
    linked = _linked_targets(engine, idea_id)
    dismissed = _dismissed_targets(engine, idea_id)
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
    engine: KnowledgeEngine, idea_id: str, to_id: str, to_anchor: str = ""
) -> None:
    idea_id = _require_id(idea_id, "idea_id")
    to_id = _require_id(to_id, "to_id")
    to_anchor = _text(to_anchor, "to_anchor", allow_empty=True)
    if to_anchor and not valid_slug(to_anchor):
        raise JobError(f"`{to_anchor}` is not a block id", 400)
    notes.require_node(engine, idea_id)
    notes.require_node(engine, to_id)
    with engine.write_lock():
        engine.run(
            "?[idea_id, to_id, to_anchor, dismissed_at] <- "
            "[[to_uuid($idea), to_uuid($to), $slug, $now]] "
            ":put unblock_dismissal { idea_id, to_id, to_anchor => dismissed_at }",
            {"idea": idea_id, "to": to_id, "slug": to_anchor, "now": engine.now()},
        )


def _pair(a_id: str, b_id: str) -> tuple[str, str]:
    if a_id == b_id:
        raise JobError("a note is not a duplicate of itself", 400)
    return (a_id, b_id) if a_id < b_id else (b_id, a_id)


def list_duplicate_proposals(engine: KnowledgeEngine) -> list[dict[str, Any]]:
    dismissed = {
        (as_uuid(row.get("a_id")), as_uuid(row.get("b_id")))
        for row in engine.rows("?[a_id, b_id] := *duplicate_dismissal{a_id, b_id}")
    }
    notes_rows = {
        note["id"]: note for note in list_note_rows(engine) if note["node_type"] == "note"
    }
    vectors: dict[str, list[float]] = {}
    for row in engine.rows(
        "?[id, embedding] := *semantic_index{id, anchor: '', kind, embedding}, kind == 'note'"
    ):
        embedding = row.get("embedding")
        if isinstance(embedding, list) and embedding:
            vectors[as_uuid(row.get("id"))] = [float(value) for value in embedding]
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


def dismiss_duplicate(engine: KnowledgeEngine, a_id: str, b_id: str) -> None:
    a_id = _require_id(a_id, "a_id")
    b_id = _require_id(b_id, "b_id")
    a_id, b_id = _pair(a_id, b_id)
    notes.require_node(engine, a_id)
    notes.require_node(engine, b_id)
    with engine.write_lock():
        engine.run(
            "?[a_id, b_id, dismissed_at] <- [[to_uuid($a), to_uuid($b), $now]] "
            ":put duplicate_dismissal { a_id, b_id => dismissed_at }",
            {"a": a_id, "b": b_id, "now": engine.now()},
        )


def dispatch(engine: KnowledgeEngine, method: str, params: dict[str, Any]) -> Any:
    """Route a worker method. ``__main__.py`` does not call this yet."""
    if method == "hygiene_record":
        return record_rename(
            engine,
            _text(params.get("note_id"), "note_id"),
            _text(params.get("old_title"), "old_title"),
            _text(params.get("new_title"), "new_title"),
        )
    if method == "hygiene_renames":
        return list_stale_renames(engine)
    if method == "hygiene_apply":
        return apply_rewrite(
            engine,
            _text(params.get("note_id"), "note_id"),
            _text(params.get("old_title"), "old_title"),
        )
    if method == "hygiene_dismiss":
        dismiss_rewrite(
            engine,
            _text(params.get("note_id"), "note_id"),
            _text(params.get("old_title"), "old_title"),
        )
        return None
    if method == "hygiene_log":
        return list_log(engine)
    if method == "hygiene_undo":
        return undo_rewrite(engine, _text(params.get("id"), "id"))
    if method == "hygiene_dormant":
        return search_dormant(engine, str(params.get("query") or ""))
    if method == "hygiene_unblock":
        return list_unblock_suggestions(engine, _text(params.get("idea_id"), "idea_id"))
    if method == "hygiene_unblock_dismiss":
        dismiss_suggestion(
            engine,
            _text(params.get("idea_id"), "idea_id"),
            _text(params.get("to_id"), "to_id"),
            str(params.get("to_anchor") or ""),
        )
        return None
    if method == "hygiene_duplicates":
        return list_duplicate_proposals(engine)
    if method == "hygiene_duplicate_dismiss":
        dismiss_duplicate(
            engine,
            _text(params.get("a_id"), "a_id"),
            _text(params.get("b_id"), "b_id"),
        )
        return None
    raise JobError(f"unknown hygiene method {method!r}", 404)
