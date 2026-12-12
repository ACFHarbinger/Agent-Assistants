"""Board helpers. Port of Second-Mind ``frontend/src/whiteboard/board.ts``."""

from __future__ import annotations

DEFAULT_RELATION = "related"

# ``open_window`` allows 48 characters; ``whiteboard-`` plus a UUID fits.
_WINDOW_NAME_LIMIT = 48


def card_preview(body: str, max_chars: int = 96) -> str:
    """Two preview lines at most, each capped, whitespace collapsed."""
    text = " ".join(body.split())
    if not text:
        return ""
    lines: list[str] = []
    rest = text
    while len(lines) < 2 and rest:
        slice_ = rest[:max_chars]
        cut = slice_.rfind(" ") if len(slice_) < len(rest) else -1
        line = slice_[:cut] if cut > 0 else slice_
        lines.append(line)
        rest = rest[len(line):].strip()
    return "\n".join(lines)


def board_window_name(board_id: str) -> str:
    name = f"whiteboard-{board_id}"
    return name[:_WINDOW_NAME_LIMIT]


def board_id_from_label(label: str | None) -> str | None:
    prefix = "detached-whiteboard-"
    if not label or not label.startswith(prefix):
        return None
    board_id = label[len(prefix):]
    return board_id or None
