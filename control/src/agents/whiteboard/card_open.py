"""What a whiteboard card opens. Port of ``frontend/src/whiteboard/cardOpen.ts``.

Kept free of the canvas so the choice is testable on its own. A ``#Paper`` card
opens the paper reader when a PDF is stored; otherwise the note editor. The
dashboard maps those targets onto existing screens (editor, library).
"""

from __future__ import annotations

import re
from collections.abc import Callable, Sequence
from typing import Mapping

PAPER_SUPERTAG = "Paper"

# Mirrors Second-Mind ``editor/markdown.ts`` ``isBlockSlug`` / ``anchors::valid_slug``.
_BLOCK_SLUG = re.compile(r"^[A-Za-z0-9][A-Za-z0-9-]*$")


def is_block_slug(slug: str) -> bool:
    return bool(_BLOCK_SLUG.fullmatch(slug))


def card_supertag(supertags: Sequence[str]) -> str:
    """``#Paper`` wins wherever it sits so a paper tagged ``#Research`` first still opens the reader."""
    return PAPER_SUPERTAG if PAPER_SUPERTAG in supertags else (supertags[0] if supertags else "")


def card_open_target(card: Mapping[str, str]) -> dict:
    """Where a click on a card goes. An unusable anchor is dropped."""
    anchor = card.get("anchor") or ""
    block = anchor if anchor and is_block_slug(anchor) else None
    extra = {"block": block} if block else {}
    if card.get("supertag") == PAPER_SUPERTAG:
        return {"kind": "reader", "paperId": card["noteId"], "title": card["title"], **extra}
    return {"kind": "editor", "noteId": card["noteId"], "title": card["title"], **extra}


def resolve_open_target(card: Mapping[str, str], has_stored_pdf: bool) -> dict:
    """A ``#Paper`` with no stored PDF opens in the editor, since the reader would have nothing to show."""
    target = card_open_target(card)
    if target["kind"] == "reader" and not has_stored_pdf:
        resolved = {"kind": "editor", "noteId": target["paperId"], "title": target["title"]}
        if "block" in target:
            resolved["block"] = target["block"]
        return resolved
    return target


def open_whiteboard_card(
    card: Mapping[str, str],
    *,
    has_stored_pdf: Callable[[str], bool],
    open_reader: Callable[[str, str, str | None], None],
    open_editor: Callable[[str, str, str | None], None],
) -> dict:
    """Opens (or focuses) the window a card shows. Returns the target that was used."""
    has_pdf = False
    if card.get("supertag") == PAPER_SUPERTAG:
        try:
            has_pdf = bool(has_stored_pdf(card["noteId"]))
        except Exception:  # noqa: BLE001 - a missing paper is "no PDF"
            has_pdf = False
    target = resolve_open_target(card, has_pdf)
    block = target.get("block")
    if target["kind"] == "reader":
        open_reader(target["paperId"], target["title"], block)
    else:
        open_editor(target["noteId"], target["title"], block)
    return target
