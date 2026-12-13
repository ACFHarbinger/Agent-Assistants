"""File a prepared clip into the knowledge store."""

from __future__ import annotations

from src.agents.clipper.extract import ClipOutcome, ClipRequest, outcome_from, prepare, preview_clip
from src.agents.plugins import knowledge as knowledge_mod


def file_clip(request: ClipRequest, store=None) -> ClipOutcome:
    prepared = prepare(request)
    vault = store if store is not None else knowledge_mod.current_store()
    note = vault.file_web_clip({
        "title": prepared.title,
        "source_url": prepared.url,
        "captured_at": prepared.captured_at,
        "markdown": outcome_from(prepared, None, None).markdown,
        "warnings": prepared.warnings,
    })
    return outcome_from(prepared, note.get("path"), note.get("id"))


__all__ = ["file_clip", "preview_clip"]
