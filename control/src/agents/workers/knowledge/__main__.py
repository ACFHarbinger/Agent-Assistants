"""``python -m src.agents.workers.knowledge``: Cozo knowledge store (notes, graph, embeddings)."""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

from src.agents.workers.knowledge import cards, graph, habits, hygiene, notes, semantic
from src.agents.workers.knowledge import vault as vault_ops
from src.agents.workers.knowledge import xp as xp_ops
from src.agents.workers.knowledge.engine import engine_for
from src.agents.workers.protocol import serve
from src.shared.errors import JobError


def _params(raw: object) -> dict[str, Any]:
    if not isinstance(raw, dict):
        raise JobError("params must be an object", 400)
    return raw


def _db(params: dict[str, Any]) -> str:
    value = params.get("db")
    if not isinstance(value, str) or not value:
        raise JobError("db must be a non-empty string", 400)
    return value


def _text(
    params: dict[str, Any], key: str, default: str | None = None, *, required: bool = True
) -> str:
    if key not in params or params[key] is None:
        if required and default is None:
            raise JobError(f"{key} must be a string", 400)
        return default or ""
    value = params[key]
    if not isinstance(value, str):
        raise JobError(f"{key} must be a string", 400)
    return value


def _opt_text(params: dict[str, Any], key: str) -> str | None:
    if key not in params:
        return None
    value = params[key]
    if value is None:
        return None
    if not isinstance(value, str):
        raise JobError(f"{key} must be a string or null", 400)
    return value


def _opt_bool(params: dict[str, Any], key: str) -> bool | None:
    if key not in params:
        return None
    value = params[key]
    if value is None:
        return None
    if not isinstance(value, bool):
        raise JobError(f"{key} must be a boolean or null", 400)
    return value


def _opt_str_list(params: dict[str, Any], key: str) -> list[str] | None:
    if key not in params:
        return None
    value = params[key]
    if value is None:
        return None
    if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
        raise JobError(f"{key} must be a list of strings or null", 400)
    return value


def _int(params: dict[str, Any], key: str, default: int, *, low: int = 1, high: int = 50) -> int:
    value = params.get(key, default)
    if value is None:
        return default
    if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
        raise JobError(f"{key} must be an integer from {low} to {high}", 400)
    return value


def _float(params: dict[str, Any], key: str) -> float:
    value = params.get(key)
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise JobError(f"{key} must be a number", 400)
    return float(value)


def _bool(params: dict[str, Any], key: str) -> bool:
    value = params.get(key)
    if not isinstance(value, bool):
        raise JobError(f"{key} must be a boolean", 400)
    return value


def _with_engine(work: Callable[..., object]) -> Callable[[object], object]:
    def handler(raw: object) -> object:
        params = _params(raw)
        return work(engine_for(_db(params)), params)

    return handler


def _status(engine, params: dict[str, Any]) -> object:
    report = engine.status()
    report["embeddings"] = semantic.coverage(engine)
    return report


def _notes_create(engine, params: dict[str, Any]) -> object:
    return notes.create_note(
        engine,
        _text(params, "title"),
        _text(params, "body", "", required=False),
        path=_text(params, "path", "", required=False),
        supertags=_opt_str_list(params, "supertags") or [],
        node_type=_text(params, "node_type", "note", required=False) or "note",
        note_id=_opt_text(params, "id"),
    )


def _notes_update(engine, params: dict[str, Any]) -> object:
    return notes.update_note(
        engine,
        _text(params, "id"),
        title=_opt_text(params, "title"),
        body=_opt_text(params, "body"),
        path=_opt_text(params, "path"),
        supertags=_opt_str_list(params, "supertags"),
    )


def _cards_create(engine, params: dict[str, Any]) -> object:
    return cards.create_card(
        engine,
        _text(params, "note_id"),
        _text(params, "front"),
        _text(params, "back", "", required=False),
        anchor_slug=_text(params, "anchor_slug", "", required=False),
        lane=_text(params, "lane", "recall", required=False) or "recall",
        card_id=_opt_text(params, "id"),
    )


def _cards_update(engine, params: dict[str, Any]) -> object:
    return cards.update_card(
        engine,
        _text(params, "id"),
        front=_opt_text(params, "front"),
        back=_opt_text(params, "back"),
        starred=_opt_bool(params, "starred"),
        lane=_opt_text(params, "lane"),
    )


def _hyperedges_create(engine, params: dict[str, Any]) -> object:
    members = _opt_str_list(params, "member_ids")
    if not members:
        raise JobError("member_ids must be a list of strings", 400)
    return graph.create_hyperedge(
        engine,
        members,
        title=_text(params, "title", "", required=False),
        relation=_text(params, "relation", "", required=False),
        hyperedge_id=_opt_text(params, "id"),
    )


serve(
    {
        "status": _with_engine(_status),
        "migrate": _with_engine(
            lambda engine, params: {
                "applied_version": engine.migrate(),
                **engine.status(),
                "xp_backfill": xp_ops.run_pending_award_backfill(engine),
            }
        ),
        "notes_list": _with_engine(
            lambda engine, params: notes.list_notes(engine, params.get("node_type", "note"))
        ),
        "notes_get": _with_engine(
            lambda engine, params: notes.get_note(engine, _text(params, "id"))
        ),
        "notes_create": _with_engine(_notes_create),
        "notes_update": _with_engine(_notes_update),
        "notes_delete": _with_engine(
            lambda engine, params: notes.delete_note(engine, _text(params, "id"))
        ),
        "cards_list": _with_engine(
            lambda engine, params: cards.list_cards(engine, _opt_text(params, "note_id"))
        ),
        "cards_get": _with_engine(
            lambda engine, params: cards.get_card(engine, _text(params, "id"))
        ),
        "cards_create": _with_engine(_cards_create),
        "cards_update": _with_engine(_cards_update),
        "cards_delete": _with_engine(
            lambda engine, params: cards.delete_card(engine, _text(params, "id"))
        ),
        "vocabulary": _with_engine(lambda engine, params: graph.vocabulary(engine)),
        "links_list": _with_engine(
            lambda engine, params: graph.list_links(engine, _text(params, "node_id"))
        ),
        "links_create": _with_engine(
            lambda engine, params: graph.create_link(
                engine, _text(params, "from_id"), _text(params, "to_id"), _text(params, "edge_type")
            )
        ),
        "links_delete": _with_engine(
            lambda engine, params: graph.delete_link(
                engine, _text(params, "from_id"), _text(params, "to_id"), _text(params, "edge_type")
            )
        ),
        "links_delete_id": _with_engine(
            lambda engine, params: graph.delete_link_by_id(engine, _text(params, "id"))
        ),
        "hyperedges_create": _with_engine(_hyperedges_create),
        "hyperedges_get": _with_engine(
            lambda engine, params: graph.get_hyperedge(engine, _text(params, "id"))
        ),
        "hyperedges_delete": _with_engine(
            lambda engine, params: graph.delete_hyperedge(engine, _text(params, "id"))
        ),
        "graph": _with_engine(
            lambda engine, params: graph.neighborhood(
                engine, _text(params, "node_id"), _int(params, "depth", 1, low=1, high=3)
            )
        ),
        "search": _with_engine(
            lambda engine, params: notes.search_fts(engine, _text(params, "query"))
        ),
        "search_semantic": _with_engine(
            lambda engine, params: semantic.search_semantic(
                engine, _text(params, "query"), _int(params, "limit", 10)
            )
        ),
        "similar_notes": _with_engine(
            lambda engine, params: semantic.similar_notes(
                engine, _text(params, "id"), _int(params, "k", 10)
            )
        ),
        "reindex": _with_engine(lambda engine, params: semantic.reindex(engine)),
        "vault": _with_engine(lambda engine, params: vault_ops.dispatch(engine, params)),
        "lab_upsert": _with_engine(lambda engine, params: vault_ops.lab_upsert(engine, params)),
        "query": _with_engine(lambda engine, params: vault_ops.read_query(engine, params)),
        "hygiene_record": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_record", params)
        ),
        "hygiene_renames": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_renames", params)
        ),
        "hygiene_apply": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_apply", params)
        ),
        "hygiene_dismiss": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_dismiss", params)
        ),
        "hygiene_log": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_log", params)
        ),
        "hygiene_undo": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_undo", params)
        ),
        "hygiene_dormant": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_dormant", params)
        ),
        "hygiene_unblock": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_unblock", params)
        ),
        "hygiene_unblock_dismiss": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_unblock_dismiss", params)
        ),
        "hygiene_duplicates": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_duplicates", params)
        ),
        "hygiene_duplicate_dismiss": _with_engine(
            lambda engine, params: hygiene.dispatch(engine, "hygiene_duplicate_dismiss", params)
        ),
        "habits_seed": _with_engine(lambda engine, params: habits.ensure_habits(engine)),
        "habits_load": _with_engine(lambda engine, params: habits.load_logs(engine)),
        "habits_checkin": _with_engine(
            lambda engine, params: habits.checkin(
                engine,
                _text(params, "habit_id"),
                _float(params, "now"),
                _bool(params, "done"),
            )
        ),
        "habits_restore": _with_engine(
            lambda engine, params: habits.restore_logs(engine, params.get("logs"))
        ),
        "habits_reset": _with_engine(lambda engine, params: habits.reset_logs(engine)),
        "xp": _with_engine(
            lambda engine, params: xp_ops.dispatch(engine, _text(params, "op"), params)
        ),
    }
)
