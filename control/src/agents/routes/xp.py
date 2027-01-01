"""Planner XP award log, ``/ca/xp``.

Reads are GET. Awards, sweeps, and the one-time backfill are POST.
Gamification stays optional: the summary reports ``enabled`` from
``gamification.enabled`` (off unless that preference is true). Awards are
still recorded when the preference is off. No UI is added here.
"""

from __future__ import annotations

import math

from src.agents.planner import xp
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request


def _now(request: Request, data: dict | None = None) -> float | None:
    if data is not None and data.get("now") is not None:
        value = b.number_arg(data, "now", optional=True)
        return None if value is None else float(value)
    raw = request.q("now", None)
    if not raw:
        return None
    try:
        value = float(raw)
    except ValueError as exc:
        raise JobError("now must be a number") from exc
    if not math.isfinite(value):
        raise JobError("now must be a number")
    return value


def _offset(request: Request, data: dict | None = None) -> int | None:
    if data is not None and data.get("utc_offset_secs") is not None:
        value = b.int_arg(data, "utc_offset_secs", -86400, 86400, optional=True)
        return None if value is None else int(value)
    raw = request.q("utc_offset_secs", None)
    if not raw:
        return None
    try:
        return int(raw)
    except ValueError as exc:
        raise JobError("utc_offset_secs must be an integer") from exc


def get_summary(request: Request) -> dict:
    return xp.summary(_now(request), _offset(request))


def get_awards(request: Request) -> list:
    return xp.awards(_now(request), _offset(request))


def post_sweep(request: Request) -> dict:
    data = b.body(request)
    return xp.sweep(_now(request, data), _offset(request, data))


def post_backfill(request: Request) -> dict:
    data = b.body(request)
    return xp.backfill(_now(request, data), _offset(request, data))


ROUTES = (
    Route("GET", "/ca/xp", ANY, get_summary),
    Route("GET", "/ca/xp/awards", ANY, get_awards),
    Route("POST", "/ca/xp/sweep", OVERSEER, post_sweep),
    Route("POST", "/ca/xp/backfill", OVERSEER, post_backfill),
)
