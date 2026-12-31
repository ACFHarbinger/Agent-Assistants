"""HTTP handlers for ``/today``."""

from __future__ import annotations

import math
import time

from src.dashboard.today import service
from src.shared.errors import JobError
from src.shared.request import Request


def _now(request: Request) -> float:
    data = request.body
    if data.get("now") is not None:
        try:
            value = float(data["now"])
        except (TypeError, ValueError) as exc:
            raise JobError("now must be a number") from exc
        if not math.isfinite(value):
            raise JobError("now must be a number")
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


def get_today(request: Request) -> dict:
    return service.snapshot(_now(request))


def checkin_habit(request: Request) -> dict:
    habit_id = request.args[0] or ""
    body = request.body
    if "done" in body:
        done = body["done"]
        if not isinstance(done, bool):
            raise JobError("done must be a boolean")
    else:
        done = True
    return service.habits.checkin(habit_id, _now(request), done)


def capture_inbox(request: Request) -> dict:
    title = request.body.get("title")
    if not isinstance(title, str):
        raise JobError("title is required")
    return service.capture_inbox(title, _now(request))


def set_task_status(request: Request) -> dict:
    item_id = request.args[0] or ""
    status = request.body.get("status")
    if not isinstance(status, str) or not status.strip():
        raise JobError("status is required")
    return service.set_task_status(item_id, status.strip(), _now(request))


def grade_card(request: Request) -> dict:
    card_id = request.args[0] or ""
    body = request.body
    rating = body.get("rating")
    if rating is not None:
        if isinstance(rating, bool) or not isinstance(rating, int):
            raise JobError("rating must be an integer")
    solver = body.get("solver")
    if solver is not None and solver not in ("fail", "pass"):
        raise JobError("solver must be fail or pass")
    return service.grade_card(card_id, _now(request), rating=rating, solver=solver)
