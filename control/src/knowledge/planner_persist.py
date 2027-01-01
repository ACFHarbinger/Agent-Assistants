"""Planner / review persistence on the native knowledge store client.

Control stays standard-library only. Reads use ``store.query`` (read-only
Datalog). Writes use note, link, card, and vault methods, including planner
vault ops for the typed relations. The JSON snapshot in ``app_setting`` is a
cache; typed rows remain the source of truth after a reset.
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


def clear_snapshot() -> None:
    store.vault("setting_set", {"key": SNAPSHOT_KEY, "value": ""})


def put_node(record: dict[str, Any]) -> None:
    payload = dict(record)
    payload.pop("search_text", None)
    store.vault("note_put", payload)


def retract_node(node_id: str) -> None:
    store.vault("note_retract", {"id": node_id})


def put_anchors(note_id: str, anchors: list[dict[str, Any]]) -> None:
    store.vault("anchors_put", {"id": note_id, "anchors": anchors})


def put_preference(key: str, value: str) -> None:
    store.vault("planner_pref_put", {"key": key, "value": value})
    store.vault("setting_set", {"key": PREF_PREFIX + key, "value": value})


def get_preference(key: str) -> str | None:
    found = store.vault("setting_get", {"key": PREF_PREFIX + key})
    return None if found is None else str(found)


def put_work_item(row: dict[str, Any]) -> None:
    store.vault("planner_work_put", row)


def drop_work_item(node_id: str) -> None:
    store.vault("planner_work_rm", {"node_id": node_id})


def put_schedule(row: dict[str, Any]) -> None:
    store.vault("planner_schedule_put", row)


def put_status(node_id: str, at: float, status: str) -> None:
    store.vault("planner_status_put", {"node_id": node_id, "at": at, "status": status})


def put_recurrence(row: dict[str, Any]) -> None:
    store.vault("planner_recurrence_put", row)


def drop_recurrence(recurrence_id: str) -> None:
    store.vault("planner_recurrence_rm", {"id": recurrence_id})


def put_exception(row: dict[str, Any]) -> None:
    store.vault("planner_exception_put", row)


def put_occurrence(row: dict[str, Any]) -> None:
    store.vault("planner_occurrence_put", row)


def put_card(card: dict[str, Any]) -> None:
    store.vault("planner_card_put", card)


def put_card_state(state: dict[str, Any]) -> None:
    store.vault("planner_state_put", state)


def put_review_log(row: dict[str, Any]) -> None:
    store.vault("planner_log_put", row)


def drop_review_log(log_id: str) -> None:
    store.vault("planner_log_rm", {"id": log_id})


def put_edge(edge: dict[str, Any]) -> str | None:
    result = store.vault("planner_edge_put", edge)
    if isinstance(result, dict) and result.get("id") is not None:
        return str(result["id"])
    edge_id = edge.get("id")
    return None if edge_id is None else str(edge_id)


def retract_edge(edge_id: str) -> None:
    store.vault("planner_edge_retract", {"id": edge_id})


def put_resurface(row: dict[str, Any]) -> None:
    store.vault("planner_resurface_put", row)


def put_revisit(row: dict[str, Any]) -> None:
    store.vault("planner_revisit_put", row)


def put_weights(name: str, weights: list[float], updated_at: float = 0.0) -> None:
    store.vault(
        "planner_weights_put",
        {"name": name, "weights": list(weights), "updated_at": updated_at},
    )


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
        put_card(card)
        return
    store.update_card(
        card_id,
        front=str(card.get("front") or ""),
        back=str(card.get("back") or ""),
        starred=bool(card.get("starred", True)),
        lane=str(card.get("lane") or "recall"),
    )
    put_card(card)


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


def live_anchors() -> list[dict[str, Any]]:
    anchors = query_rows("?[note_id, slug, kind, excerpt] := *anchor{note_id, slug, kind, excerpt}")
    details = {
        (str(row.get("note_id")), str(row.get("slug") or "")): row
        for row in query_rows(
            "?[note_id, slug, starred, offset, text] := "
            "*vault_anchor_detail{note_id, slug, starred, offset, text}"
        )
    }
    out: list[dict[str, Any]] = []
    for row in anchors:
        detail = details.get((str(row.get("note_id")), str(row.get("slug") or "")), {})
        try:
            offset = int(detail.get("offset") or 0)
        except (TypeError, ValueError):
            offset = 0
        out.append(
            {
                "note_id": row.get("note_id"),
                "slug": str(row.get("slug") or ""),
                "kind": str(row.get("kind") or ""),
                "excerpt": str(row.get("excerpt") or ""),
                "starred": bool(detail.get("starred")),
                "offset": offset,
                "text": str(detail.get("text") or ""),
            }
        )
    return out


def work_items() -> list[dict[str, Any]]:
    return query_rows(
        "?[node_id, priority, estimate_min] := *work_item{node_id, priority, estimate_min}"
    )


def live_schedules() -> list[dict[str, Any]]:
    return query_rows(
        "?[node_id, starts_at, ends_at, due_at, all_day, tz, location] := "
        "*schedule{node_id, starts_at, ends_at, due_at, all_day, tz, location @ 'NOW'}"
    )


def status_events() -> list[dict[str, Any]]:
    return query_rows("?[node_id, at, status] := *status_event{node_id, at, status}")


def recurrences() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, node_id, rrule, dtstart, tz, mode] := "
        "*recurrence{id, node_id, rrule, dtstart, tz, mode}"
    )


def recurrence_exceptions() -> list[dict[str, Any]]:
    return query_rows(
        "?[recurrence_id, occurrence_key, kind, starts_at, ends_at] := "
        "*recurrence_exception{recurrence_id, occurrence_key, kind, starts_at, ends_at}"
    )


def occurrence_logs() -> list[dict[str, Any]]:
    return query_rows(
        "?[recurrence_id, occurrence_key, outcome, at] := "
        "*occurrence_log{recurrence_id, occurrence_key, outcome, at}"
    )


def preferences() -> list[dict[str, Any]]:
    return query_rows("?[key, value] := *planner_preference{key, value}")


def review_cards() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at] := "
        "*review_card{id, note_id, anchor_slug, lane, starred, front, back, created_at, updated_at}"
    )


def review_states() -> list[dict[str, Any]]:
    return query_rows(
        "?[card_id, state, stability, difficulty, due, last_review, reps, lapses, "
        "suspended, buried_until, leech, params] := "
        "*review_card_state{card_id, state, stability, difficulty, due, last_review, "
        "reps, lapses, suspended, buried_until, leech, params}"
    )


def review_logs() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, card_id, rating, at, state_before, elapsed_days, scheduled_days, "
        "stability, difficulty] := "
        "*review_log{id, card_id, rating, at, state_before, elapsed_days, scheduled_days, "
        "stability, difficulty}"
    )


def review_weights() -> list[dict[str, Any]]:
    return query_rows("?[name, weights] := *review_parameters{name, weights}")


def resurface_rows() -> list[dict[str, Any]]:
    return query_rows(
        "?[note_id, last_seen_at, buried_until] := "
        "*review_resurface{note_id, last_seen_at, buried_until}"
    )


def revisit_rows() -> list[dict[str, Any]]:
    return query_rows(
        "?[id, idea_id, target_id, reason, created_at, dismissed_at, buried_until] := "
        "*review_revisit{id, idea_id, target_id, reason, created_at, dismissed_at, buried_until}"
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
