"""Reviewer signature and owner digest aggregation for store.scorecard."""

from __future__ import annotations

from collections import defaultdict

from src.agents.store.hub import Hub
from src.agents.store.roles import list_pending_gate_approvals
from src.agents.store.scorecard import (
    _FAIL,
    _NS,
    _SQL,
    DIGEST_WINDOW_DAYS,
    REVIEW_FINDING_CORRECTED_OP,
    REVIEW_FINDING_OP,
    _or,
    _rows,
    _ts_ns,
    as_str,
    first_str,
    get,
    is_open_security_event,
    is_security_class_op,
    loads,
    measured,
    slice_stamp,
    string_field,
    unknown,
)
from src.agents.store.text import trim


def _has_oversight_column(hub: Hub) -> bool:
    try:
        hub.conn.execute(_SQL["probe_oversight_column"])
    except Exception:  # noqa: BLE001 - legacy schema probe
        return False
    return True


def reviewer_signature(hub: Hub) -> list[dict]:
    """Per reviewer: findings recorded and corrected, each figure on its own, never a score."""
    reviewers: list[tuple[str, str]] = []
    if _has_oversight_column(hub):
        reviewers += _rows(hub, _SQL["list_reviewers"])
    recorded: dict[str, int] = defaultdict(int)
    tasks: dict[str, set[str]] = defaultdict(set)
    task_findings: dict[str, int] = defaultdict(int)
    finding_owner: dict[str, str] = {}
    for event_id, raw in _rows(hub, _SQL["list_review_findings"], (REVIEW_FINDING_OP,)):
        value = loads(raw)
        if value is _FAIL:
            continue
        reviewer = _or(first_str(value, "reviewer", "agent"), "unattributed")
        recorded[reviewer] += 1
        finding_owner[event_id] = reviewer
        task = as_str(get(value, "task_id"))
        if task:
            task_findings[reviewer] += 1
            tasks[reviewer].add(task)
    corrected: dict[str, set[str]] = defaultdict(set)
    for (raw,) in _rows(hub, _SQL["list_review_corrections"], (REVIEW_FINDING_CORRECTED_OP,)):
        value = loads(raw)
        if value is _FAIL:
            continue
        finding_id = as_str(get(value, "finding_id")) or ""
        if finding_id in finding_owner:
            corrected[finding_owner[finding_id]].add(finding_id)
    # Rust appends these in HashMap order; sorted here so the output is stable.
    known = {r[0] for r in reviewers}
    reviewers += [(r, r) for r in sorted(recorded) if r not in known]

    def count(value: int, unit: str) -> dict:
        return measured(value, unit) if value > 0 else unknown(unit)

    out = []
    for reviewer_id, name in reviewers:
        rec = recorded.get(reviewer_id, 0)
        corr = len(corrected.get(reviewer_id, ()))
        task_set = tasks.get(reviewer_id, set())
        out.append({
            "reviewer_id": reviewer_id,
            "display_name": name,
            "findings_recorded": count(rec, "findings"),
            "findings_corrected_by_owner": count(corr, "findings"),
            "findings_per_task": (
                measured(task_findings.get(reviewer_id, 0) / len(task_set), "findings/task")
                if task_set
                else unknown("findings/task")
            ),
            "owner_override_reversal_rate": (
                measured(corr / rec, "corrected/recorded") if rec > 0 else unknown("corrected/recorded")
            ),
            "zero_evidence_approvals": unknown("approvals"),
            "review_dwell": unknown("seconds"),
        })
    return out


# ---------------------------------------------------------------------------- owner digest


def _resolution_counts() -> dict:
    return {"desktop": 0, "telegram": 0, "discord": 0, "tcp": 0, "total": 0}


def _record_via(counts: dict, via: str) -> None:
    channel = trim(via)
    counts[channel if channel in ("telegram", "discord", "tcp") else "desktop"] += 1
    counts["total"] += 1


def _age_seconds(created_at: str, now: int) -> int | None:
    """Whole seconds since ``created_at``, truncated toward zero; None when unparseable."""
    at = _ts_ns(created_at)
    if at is None:
        return None
    diff = now - at
    return diff // _NS if diff >= 0 else -((-diff) // _NS)


def _os_tool_subject(process: object) -> str:
    subject = string_field(process, "exe") or "os_tool"
    cmdline = get(process, "cmdline")
    if isinstance(cmdline, list):
        for arg in [a for a in cmdline if isinstance(a, str)][1:]:
            subject += " " + arg
    return subject[:80]


def get_owner_digest(hub: Hub, now: int, window_days: int = DIGEST_WINDOW_DAYS) -> dict:
    """Pending human decisions, review volume in the window and open findings, by work session."""
    cutoff = now - window_days * 86_400 * _NS

    def in_window(timestamp: str) -> bool:
        at = _ts_ns(timestamp)
        return at is not None and at >= cutoff

    sessions = {r[0]: (r[1], r[2]) for r in _rows(hub, _SQL["list_work_sessions_brief"])}
    groups: dict[str | None, dict] = {}

    def group(key: str | None) -> dict:
        if key not in groups:
            name, workspace = sessions.get(key, (None, None)) if key is not None else (None, None)
            groups[key] = {
                "name": name, "workspace_id": workspace, "pending": [], "findings": 0,
                "resolved": _resolution_counts(), "oldest": None,
            }
        return groups[key]

    def push(key: str | None, decision: dict) -> None:
        acc = group(key)
        if acc["oldest"] is None or decision["created_at"] < acc["oldest"]:
            acc["oldest"] = decision["created_at"]
        acc["pending"].append(decision)

    def decision(item_id, kind, subject, agent, created_at, task_id, issue=None) -> dict:
        return {
            "id": item_id, "kind": kind, "subject": subject, "agent": agent, "created_at": created_at,
            "age_seconds": _age_seconds(created_at, now), "task_id": task_id, "github_issue": issue,
        }

    for approval in list_pending_gate_approvals(hub, "pending"):
        if "human" in approval["to_agents"]:
            push(approval["session_id"], decision(
                approval["id"], "gate_approval", approval["subject"], approval["from_agent"],
                approval["created_at"], approval["task_id"],
            ))
    for wake_id, target, reason, created_at in _rows(hub, _SQL["list_pending_gated_wakes"]):
        push(None, decision(wake_id, "wake", reason if reason is not None else "wake", target, created_at, None))

    summary = {"pending_count": 0, "oldest_pending_at": None, "unresolved_findings": 0, "resolved_window": _resolution_counts()}
    for event_id, operation, observed_at, raw, status in _rows(hub, _SQL["list_audit_events_full"]):
        process = loads(raw)
        if process is _FAIL:
            process = None
        stamp = slice_stamp(raw)
        if operation == "os_tool.proposed" and status == "pending":
            push(stamp["work_session_id"], decision(
                event_id, "os_tool", _os_tool_subject(process), stamp["agent"], observed_at, stamp["task_id"],
                string_field(process, "github_issue"),
            ))
            continue
        if operation == "wake.resolved":
            if in_window(observed_at):
                via = string_field(process, "via") or "desktop"
                _record_via(summary["resolved_window"], via)
                _record_via(group(None)["resolved"], via)
            continue
        if operation == "os_tool.ran" and as_str(get(process, "proposed_id")) is not None and in_window(observed_at):
            _record_via(summary["resolved_window"], "desktop")
            _record_via(group(stamp["work_session_id"])["resolved"], "desktop")
            continue
        if is_security_class_op(operation) and is_open_security_event(status, operation):
            group(stamp["work_session_id"])["findings"] += 1

    for approval in list_pending_gate_approvals(hub, None):
        if approval["status"] == "pending" or "human" not in approval["to_agents"]:
            continue
        if approval["resolved_at"] is not None and in_window(approval["resolved_at"]):
            _record_via(summary["resolved_window"], "desktop")
            _record_via(group(approval["session_id"])["resolved"], "desktop")

    out = []
    # BTreeMap<Option<String>, _> order: the ungrouped bucket (None) first, then by id.
    for key in sorted(groups, key=lambda k: (k is not None, k or "")):
        acc = groups[key]
        acc["pending"].sort(key=lambda d: d["created_at"])
        oldest = acc["oldest"]
        if oldest is not None and not (summary["oldest_pending_at"] is not None and summary["oldest_pending_at"] < oldest):
            summary["oldest_pending_at"] = oldest
        summary["pending_count"] += len(acc["pending"])
        summary["unresolved_findings"] += acc["findings"]
        out.append({
            "work_session_id": key,
            "work_session_name": acc["name"],
            "workspace_id": acc["workspace_id"],
            "pending": acc["pending"],
            "unresolved_findings": acc["findings"],
            "resolved_window": acc["resolved"],
        })

    def group_order(g: dict) -> tuple:
        first = g["pending"][0]["created_at"] if g["pending"] else None
        if first is not None:
            return (0, first, False, "")
        return (1, "", g["work_session_id"] is not None, g["work_session_id"] or "")

    out.sort(key=group_order)
    return {"groups": out, "summary": summary, "window_days": window_days}
