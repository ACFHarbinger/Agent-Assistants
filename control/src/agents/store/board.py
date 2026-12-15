"""Internal Kanban cards, GitHub-issue overlays and the board cache (``store/board.rs``).

Internal cards live only in the hub (``board_internal_tasks``). An overlay adds roster
assignees and a deadline to a GitHub issue's card (``board_overlays``). The last board ``gh``
returned is cached (``board_github_cache``) for when GitHub is unreachable.
"""

from __future__ import annotations

import json
import uuid

from src.agents.github.project import board_from_json, card
from src.agents.store._sql import load_sql
from src.agents.store.clock import now_rfc3339
from src.agents.store.errors import invalid, not_found
from src.agents.store.hub import Hub
from src.agents.store.schedule_codec import struct_json
from src.agents.store.text import trim

UNSET = object()  # ``deadline: None`` (leave as is), versus ``Some(None)`` (clear)
_SQL = load_sql("board")


def _list_json(raw: object) -> list[str]:
    """``serde_json::from_str::<Vec<String>>(raw).unwrap_or_default()``."""
    try:
        value = json.loads(raw)  # type: ignore[arg-type]
    except (TypeError, ValueError):
        return []
    return value if isinstance(value, list) and all(isinstance(v, str) for v in value) else []


def list_internal_board_cards(hub: Hub) -> list[dict]:
    rows = hub.conn.execute(_SQL["list_internal_board_cards"]).fetchall()
    return [
        card(r[0], "internal", r[1], r[2], labels=_list_json(r[4]), roster_assignees=_list_json(r[3]), deadline=r[5])
        for r in rows
    ]


def upsert_internal_board_card(hub: Hub, title: str, status: str, assignees: list[str],
                               deadline: str | None) -> dict:
    """Create a Hub-only card; a blank status means ``Backlog``."""
    title = trim(title)
    if not title:
        raise invalid("title is required")
    status = trim(status) or "Backlog"
    card_id = str(uuid.uuid4())
    now = now_rfc3339()
    hub.conn.execute(
        _SQL["insert_internal_board_card"],
        (card_id, title, status, struct_json(list(assignees)), deadline, now, now),
    )
    return card(card_id, "internal", title, status, roster_assignees=assignees, deadline=deadline)


def set_internal_board_status(hub: Hub, card_id: str, status: str) -> None:
    changed = hub.conn.execute(
        _SQL["set_internal_board_status"],
        (trim(status), now_rfc3339(), card_id),
    ).rowcount
    if changed == 0:
        raise not_found(f"internal card {card_id}")


def set_board_overlay(hub: Hub, issue_number: int, assignees: list[str] | None, deadline: object = UNSET) -> None:
    """Upsert an issue's overlay. ``None`` assignees keep the stored ones; see ``UNSET``."""
    existing = hub.conn.execute(_SQL["get_board_overlay"], (issue_number,)).fetchone()
    if assignees is not None:
        assignees_json = struct_json(list(assignees))
    else:
        assignees_json = existing[0] if existing is not None else "[]"
    if deadline is UNSET:
        deadline = existing[1] if existing is not None else None
    hub.conn.execute(
        _SQL["upsert_board_overlay"],
        (issue_number, assignees_json, deadline),
    )


def apply_overlays(hub: Hub, board: dict) -> None:
    """Roster assignees (and a set deadline) from each overlay onto its issue's cards."""
    overlays = [
        (row[0], _list_json(row[1]), row[2])
        for row in hub.conn.execute(_SQL["list_board_overlays"]).fetchall()
    ]
    for column in board["columns"]:
        for item in column["cards"]:
            number = item["issue_number"]
            if number is None:
                continue
            found = next((o for o in overlays if o[0] == number), None)
            if found is not None:
                item["roster_assignees"] = list(found[1])
                if found[2] is not None:
                    item["deadline"] = found[2]


def set_internal_board_meta(hub: Hub, card_id: str, assignees: list[str] | None, deadline: object = UNSET) -> None:
    existing = hub.conn.execute(_SQL["get_internal_board_meta"], (card_id,)).fetchone()
    if existing is None:
        raise not_found(f"internal card {card_id}")
    assignees_json = struct_json(list(assignees)) if assignees is not None else existing[0]
    if deadline is UNSET:
        deadline = existing[1]
    hub.conn.execute(
        _SQL["update_internal_board_meta"],
        (assignees_json, deadline, now_rfc3339(), card_id),
    )


def save_github_board_cache(hub: Hub, board: dict) -> None:
    hub.conn.execute(
        _SQL["upsert_github_board_cache"],
        (now_rfc3339(), struct_json(board)),
    )


def load_github_board_cache(hub: Hub) -> tuple[str, dict] | None:
    row = hub.conn.execute(_SQL["load_github_board_cache"]).fetchone()
    if row is None:
        return None
    try:
        board = board_from_json(json.loads(row[1]))
    except (TypeError, ValueError) as error:
        raise invalid(f"board cache decode: {error}") from None
    return row[0], board


def merge_internal_cards(hub: Hub, board: dict) -> None:
    """Each internal card goes first in its status's column, or in a new column at the end."""
    for item in list_internal_board_cards(hub):
        column = next((c for c in board["columns"] if c["name"] == item["status"]), None)
        if column is None:
            board["columns"].append({"name": item["status"], "cards": [item]})
        else:
            column["cards"].insert(0, item)
