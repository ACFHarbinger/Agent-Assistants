"""Today snapshot and the four allowed writes, on the AA planner/review store."""

from __future__ import annotations

import math
from typing import Any
from uuid import UUID

from src.agents.planner import items
from src.agents.planner.errors import KnowledgeError
from src.agents.planner.store import open_store
from src.agents.review import cards, queue
from src.agents.review.fsrs import Rating
from src.dashboard import time_log
from src.dashboard.today import habits
from src.dashboard.today.day import (
    TIMEZONE,
    habit_day_bounds_at,
    habit_day_iso,
)
from src.shared.errors import JobError

PASS_RATINGS = frozenset({Rating.HARD.value, Rating.GOOD.value, Rating.EASY.value})


def _run(work):
    try:
        return work(open_store())
    except KnowledgeError as err:
        raise err.job_error() from err


def _uuid(value: str) -> UUID:
    try:
        return UUID(value)
    except ValueError as exc:
        raise JobError(f"not found: {value}", 404) from exc


def _require_now(now: float) -> float:
    if not math.isfinite(now):
        raise JobError("now must be a number")
    return now


def _is_committed(item: dict, day_start: float, day_end: float) -> bool:
    if item.get("kind") != "task":
        return False
    if item.get("status") in ("done", "dropped"):
        return False
    if item.get("status") == "in_progress":
        return True
    sched = item.get("schedule") or {}
    due = sched.get("due_at")
    starts = sched.get("starts_at")
    if due is not None and due < day_end:
        return True
    if starts is not None and day_start <= starts < day_end:
        return True
    return False


def _card_row(item: dict) -> dict[str, Any]:
    anchor = item.get("anchor_slug") or ""
    return {
        "id": item.get("id"),
        "note_id": item.get("note_id"),
        "title": item.get("title") or "",
        "front": item.get("front") or "",
        "back": item.get("back") or "",
        "anchor_slug": anchor,
        "drill": bool(anchor),
        "due": item.get("due"),
        "state": item.get("card_state") or item.get("state"),
        "lane": item.get("lane") or "recall",
    }


def snapshot(now: float) -> dict[str, Any]:
    now = _require_now(now)
    day_start, day_end = habit_day_bounds_at(now)

    def work(store):
        inbox = items.list_items(store, {"inbox": True})
        tasks = [
            item
            for item in items.list_items(store, {"kind": "task"})
            if _is_committed(item, day_start, day_end)
        ]
        # Lisbon is UTC+0 in winter and UTC+1 in summer; FSRS queue uses a
        # fixed offset, so pass the offset of this instant.
        from src.dashboard.today.day import local_now

        offset = int(local_now(now).utcoffset().total_seconds())
        queued = queue.get_queue(store, {"lanes": ["recall"]}, now, offset)
        cards_due = [_card_row(row) for row in queued.get("items") or []]
        return {
            "day": habit_day_iso(now),
            "timezone": TIMEZONE,
            "day_start": "04:00",
            "habits": habits.list_today(now),
            "week": habits.list_week(now),
            "hours": time_log.list_week(now),
            "inbox": inbox,
            "tasks": tasks,
            "cards": cards_due,
        }

    return _run(work)


def capture_inbox(title: str, now: float) -> dict[str, Any]:
    now = _require_now(now)
    title = (title or "").strip()
    if not title:
        raise JobError("title is empty")
    return _run(lambda store: items.create(store, "task", title, None, 0, now))


def set_task_status(item_id: str, status: str, now: float) -> dict[str, Any]:
    now = _require_now(now)
    uid = _uuid(item_id)
    return _run(lambda store: items.change_status(store, uid, status, now))


def grade_card(
    card_id: str,
    now: float,
    rating: int | None = None,
    solver: str | None = None,
) -> dict[str, Any]:
    now = _require_now(now)
    uid = _uuid(card_id)

    def work(store):
        card = cards.get_card(store, uid)
        drill = bool((card.get("anchor_slug") or "").strip())
        chosen = rating
        if drill:
            if solver == "fail":
                chosen = Rating.AGAIN.value
            elif solver == "pass":
                if chosen not in PASS_RATINGS:
                    raise JobError("a passed drill needs Hard, Good or Easy")
            else:
                raise JobError("a drill grade needs solver fail or pass")
        if chosen is None:
            raise JobError("rating is required")
        parsed = Rating.from_int(int(chosen))
        if parsed is None:
            raise JobError("rating must be 1, 2, 3 or 4")
        return cards.grade_card(store, uid, parsed, now)

    return _run(work)
