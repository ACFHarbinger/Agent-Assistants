"""State projections and claim-conflict checks for the structured JSONL agent bus."""

from __future__ import annotations

import sys
from collections.abc import Mapping, Sequence
from datetime import UTC, datetime, timedelta
from pathlib import Path
from typing import Any

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from ci.agent import bus_log
from common import gpu_lock


def project_state(
    events: Sequence[Mapping[str, Any]],
    *,
    now: datetime | None = None,
    stale_after: timedelta = bus_log.STALE_AFTER,
    bus_path_name: str = "events.jsonl",
    inventory: bool = True,
) -> dict[str, Any]:
    """Project open claims, GPU slots, task board, unanswered questions, and feed from events."""
    ref_now = (now or bus_log.utc_now()).astimezone(UTC)
    open_claims: list[dict[str, Any]] = []
    board: dict[str, dict[str, Any]] = {}
    questions: dict[str, dict[str, Any]] = {}
    feed: list[dict[str, Any]] = []

    for idx, ev in enumerate(events, start=1):
        ev_id = str(ev["id"])
        ev_type = str(ev["type"])
        sender = str(ev["from"])
        sender_key = bus_log.canonical_agent(sender)
        ts_dt = bus_log.parse_utc(str(ev["ts"]))
        refs = ev.get("refs") or {}
        files = list(refs.get("files") or [])
        gpu_slots = list(refs.get("gpu_slot") or [])
        task = ev.get("task")
        title = bus_log._event_title(ev)
        line_no = int(ev.get("_line", idx))

        if ev_type == "claim":
            open_claims.append(
                {
                    "id": ev_id,
                    "line": line_no,
                    "ts": ts_dt.strftime("%Y-%m-%dT%H:%M"),
                    "ts_utc": str(ev["ts"]),
                    "agent": sender_key,
                    "agent_label": sender,
                    "title": title,
                    "task": task,
                    "files": files,
                    "gpu_slot_ids": gpu_slots,
                    "_ts_dt": ts_dt,
                }
            )
        elif ev_type == "release":
            open_claims = bus_log.release_claims(open_claims, ev)

        if task:
            entry = board.setdefault(
                str(task),
                {
                    "task": str(task),
                    "title": title,
                    "status": "open",
                    "assignee": None,
                    "from": sender,
                    "updated_at": str(ev["ts"]),
                    "refs": dict(refs),
                    "last_event_id": ev_id,
                },
            )
            if ev.get("title"):
                entry["title"] = str(ev["title"])
            if ev.get("status"):
                entry["status"] = str(ev["status"])
            elif ev_type == "claim":
                entry["status"] = "in_progress"
                entry["assignee"] = sender
            elif ev_type == "result" or (ev_type == "release" and entry["status"] == "in_progress"):
                entry["status"] = "review"
            if ev_type == "claim":
                entry["assignee"] = sender
            elif ev_type == "task" and ev.get("to"):
                entry["assignee"] = ev["to"][0]
            if refs:
                entry["refs"] = {**entry["refs"], **refs}
            entry["updated_at"] = str(ev["ts"])
            entry["last_event_id"] = ev_id

        if ev_type == "question":
            q_to = list(ev.get("to") or [])
            if not q_to:
                q_to = list(bus_log.DEFAULT_QUESTION_TO)
            questions[ev_id] = {
                "id": ev_id,
                "ts": str(ev["ts"]),
                "from": sender,
                "to": q_to,
                "addressed_to_overseer": bus_log.is_addressed_to_overseer(q_to),
                "task": task,
                "title": title,
                "options": list(ev.get("options") or []),
                "body": str(ev.get("body") or ""),
                "answered": False,
                "answers": [],
            }
        elif ev_type == "answer" and ev.get("reply_to") in questions:
            q = questions[str(ev["reply_to"])]
            q["answered"] = True
            q["answers"].append(
                {
                    "id": ev_id,
                    "ts": str(ev["ts"]),
                    "from": sender,
                    "body": str(ev.get("body") or ""),
                }
            )

        feed_to = list(ev.get("to") or [])
        if ev_type == "question" and not feed_to:
            feed_to = list(bus_log.DEFAULT_QUESTION_TO)
        feed.append(
            {
                "id": ev_id,
                "line": line_no,
                "when": ts_dt.strftime("%Y-%m-%dT%H:%M"),
                "ts": str(ev["ts"]),
                "time_known": True,
                "agent": sender,
                "from": sender,
                "to": feed_to,
                "kind": ev_type.upper(),
                "type": ev_type,
                "task": task,
                "status": ev.get("status"),
                "title": title,
                "options": list(ev.get("options") or []),
                "reply_to": ev.get("reply_to"),
                "refs": dict(refs),
                "body": str(ev.get("body") or ""),
            }
        )

    # The board covers the whole host, even for a worker pinned to one GPU.
    # Claim conflict checks run under flock and only need posted slots.
    all_slots = {int(slot) for slot in gpu_lock.visible_devices({})} if inventory else set()
    if inventory:
        all_slots.update(bus_log.LOCAL_GPU_SLOTS)
    claim_rows: list[dict[str, Any]] = []
    stale_rows: list[dict[str, Any]] = []
    slot_holders: dict[int, dict[str, Any]] = {}

    for claim in open_claims:
        age = max(0, int((ref_now - claim["_ts_dt"]).total_seconds() // 60))
        is_stale = (ref_now - claim["_ts_dt"]) > stale_after
        row = {
            "id": claim["id"],
            "line": claim["line"],
            "ts": claim["ts"],
            "agent": claim["agent"],
            "agent_label": claim["agent_label"],
            "title": claim["title"],
            "task": claim["task"],
            "files": claim["files"],
            "gpu_slot_ids": claim["gpu_slot_ids"],
            "age_minutes": age,
            "time_known": True,
            "stale": is_stale,
        }
        claim_rows.append(row)
        if is_stale:
            stale_rows.append(row)
        for slot in claim["gpu_slot_ids"]:
            all_slots.add(slot)
            slot_holders[slot] = row

    gpu_rows: list[dict[str, Any]] = []
    for slot in sorted(all_slots):
        holder = slot_holders.get(slot)
        if holder is None:
            gpu_rows.append(
                {
                    "slot": slot,
                    "state": "free",
                    "holder": None,
                    "holder_label": None,
                    "since": None,
                    "age_minutes": None,
                    "title": None,
                    "stale": False,
                    "line": None,
                }
            )
        else:
            gpu_rows.append(
                {
                    "slot": slot,
                    "state": "held",
                    "holder": holder["agent"],
                    "holder_label": holder["agent_label"],
                    "since": holder["ts"],
                    "title": holder["title"],
                    "age_minutes": holder["age_minutes"],
                    "stale": holder["stale"],
                    "line": holder["line"],
                    "claim_id": holder["id"],
                }
            )

    question_rows = list(questions.values())
    waiting_for_overseer_count = sum(
        1 for q in question_rows if not q["answered"] and q["addressed_to_overseer"]
    )

    return {
        "bus_path_name": bus_path_name,
        "posts": len(events),
        "now": ref_now.strftime("%Y-%m-%dT%H:%M"),
        "stale_after_minutes": int(stale_after.total_seconds() // 60),
        "open_claims": claim_rows,
        "gpu_slots": gpu_rows,
        "stale": stale_rows,
        "board": list(board.values()),
        "questions": question_rows,
        "waiting_for_overseer_count": waiting_for_overseer_count,
        "events": feed,
    }


def find_claim_conflicts(
    existing_claims: Sequence[Mapping[str, Any]],
    new_event: Mapping[str, Any],
) -> list[dict[str, Any]]:
    """Return all GPU-slot and file-overlap conflicts between ``existing_claims`` and ``new_event``."""
    refs = new_event.get("refs") or {}
    req_files = list(refs.get("files") or [])
    req_slots = set(refs.get("gpu_slot") or [])
    conflicts: list[dict[str, Any]] = []
    for claim in existing_claims:
        for slot in claim.get("gpu_slot_ids") or []:
            if slot in req_slots:
                conflicts.append(
                    {
                        "kind": "gpu_slot",
                        "resource": slot,
                        "holder": claim["agent_label"],
                        "claim_id": claim["id"],
                    }
                )
        for held in claim.get("files") or []:
            for wanted in req_files:
                if bus_log._files_overlap(held, wanted):
                    conflicts.append(
                        {
                            "kind": "file",
                            "resource": wanted,
                            "held": held,
                            "holder": claim["agent_label"],
                            "claim_id": claim["id"],
                        }
                    )
    return conflicts
