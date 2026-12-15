"""Markdown rendering, reading, frontmatter updates, and Cozo indexing for vault.notes."""

from __future__ import annotations

from pathlib import Path

from src.agents.knowledge.store import KnowledgeStore
from src.agents.knowledge.types import NoteIndex
from src.agents.vault import anchors as anchor_mod
from src.agents.vault import cards, frontmatter
from src.agents.vault.errors import invalid, not_found
from src.agents.vault.frontmatter import Frontmatter
from src.agents.vault.markdown import hashtags
from src.agents.vault.notes import NOTE_TYPE, NodeUpdate, Note
from src.agents.vault.paths import checked_vault_path, sha256_hex, write_atomic


def _write_and_index(ks: KnowledgeStore, root: Path, note: Note, native: bool = True) -> str:
    absolute = checked_vault_path(root, note.path)
    absolute.parent.mkdir(parents=True, exist_ok=True)
    rendered = _render_note(note) if native else note.body
    write_atomic(absolute, rendered)
    _index_note(ks, note)
    digest = sha256_hex(rendered.encode("utf-8"))
    ks.put_digest(note.id, digest)
    return digest


def _render_note(note: Note) -> str:
    return frontmatter.render(
        Frontmatter(
            id=note.id,
            supertags=list(note.supertags),
            concerns=list(note.concerns),
            might_unblock=list(note.might_unblock),
            related=list(note.related),
            might_unblock_anchors=list(note.might_unblock_anchors),
            outcome=note.outcome,
            paper_path=note.paper_path,
            citation=note.citation,
            data_files=list(note.data_files),
        ),
        note.body,
    )


def _index_note(ks: KnowledgeStore, note: Note) -> None:
    ks.put_note(
        NoteIndex(
            id=note.id,
            title=note.title,
            path=note.path,
            node_type=note.node_type,
            supertags=list(note.supertags),
            links=list(note.links),
            created_at=note.created_at,
            updated_at=note.updated_at,
            search_text=f"{note.title}\n{note.body}",
        )
    )
    ks.put_anchors(note.id, anchor_mod.parse(note.body))
    cards.sync_note_cards(ks, note.id, note.title, note.body)


def _apply_update(note: Note, update: NodeUpdate) -> None:
    if update.title is not None:
        note.title = _clean_title(update.title)
    if update.body is not None:
        note.body = update.body
        note.links = frontmatter.wikilinks(update.body)
    if update.supertags is not None:
        note.supertags = list(update.supertags)
    if update.concerns is not None:
        note.concerns = list(update.concerns)
    if update.might_unblock is not None:
        note.might_unblock = list(update.might_unblock)
    if update.related is not None:
        note.related = list(update.related)


def _load_summary(ks: KnowledgeStore, note_id: str) -> NoteIndex:
    found = ks.get_note(note_id)
    if found is None or found.node_type != NOTE_TYPE:
        raise not_found(f"not found: {note_id}")
    return found


def _read_note(ks: KnowledgeStore, root: Path, note_id: str) -> Note:
    summary = _load_summary(ks, note_id)
    absolute = checked_vault_path(root, summary.path)
    try:
        raw_bytes = absolute.read_bytes()
    except OSError as exc:
        raise invalid(f"note file `{summary.path}` is missing or unreadable: {exc}") from exc
    digest = sha256_hex(raw_bytes)
    try:
        raw = raw_bytes.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise invalid(f"note file `{summary.path}` is not UTF-8") from exc
    parsed = frontmatter.try_parse(raw)
    if parsed is not None:
        matter, body = parsed
        if matter.id != note_id:
            raise invalid(
                f"note file `{summary.path}` has id {matter.id} but the index has {note_id}"
            )
        return Note(
            id=note_id,
            title=summary.title,
            path=summary.path,
            body=body,
            node_type=summary.node_type,
            supertags=list(matter.supertags),
            links=list(summary.links),
            concerns=list(matter.concerns),
            might_unblock=list(matter.might_unblock),
            related=list(matter.related),
            might_unblock_anchors=list(matter.might_unblock_anchors),
            outcome=matter.outcome,
            paper_path=matter.paper_path,
            citation=matter.citation,
            data_files=list(matter.data_files),
            created_at=summary.created_at,
            updated_at=summary.updated_at,
            sha256=digest,
        )
    return Note(
        id=note_id,
        title=summary.title,
        path=summary.path,
        body=raw,
        node_type=summary.node_type,
        supertags=hashtags(raw),
        links=frontmatter.wikilinks(raw),
        created_at=summary.created_at,
        updated_at=summary.updated_at,
        sha256=digest,
    )


def _indexed_note(ks: KnowledgeStore, summary: NoteIndex) -> Note:
    body = summary.search_text
    prefix = f"{summary.title}\n"
    body = body.removeprefix(prefix)
    return Note(
        id=summary.id,
        title=summary.title,
        path=summary.path,
        body=body,
        node_type=summary.node_type,
        supertags=list(summary.supertags),
        links=list(summary.links),
        created_at=summary.created_at,
        updated_at=summary.updated_at,
        sha256=ks.get_digest(summary.id) or "",
    )


def _clean_title(title: str) -> str:
    title = title.strip()
    if not title:
        raise invalid("title is empty")
    return title
