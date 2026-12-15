"""Per-task event timeline aggregation for store.activity."""

from __future__ import annotations

from datetime import UTC, datetime

from src.agents.store.activity import (
    _SQL,
    parse_process_meta,
)
from src.agents.store.audit import list_audit_events
from src.agents.store.clock import Rfc3339Error, parse_rfc3339
from src.agents.store.errors import not_found
from src.agents.store.hub import Hub
from src.agents.store.tasks import get_task
from src.agents.store.tasks_steps import INTERRUPTED, TERMINAL, try_status, workflow_stages
from src.agents.store.text import rust_lines, trim


def _task_status_event(status: str) -> str:
    parsed = try_status(status)
    if parsed == "pending":
        return "pending"
    if parsed == "done":
        return "completed"
    if parsed in ("failed", "cancelled"):
        return "failed"
    if parsed in INTERRUPTED:
        return "paused"
    return "in_progress"


def _workflow_step_status(task: dict, stages: list[list[int]], step_idx: int, agent: str) -> str:
    stage = next((i for i, group in enumerate(stages) if step_idx in group), step_idx)
    if stage < task["step_index"]:
        return "completed"
    if stage > task["step_index"]:
        return "pending"
    if task["open_agents"] or task["pending_agents"]:
        if agent in task["open_agents"]:
            return _task_status_event(task["status"])
        if agent in task["pending_agents"]:
            parsed = try_status(task["status"])
            if parsed == "done":
                return "completed"
            if parsed in ("failed", "cancelled"):
                return "failed"
            return "pending"
        return "completed"
    return _task_status_event(task["status"])


def _wake_event_status(status: str) -> str:
    if status in ("delivered", "completed", "resolved"):
        return "completed"
    if status in ("cancelled", "failed", "rejected"):
        return "failed"
    return "paused" if status == "pending" else "in_progress"


def _ts_seconds(text: str) -> int | None:
    try:
        return parse_rfc3339(text) // 1_000_000_000
    except Rfc3339Error:
        pass
    try:
        naive = datetime.strptime(text, "%Y-%m-%d %H:%M:%S")
    except ValueError:
        return None
    return int(naive.replace(tzinfo=UTC).timestamp())


def _event(
    event_id: str, task_id: str, timestamp: str, event_type: str, actor: str, target: str | None, summary: str,
    detail: str | None, status: str, step_index: int | None, metadata: dict,
) -> dict:
    return {
        "id": event_id,
        "task_id": task_id,
        "timestamp": timestamp,
        "event_type": event_type,
        "actor": actor,
        "target": target,
        "summary": summary,
        "detail": detail,
        "status": status,
        "step_index": step_index,
        "metadata": metadata,
    }


def _audit_event_kind(audit: dict, meta: dict) -> tuple[str, str, str]:
    op, status = audit["operation"], audit["status"]
    if op.startswith("os_tool."):
        cmdline = meta["cmdline"]
        command = (
            " ".join(s for s in cmdline if isinstance(s, str)) if isinstance(cmdline, list) else audit["path"]
        )
        state = "failed" if status in ("denied", "quarantined") else "paused" if status == "pending" else "completed"
        return "tool", state, f"Tool execution: {command}"
    if op.startswith("file."):
        return "file", "completed", f"File {op}: {audit['path']}"
    if op.startswith("provider."):
        return "provider_call", "completed", f"Model inference: {audit['path']}"
    if op.startswith(("guardrail.", "gate.")):
        return "gate", "failed" if status == "denied" else "completed", f"Gate: {op}"
    state = "paused" if "paused" in op else "failed" if "failed" in op else "completed"
    return "transition", state, f"Transition: {op}"


def get_task_timeline(hub: Hub, task_id: str) -> dict:
    """One task's events in timestamp order, with who was involved and how it ended."""
    task = get_task(hub, task_id)
    if task is None:
        raise not_found(f"task not found: {task_id}")
    events: list[dict] = []
    failure_reason: str | None = None
    creator = task["steps"][0]["agent"] if task["steps"] else "orchestrator"
    involved = {creator}
    events.append(_event(
        f"evt-create-{task['id']}", task["id"], task["created_at"], "task_created", creator, None,
        f"Task created: {task['title']}", task["workspace_path"], "completed", 0,
        {"max_parallel": task["max_parallel"], "require_human_approval": task["require_human_approval"]},
    ))
    stages = workflow_stages(task["steps"])
    for idx, step in enumerate(task["steps"]):
        involved.add(step["agent"])
        detail = f"Instruction: {step['instruction']}"
        if step["parallel_group"] is not None:
            detail += f" [parallel group: {step['parallel_group']}]"
        if step["peer"] is not None:
            detail += f" [peer: {step['peer']}]"
        events.append(_event(
            f"evt-step-{task['id']}-{idx}", task["id"], task["created_at"] if idx == 0 else task["updated_at"],
            "workflow_step", step["agent"], None,
            f"Step {idx + 1}: {step['role'] if step['role'] is not None else step['agent']}", detail,
            _workflow_step_status(task, stages, idx, step["agent"]), idx,
            {
                "role": step["role"],
                "max_retries": step["max_retries"],
                "branch": step.get("branch"),
                "handoff_metadata": step["handoff_metadata"],
            },
        ))
    for m_id, from_a, to_a, body, created_at, kind, status, subject in hub.conn.execute(
        _SQL["list_task_timeline_messages"],
        (task["id"],),
    ).fetchall():
        if from_a and from_a != "human":
            involved.add(from_a)
        if to_a and to_a != "team" and not to_a.startswith("session:"):
            involved.add(to_a)
        if kind == "handoff":
            event_type, state = "handoff", "failed" if status == "failed" else "completed"
            summary = f"Handoff: {from_a} -> {to_a}"
        elif to_a == "human" or kind == "ask_user":
            event_type, state = "gate", "completed" if status == "delivered" else "paused"
            summary = f"Human Gate: input requested by {from_a}"
        else:
            lines = rust_lines(body)
            event_type, state = "message", "completed"
            summary = f"{from_a} -> {to_a}: {trim(lines[0]) if lines else ''}"
        events.append(_event(
            f"evt-msg-{m_id}", task["id"], created_at, event_type, from_a, to_a, summary, body, state, None,
            {"kind": kind, "status": status, "subject": subject},
        ))
    for w_id, target, reason, status, gate, created_at in hub.conn.execute(
        _SQL["list_task_timeline_wakes"],
        (f"%task {task['id']}%", task["id"]),
    ).fetchall():
        involved.add(target)
        reason_text = reason if reason is not None else "task execution"
        events.append(_event(
            f"evt-wake-{w_id}", task["id"], created_at, "wake", "hub", target, f"Wake requested for {target}",
            f"Reason: {reason_text}{' [Requires human gate]' if gate == 1 else ''}", _wake_event_status(status), None,
            {"reason": reason_text, "status": status, "requires_human_gate": gate == 1},
        ))
    for audit in list_audit_events(hub.conn):
        meta = parse_process_meta(audit["process_json"])
        if meta["task_id"] != task["id"] and task["id"] not in audit["process_json"]:
            continue
        actor = "system"
        if meta["agent"] is not None:
            actor = meta["agent"]
        elif meta["attribution"] is not None:
            actor = meta["attribution"]
        involved.add(actor)
        event_type, state, summary = _audit_event_kind(audit, meta)
        if state == "failed" and failure_reason is None:
            failure_reason = summary
        events.append(_event(
            f"evt-audit-{audit['id']}", task["id"], audit["observed_at"], event_type, actor, None, summary,
            f"Operation: {audit['operation']} | Path: {audit['path']}", state, None,
            {"operation": audit["operation"], "status": audit["status"], "event_hash": audit["event_hash"]},
        ))
    events.sort(key=lambda event: event["timestamp"])
    start, end = _ts_seconds(task["created_at"]), _ts_seconds(task["updated_at"])
    duration = float(end - start) if start is not None and end is not None and end >= start else None
    parsed = try_status(task["status"])
    if task["status"] == "failed" and failure_reason is None:
        failure_reason = "Task terminated in failed status"
    return {
        "task": task,
        "events": events,
        "involved_agents": sorted(involved),
        "duration_seconds": duration,
        "status": task["status"],
        "failure_reason": failure_reason,
        "is_paused": parsed not in TERMINAL and parsed in INTERRUPTED,
    }
