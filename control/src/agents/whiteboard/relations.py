"""The three v1 whiteboard relations. Port of ``frontend/src/whiteboard/relations.ts``."""

from __future__ import annotations

from typing import Iterable, Mapping, Sequence

RELATION_KINDS = ("related", "concerns", "might_unblock")

RelationKind = str


def is_relation_kind(value: str) -> bool:
    return value in RELATION_KINDS


def relation_label(kind: str) -> str:
    if kind == "related":
        return "Related"
    if kind == "concerns":
        return "Concerns"
    if kind == "might_unblock":
        return "Might unblock"
    raise ValueError(f"unknown relation kind {kind!r}")


def relation_field(kind: str) -> str:
    """The note field whose list carries the relation."""
    if not is_relation_kind(kind):
        raise ValueError(f"unknown relation kind {kind!r}")
    return kind


def arrow_style_for(kind: str) -> dict[str, str]:
    """Arrow styling: ``related`` is thin, grey, and dotted."""
    if kind == "related":
        return {"color": "grey", "size": "s", "dash": "dotted"}
    if kind == "concerns":
        return {"color": "black", "size": "m", "dash": "solid"}
    return {"color": "blue", "size": "m", "dash": "solid"}


def add_relation(lst: Sequence[str], target: str) -> list[str]:
    return list(lst) if target in lst else [*lst, target]


def remove_relation(lst: Sequence[str], target: str) -> list[str]:
    return [item for item in lst if item != target]


def relation_diff(
    previous: Mapping[str, dict],
    current: Mapping[str, dict],
) -> dict[str, list[dict]]:
    """Diffs known arrows against the arrows now visible on the board."""
    added = [record for key, record in current.items() if key not in previous]
    removed = [record for key, record in previous.items() if key not in current]
    return {"added": added, "removed": removed}


def notes_on_board(cards: Sequence[Mapping[str, object]]) -> list[str]:
    seen: list[str] = []
    found: set[str] = set()
    for card in cards:
        note_id = str(card.get("noteId") or card.get("note_id") or "")
        if note_id and note_id not in found:
            found.add(note_id)
            seen.append(note_id)
    return seen


def board_relations(
    cards: Sequence[Mapping[str, object]],
    notes: Mapping[str, Mapping[str, object]],
) -> list[dict]:
    """Relations of the three whiteboard kinds among the notes on a board.

    Relations pointing off the board are ignored; the graph keeps them for the
    rest of the app.
    """
    on_board = set(notes_on_board(cards))
    records: list[dict] = []
    seen: set[str] = set()
    for card in cards:
        note_id = str(card.get("noteId") or card.get("note_id") or "")
        note = notes.get(note_id)
        if not note:
            continue
        kinds: Iterable[tuple[str, object]] = (
            ("related", note.get("related") or []),
            ("concerns", note.get("concerns") or []),
            ("might_unblock", note.get("might_unblock") or []),
        )
        for kind, targets in kinds:
            if not isinstance(targets, list):
                continue
            for target in targets:
                if not isinstance(target, str) or target not in on_board:
                    continue
                key = f"{note_id}|{target}|{kind}"
                if key in seen:
                    continue
                seen.add(key)
                records.append({"from": note_id, "to": target, "kind": kind})
    return records


def is_board_note(summary: Mapping[str, object]) -> bool:
    tags = summary.get("supertags") or []
    return isinstance(tags, list) and "Whiteboard" in tags
