"""Blind checkpoint tournament on the existing Bradley-Terry fit.

Pick order does not change the ranking. The tournament never names a winner;
the overseer does. Keep the tournament only if it separates checkpoints within
24 picks.
"""

from __future__ import annotations

from src.dashboard.review.blind import bt as blind_bt
from src.shared.errors import JobError

PICK_CAP = 24
REPLAY_PICKS = 30
ADVISORY = "advisory; the overseer picks the checkpoint"

_STATE: dict = {
    "id": "checkpoint-tournament",
    "checkpoints": [],
    "picks": [],
}


def _clean_items(items: list[str]) -> list[str]:
    out = []
    seen = set()
    for item in items:
        if not isinstance(item, str) or not item or item in seen:
            continue
        seen.add(item)
        out.append(item)
    if len(out) < 2:
        raise JobError("tournament needs at least two checkpoints")
    return out


def _outcomes(picks: list[dict]) -> list[tuple[str, str]]:
    out = []
    for pick in picks:
        if not isinstance(pick, dict):
            continue
        winner, loser = pick.get("winner"), pick.get("loser")
        if isinstance(winner, str) and isinstance(loser, str) and winner != loser:
            out.append((winner, loser))
    return out


def ranking(items: list[str], picks: list[dict]) -> dict:
    items = _clean_items(items)
    outcomes = sorted(_outcomes(picks))
    if len(outcomes) != len(picks) or any(a not in items or b not in items for a, b in outcomes):
        raise JobError("pick must name two checkpoints in this tournament")
    fit = blind_bt.bt_fit(items, outcomes)
    boot = blind_bt.bt_bootstrap(items, outcomes)
    order = sorted(items, key=lambda name: (-fit["ratings"][name], name))
    rows = []
    for name in order:
        rows.append({
            "item": name,
            "rating": boot[name]["rating"],
            "ci95": [boot[name]["lo"], boot[name]["hi"]],
            "estimable": name not in fit["separated"] and name not in fit["unrated"],
        })
    return {
        "advisory": True,
        "picks_winner": False,
        "winner": None,
        "note": ADVISORY,
        "n_picks": len(outcomes),
        "order": order,
        "leaderboard": rows,
        "mle_exists": fit["mle_exists"],
        "method": "bradley-terry",
        "source": "control/src/dashboard/review/blind/bt.py",
    }


def replay_both_ways(items: list[str], picks: list[dict]) -> dict:
    forward = ranking(items, picks)
    backward = ranking(items, list(reversed(picks)))
    return {
        "forward": forward["order"],
        "backward": backward["order"],
        "same": forward["order"] == backward["order"],
        "n_picks": forward["n_picks"],
        "advisory": True,
        "winner": None,
    }


def _separated(board: dict) -> bool:
    rows = board.get("leaderboard") or []
    if len(rows) < 2 or not board["mle_exists"]:
        return False
    top = rows[0]
    top_lo = top["ci95"][0]
    return all(top_lo > other["ci95"][1] for other in rows[1:])


def keep_drop(items: list[str], picks: list[dict], *, limit: int = PICK_CAP) -> dict:
    limit = min(PICK_CAP, max(1, limit))
    used = picks[:limit]
    board = ranking(items, used)
    separated = _separated(board) and len(_outcomes(used)) >= 1
    enough = len(_outcomes(used)) >= limit
    if not enough:
        decision = "undecided"
        reason = f"need {limit} picks before keep or drop"
    elif not board["mle_exists"]:
        decision = "drop"
        reason = "ratings cannot be estimated jointly from these picks"
    elif separated:
        decision = "keep"
        reason = f"intervals separate within {limit} picks"
    else:
        decision = "drop"
        reason = f"intervals still overlap after {limit} picks"
    return {
        "decision": decision,
        "separated": separated,
        "picks": len(_outcomes(used)),
        "limit": limit,
        "reason": reason,
        "order": board["order"],
        "advisory": True,
        "picks_winner": False,
        "winner": None,
        "note": ADVISORY,
    }


def start(checkpoints: list[str]) -> dict:
    _STATE["checkpoints"] = _clean_items(checkpoints)
    _STATE["picks"] = []
    return status()


def record_pick(winner: str, loser: str) -> dict:
    items = _STATE["checkpoints"]
    if winner not in items or loser not in items or winner == loser:
        raise JobError("pick must name two checkpoints in this tournament")
    _STATE["picks"].append({"winner": winner, "loser": loser})
    return status()


def status() -> dict:
    items = list(_STATE["checkpoints"])
    picks = list(_STATE["picks"])
    board = ranking(items, picks) if len(items) >= 2 else {
        "order": items, "leaderboard": [], "n_picks": 0, "advisory": True,
        "picks_winner": False, "winner": None, "note": ADVISORY,
        "method": "bradley-terry",
        "source": "control/src/dashboard/review/blind/bt.py",
    }
    nxt = None
    if len(items) >= 2:
        stats = {"items": {}}
        by_item = {row["item"]: row for row in board.get("leaderboard", [])}
        for name in items:
            row = by_item.get(name, {"rating": 0.0, "ci95": [0.0, 0.0]})
            votes = sum(1 for p in picks if name in (p.get("winner"), p.get("loser")))
            span = (row["ci95"][1] - row["ci95"][0]) / 3.92
            stats["items"][name] = {"rating": row["rating"], "var": span ** 2, "votes": votes}
        nxt = blind_bt.next_pair(stats)
    verdict = keep_drop(items, picks) if len(items) >= 2 else {
        "decision": "undecided", "winner": None, "advisory": True, "picks_winner": False,
    }
    return {
        "id": _STATE["id"],
        "checkpoints": items,
        "picks": picks,
        "next_pair": nxt,
        "ranking": board,
        "keep_drop": verdict,
        "advisory": True,
        "picks_winner": False,
        "winner": None,
        "note": ADVISORY,
        "blind": True,
    }


def thirty_pick_fixture() -> tuple[list[str], list[dict]]:
    """Thirty recorded picks over four checkpoints, for the order-independence replay."""
    items = ["ckpt-a", "ckpt-b", "ckpt-c", "ckpt-d"]
    # ckpt-d strongest, then c, then b, then a. Mix of directions so the graph is connected.
    sequence = [
        ("ckpt-d", "ckpt-a"), ("ckpt-c", "ckpt-a"), ("ckpt-b", "ckpt-a"),
        ("ckpt-d", "ckpt-b"), ("ckpt-c", "ckpt-b"), ("ckpt-d", "ckpt-c"),
        ("ckpt-d", "ckpt-a"), ("ckpt-c", "ckpt-a"), ("ckpt-d", "ckpt-b"),
        ("ckpt-b", "ckpt-a"), ("ckpt-c", "ckpt-b"), ("ckpt-d", "ckpt-c"),
        ("ckpt-a", "ckpt-b"),  # one upset
        ("ckpt-d", "ckpt-a"), ("ckpt-c", "ckpt-a"), ("ckpt-d", "ckpt-b"),
        ("ckpt-c", "ckpt-b"), ("ckpt-d", "ckpt-c"), ("ckpt-b", "ckpt-a"),
        ("ckpt-d", "ckpt-a"), ("ckpt-c", "ckpt-a"), ("ckpt-d", "ckpt-b"),
        ("ckpt-d", "ckpt-c"), ("ckpt-c", "ckpt-b"),
        ("ckpt-b", "ckpt-c"),  # one upset
        ("ckpt-d", "ckpt-a"), ("ckpt-c", "ckpt-a"), ("ckpt-d", "ckpt-b"),
        ("ckpt-b", "ckpt-a"), ("ckpt-d", "ckpt-c"),
    ]
    picks = [{"winner": w, "loser": l} for w, l in sequence]
    if len(picks) != REPLAY_PICKS:
        raise RuntimeError(f"fixture must have {REPLAY_PICKS} picks")
    return items, picks
