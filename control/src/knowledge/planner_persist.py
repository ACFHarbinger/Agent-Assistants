"""Planner / review persistence on the native knowledge store client.

Control stays standard-library only. Reads use ``store.query`` (read-only
Datalog). Writes use the existing note, link, card, and vault methods.
Planner-only relations have no dedicated write RPC, so the full planner
graph is also stored as JSON in ``app_setting`` through ``vault``.
"""

from __future__ import annotations

import json
from typing import Any
from uuid import UUID

from src.knowledge import store
from src.shared.errors import JobError

SNAPSHOT_KEY = "planner.store.v1"
PREF_PREFIX = "planner.pref."


def available() -> bool:
    """True when the knowledge worker answers ``status``."""
    try:
        store.migrate()
        report = store.status()
    except JobError:
        return False
    except OSError:
        return False
    return isinstance(report, dict) and report.get("engine") == "cozo"


def query_rows(script: str, params: dict[str, Any] | None = None) -> list[dict[str, Any]]:
    result = store.query(script, params)
    headers = result.get("headers") if isinstance(result, dict) else None
    raw_rows = result.get("rows") if isinstance(result, dict) else None
    if not isinstance(headers, list) or not isinstance(raw_rows, list):
        return []
    out: list[dict[str, Any]] = []
    for row in raw_rows:
        if isinstance(row, dict):
            out.append(row)
            continue
        if not isinstance(row, list):
            continue
        out.append({headers[i]: row[i] if i < len(row) else None for i in range(len(headers))})
    return out


def load_snapshot() -> dict[str, Any] | None:
    raw = store.vault("setting_get", {"key": SNAPSHOT_KEY})
    if not raw:
        return None
    try:
        data = json.loads(raw)
    except (TypeError, ValueError):
        return None
    return data if isinstance(data, dict) else None


def save_snapshot(payload: dict[str, Any]) -> None:
    store.vault(
        "setting_set",
        {"key": SNAPSHOT_KEY, "value": json.dumps(payload, sort_keys=True, separators=(",", ":"))},
    )


def put_node(record: dict[str, Any]) -> None:
    store.vault("note_put", record)


def retract_node(node_id: str) -> None:
    store.vault("note_retract", {"id": node_id})


def put_anchors(note_id: str, anchors: list[dict[str, str]]) -> None:
    store.vault("anchors_put", {"id": note_id, "anchors": anchors})


def put_preference(key: str, value: str) -> None:
    store.vault("setting_set", {"key": PREF_PREFIX + key, "value": value})


def get_preference(key: str) -> str | None:
    found = store.vault("setting_get", {"key": PREF_PREFIX + key})
    return None if found is None else str(found)


def ensure_link(from_id: str, to_id: str, edge_type: str) -> str | None:
    try:
        created = store.create_link(from_id, to_id, edge_type)
    except JobError:
        return None
    if isinstance(created, dict):
        edge_id = created.get("id")
        return None if edge_id is None else str(edge_id)
    return None


def drop_link(from_id: str, to_id: str, edge_type: str) -> None:
    try:
        store.delete_link(from_id, to_id, edge_type)
    except JobError:
        return


def ensure_card(card: dict[str, Any]) -> None:
    card_id = str(card["id"])
    try:
        store.get_card(card_id)
    except JobError as exc:
        if exc.status != 404:
            raise
        store.create_card(
            str(card["note_id"]),
            str(card.get("front") or "card"),
            str(card.get("back") or ""),
            anchor_slug=str(card.get("anchor_slug") or ""),
            lane=str(card.get("lane") or "recall"),
            card_id=card_id,
        )
        if card.get("starred") is False:
            store.update_card(card_id, starred=False)
        return
    store.update_card(
        card_id,
        front=str(card.get("front") or ""),
        back=str(card.get("back") or ""),
        starred=bool(card.get("starred", True)),
        lane=str(card.get("lane") or "recall"),
    )


def drop_card(card_id: str) -> None:
    try:
        store.delete_card(card_id)
    except JobError:
        return


def live_nodes() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, title, path, created_at, updated_at, node_type, supertags, links] := "
        "*node{id, title, path, created_at, updated_at, node_type, supertags, links @ 'NOW'}"
    )


def live_edges() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, from_id, to_id, edge_type, created_at] := "
        "*edge{id, from_id, to_id, edge_type, created_at @ 'NOW'}"
    )


def review_cards() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] := "
        "*review_card{id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at}"
    )


def as_uuid(value: object) -> UUID:
    return value if isinstance(value, UUID) else UUID(str(value))


def as_float(value: object, default: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return default
    return float(value)


def as_opt_float(value: object) -> float | None:
    if value is None:
        return None
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    return float(value)


def as_str_list(value: object) -> list[str]:
    if isinstance(value, list):
        return [str(item) for item in value]
    return []
