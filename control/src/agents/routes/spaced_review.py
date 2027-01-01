"""Spaced-repetition review queue, ``/ca/review`` (Second-Mind merge).

RP media review stays on ``/review``. This family is FSRS cards, resurface and
unblock. Reads are ANY; writes are OVERSEER.
"""

from __future__ import annotations

import math
import time
from uuid import UUID

from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import open_store
from src.agents.review import cards, queue
from src.agents.review.fsrs import Rating
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request


def _run(work):
    try:
        return work(open_store())
    except KnowledgeError as err:
        raise err.job_error() from err


def _uuid(value: str, label: str = "id") -> UUID:
    try:
        return UUID(value)
    except ValueError as exc:
        # Path DELETEs name nothing with ``nope``; the inventory test wants 404
        # ``not found: <id>``. A bad UUID in the path is the same miss.
        raise JobError(f"not found: {value}", 404) from exc


def _now(request: Request, data: dict | None = None) -> float:
    if data is not None and data.get("now") is not None:
        value = b.number_arg(data, "now")
        assert value is not None
        return value
    raw = request.q("now", None)
    if raw:
        try:
            value = float(raw)
        except ValueError as exc:
            raise JobError("now must be a number") from exc
        if not math.isfinite(value):
            raise JobError("now must be a number")
        return value
    return time.time()


def _offset(request: Request, data: dict | None = None) -> int:
    if data is not None and data.get("utc_offset_secs") is not None:
        value = b.int_arg(data, "utc_offset_secs", -(24 * 3600), 24 * 3600)
        assert value is not None
        return value
    raw = request.q("utc_offset_secs", None)
    if not raw:
        return 0
    try:
        return int(raw)
    except ValueError as exc:
        raise JobError("utc_offset_secs must be an integer") from exc


def get_queue(request: Request) -> dict:
    now = _now(request)
    offset = _offset(request)
    lanes_raw = request.q("lanes", None)
    lanes = [part.strip() for part in lanes_raw.split(",") if part.strip()] if lanes_raw else None
    order = request.q("order", None) or "due"
    query = {"lanes": lanes, "order": order}
    return _run(lambda store: queue.get_queue(store, query, now, offset))


def get_settings(_request: Request) -> dict:
    return _run(lambda store: queue.get_settings(store).as_dict())


def _setting_int(data: dict, key: str, low: int, high: int, default: int) -> int:
    if key not in data or data[key] is None:
        return default
    value = b.int_arg(data, key, low, high)
    return default if value is None else value


def _setting_float(data: dict, key: str, default: float) -> float:
    if key not in data or data[key] is None:
        return default
    value = b.number_arg(data, key, optional=True)
    return default if value is None else value


def set_settings(request: Request) -> dict:
    data = b.body_of(request)
    defaults = queue.ReviewSettings()
    reminder = b.opt_text_arg(data, "reminder_time") if "reminder_time" in data else defaults.reminder_time
    settings = queue.ReviewSettings(
        desired_retention=_setting_float(data, "desired_retention", defaults.desired_retention),
        new_per_day=_setting_int(data, "new_per_day", 0, 9999, defaults.new_per_day),
        reviews_per_day=_setting_int(data, "reviews_per_day", 0, 9999, defaults.reviews_per_day),
        leech_lapses=_setting_int(data, "leech_lapses", 1, 99, defaults.leech_lapses),
        resurface_after_days=_setting_int(
            data, "resurface_after_days", 1, 3650, defaults.resurface_after_days
        ),
        resurface_per_day=_setting_int(data, "resurface_per_day", 0, 999, defaults.resurface_per_day),
        strict=bool(data["strict"]) if isinstance(data.get("strict"), bool) else defaults.strict,
        daily_target=_setting_int(data, "daily_target", 0, 9999, defaults.daily_target),
        reminder_time=reminder,
    )
    _run(lambda store: queue.set_settings(store, settings))
    return settings.as_dict()


def list_cards(request: Request) -> list[dict]:
    suspended = request.q("suspended", None)
    if suspended and suspended.lower() in {"1", "true", "yes"}:
        return _run(cards.list_suspended_cards)
    raw_note_id = request.q("note_id", None)
    note_id = _uuid(raw_note_id, "note_id") if raw_note_id else None
    return _run(lambda store: cards.list_cards(store, note_id))


def create_card(request: Request) -> dict:
    data = b.body_of(request)
    note_id = _uuid(str(data.get("note_id") or ""), "note_id")
    now = _now(request, data)
    return _run(
        lambda store: cards.create_card(
            store,
            note_id,
            now,
            anchor_slug=b.opt_text_arg(data, "anchor_slug"),
            front=b.opt_text_arg(data, "front"),
            back=b.opt_text_arg(data, "back"),
        )
    )


def get_card(request: Request) -> dict:
    card_id = _uuid(request.args[0] or "")
    return _run(lambda store: cards.get_card(store, card_id))


def update_card(request: Request) -> dict:
    data = b.body_of(request)
    card_id = _uuid(request.args[0] or "")
    now = _now(request, data)
    return _run(
        lambda store: cards.update_card_text(
            store, card_id, b.text_arg(data, "front"), b.text_arg(data, "back"), now
        )
    )


def delete_card(request: Request) -> None:
    card_id = _uuid(request.args[0] or "")
    _run(lambda store: cards.delete_card(store, card_id))


def grade_card(request: Request) -> dict:
    data = b.body_of(request)
    card_id = _uuid(request.args[0] or "")
    raw_passed = data.get("solver_passed")
    if raw_passed is not None and not isinstance(raw_passed, bool):
        raise JobError("solver_passed must be a boolean")
    solver_passed: bool | None = raw_passed
    rating: Rating | None = None
    if data.get("rating") is not None:
        rating = Rating.from_int(int(b.int_arg(data, "rating", 1, 4) or 0))
        if rating is None:
            raise JobError("rating must be an integer from 1 to 4")
    elif solver_passed is None:
        raise JobError("rating must be an integer from 1 to 4")
    now = _now(request, data)
    return _run(lambda store: cards.grade_card(store, card_id, rating, now, solver_passed=solver_passed))


def preview_card(request: Request) -> list[dict]:
    card_id = _uuid(request.args[0] or "")
    now = _now(request)
    return _run(lambda store: cards.preview_card(store, card_id, now))


def suspend_card(request: Request) -> dict:
    card_id = _uuid(request.args[0] or "")
    return _run(lambda store: cards.suspend_card(store, card_id))


def unsuspend_card(request: Request) -> dict:
    card_id = _uuid(request.args[0] or "")
    return _run(lambda store: cards.unsuspend_card(store, card_id))


def bury(request: Request) -> None:
    data = b.body_of(request)
    lane = b.text_arg(data, "lane")
    item_id = _uuid(str(data.get("id") or ""), "id")
    now = _now(request, data)
    offset = _offset(request, data)
    _run(lambda store: cards.bury(store, lane, item_id, now, offset))


def enqueue_revisit(request: Request) -> dict:
    data = b.body_of(request)
    idea_id = _uuid(str(data.get("idea_id") or ""), "idea_id")
    target_id = _uuid(str(data.get("target_id") or ""), "target_id")
    reason = b.text_arg(data, "reason")
    now = _now(request, data)
    rid = _run(lambda store: cards.enqueue_revisit(store, idea_id, target_id, reason, now))
    return {"id": str(rid)}


def dismiss_revisit(request: Request) -> None:
    data = b.body_of(request) if request.json else {}
    rid = _uuid(request.args[0] or "")
    now = _now(request, data)
    _run(lambda store: cards.dismiss_revisit(store, rid, now))


def get_status(request: Request) -> dict | None:
    now = _now(request)
    offset = _offset(request)
    return _run(lambda store: queue.get_status(store, now, offset))


def mark_seen(request: Request) -> None:
    data = b.body_of(request)
    note_id = _uuid(str(data.get("note_id") or ""), "note_id")
    now = _now(request, data)
    _run(lambda store: cards.mark_resurfaced_seen(store, note_id, now))


ROUTES = (
    Route("GET", "/ca/review/queue", ANY, get_queue),
    Route("GET", "/ca/review/settings", ANY, get_settings),
    Route("PUT", "/ca/review/settings", OVERSEER, set_settings),
    Route("GET", "/ca/review/cards", ANY, list_cards),
    Route("POST", "/ca/review/cards", OVERSEER, create_card),
    Route("GET", "/ca/review/cards/{id}", ANY, get_card),
    Route("PATCH", "/ca/review/cards/{id}", OVERSEER, update_card),
    Route("DELETE", "/ca/review/cards/{id}", OVERSEER, delete_card),
    Route("POST", "/ca/review/cards/{id}/grade", OVERSEER, grade_card),
    Route("GET", "/ca/review/cards/{id}/preview", ANY, preview_card),
    Route("POST", "/ca/review/cards/{id}/suspend", OVERSEER, suspend_card),
    Route("POST", "/ca/review/cards/{id}/unsuspend", OVERSEER, unsuspend_card),
    Route("POST", "/ca/review/bury", OVERSEER, bury),
    Route("POST", "/ca/review/revisits", OVERSEER, enqueue_revisit),
    Route("POST", "/ca/review/revisits/{id}/dismiss", OVERSEER, dismiss_revisit),
    Route("POST", "/ca/review/resurface/seen", OVERSEER, mark_seen),
    Route("GET", "/ca/review/status", ANY, get_status),
)
