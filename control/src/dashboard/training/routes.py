"""HTTP handlers for the advisory report card and checkpoint tournament."""

from __future__ import annotations

from src.dashboard.training import report, tournament
from src.shared.errors import JobError
from src.shared.request import Request


def card(r: Request):
    name = r.args[0] if r.args else r.q("run")
    if not name:
        raise JobError("run name required")
    return report.card_for_run(name)


def tournament_status(_r: Request):
    return tournament.status()


def tournament_start(r: Request):
    body = r.body if isinstance(r.body, dict) else {}
    checkpoints = body.get("checkpoints")
    if not isinstance(checkpoints, list):
        raise JobError("checkpoints must be a list")
    return tournament.start([str(x) for x in checkpoints])


def tournament_pick(r: Request):
    body = r.body if isinstance(r.body, dict) else {}
    winner, loser = body.get("winner"), body.get("loser")
    if not isinstance(winner, str) or not isinstance(loser, str):
        left, right, choice = body.get("left"), body.get("right"), body.get("choice")
        if choice == "left" and isinstance(left, str) and isinstance(right, str):
            winner, loser = left, right
        elif choice == "right" and isinstance(left, str) and isinstance(right, str):
            winner, loser = right, left
        else:
            raise JobError("pick needs winner and loser, or left/right/choice")
    return tournament.record_pick(winner, loser)


def tournament_replay(r: Request):
    body = r.body if isinstance(r.body, dict) else {}
    items = body.get("checkpoints")
    picks = body.get("picks")
    if not isinstance(items, list) or not isinstance(picks, list):
        items, picks = tournament.thirty_pick_fixture()
    return tournament.replay_both_ways([str(x) for x in items], picks)
