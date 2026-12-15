"""Workflow stage dispatch, parallel windows, and stage activation for store.tasks."""

from __future__ import annotations

from dataclasses import dataclass, field

from src.agents.store import guardrails
from src.agents.store.errors import invalid
from src.agents.store.hub import Hub
from src.agents.store.messages import send_message
from src.agents.store.tasks import (
    aggregate_wait_status,
    must_get_task,
    not_ported,
    persist_task_runtime,
)
from src.agents.store.tasks_handoff import (
    PreparedHandoff,
    prepare_handoff,
    record_handoff_audit,
)
from src.agents.store.tasks_steps import (
    handoff_label,
    step_dispatch_body,
    sub_task_ref,
    workflow_stages,
)
from src.agents.store.text import trim
from src.agents.store.wakes import request_wake


def _enforce_input_guardrails(hub: Hub, task_id: str, task: dict, body: str) -> None:
    """Input guardrails run before anything is sent: a trip leaves no message and no wake."""
    guardrails.enforce_guardrails(hub, guardrails.INPUT, task["workspace_path"], "task", task_id, body)


def _stage_agents(task: dict, stages: list[list[int]]) -> list[str]:
    current = max(task["step_index"], 0)
    return [task["steps"][i]["agent"] for i in stages[current]] if current < len(stages) else []


def dispatch_prepared_step(
    hub: Hub,
    task_id: str,
    task: dict,
    step: dict,
    from_agent: str,
    note: str | None,
    label: str,
    prepared: PreparedHandoff,
) -> str:
    """Screen, audit and send one step's handoff, then wake its agent; returns the message id."""
    from src.agents.store import tasks_subflow as sub

    child_id = sub_task_ref(step)
    if child_id is not None:
        return sub.begin_sub_workflow(hub, task_id, child_id)
    _enforce_input_guardrails(hub, task_id, task, prepared.body)
    # Refused before the handoff audit, so a refused dispatch writes nothing.
    if trim(step.get("peer") or ""):
        raise not_ported("remote peer dispatch")
    record_handoff_audit(hub, task, step, label, prepared)
    message = send_message(
        hub,
        from_agent,
        step["agent"],
        "handoff",
        prepared.body,
        f"[{label}] {task['title']}",
        task["workspace_path"],
        task_id,
        step_dispatch_body(step, note),
    )
    request_wake(hub, step["agent"], f"task {task_id} {label}", message["id"], task["require_human_approval"])
    return message["id"]


def dispatch_step(hub: Hub, task_id: str, task: dict, step: dict, from_agent: str, note: str | None, label: str) -> str:
    from src.agents.store import tasks_subflow as sub

    child_id = sub_task_ref(step)
    if child_id is not None:
        return sub.begin_sub_workflow(hub, task_id, child_id)
    prepared = prepare_handoff(hub, task_id, step, note)
    return dispatch_prepared_step(hub, task_id, task, step, from_agent, note, label, prepared)


@dataclass
class _Window:
    """A parallel stage's mutable dispatch state."""

    last_handoff: str | None
    open: list[str] = field(default_factory=list)
    pending: list[str] = field(default_factory=list)


def _preflight_stage_inputs(
    hub: Hub, task_id: str, task: dict, idxs: list[int], note: str | None
) -> list[PreparedHandoff]:
    """Prepare and screen every member before a parallel stage stamps its watermark."""
    prepared = []
    for si in idxs:
        step = task["steps"][si]
        handoff = prepare_handoff(hub, task_id, step, note)
        _enforce_input_guardrails(hub, task_id, task, handoff.body)
        if sub_task_ref(step) is None and trim(step.get("peer") or ""):
            raise not_ported("remote peer dispatch")
        prepared.append(handoff)
    return prepared


def _dispatch_and_persist(
    hub: Hub,
    task_id: str,
    task: dict,
    step: dict,
    from_agent: str,
    note: str | None,
    label: str,
    stage_index: int,
    window: _Window,
    watermark: str | None,
    attempts: dict,
    prepared: PreparedHandoff,
) -> None:
    """Send one member and persist that send in the same operation."""
    window.last_handoff = dispatch_prepared_step(hub, task_id, task, step, from_agent, note, label, prepared)
    window.pending = [name for name in window.pending if name != step["agent"]]
    if step["agent"] not in window.open:
        window.open.append(step["agent"])
    status = aggregate_wait_status(hub, task, stage_index, attempts.get(str(stage_index), 1))
    if status == "failed":
        window.open.clear()
        window.pending.clear()
    persist_task_runtime(
        hub, task_id, status, stage_index, window.last_handoff, watermark, attempts, window.open, window.pending
    )


def _fill_parallel_window(
    hub: Hub, task_id: str, task: dict, from_agent: str, note: str | None, window: _Window, watermark: str | None
) -> None:
    """Dispatch queued members into free slots; the attempt and watermark stay as they are."""
    stage_index = task["step_index"]
    stages = workflow_stages(task["steps"])
    if not 0 <= stage_index < len(stages):
        raise invalid("invalid stage index")
    idxs = stages[stage_index]
    attempt = task["attempts"].get(str(stage_index), 1)
    available = max(task["max_parallel"] - len(window.open), 0)
    queued = []
    for agent in window.pending[:available]:
        found = next((i for i in idxs if task["steps"][i]["agent"] == agent), None)
        if found is None:
            raise invalid(f"pending agent '{agent}' not in stage")
        queued.append(found)
    prepared = _preflight_stage_inputs(hub, task_id, task, queued, note)
    for si, handoff in zip(queued, prepared):
        step = task["steps"][si]
        label = handoff_label(stage_index, len(stages), attempt, step["agent"])
        _dispatch_and_persist(
            hub, task_id, task, step, from_agent, note, label, stage_index, window, watermark, task["attempts"], handoff
        )


def _stamp_stage_watermark(hub: Hub, task_id: str, workspace: str | None, stage_label: str) -> str:
    message = send_message(
        hub, "system", "system", "system", f"stage {stage_label} output watermark", f"[{stage_label}]", workspace, task_id
    )
    return message["id"]


def activate_stage(hub: Hub, task_id: str, task: dict, stage_index: int, from_agent: str, note: str | None) -> dict:
    """Dispatch one stage and bump its attempt counter."""
    stages = workflow_stages(task["steps"])
    idxs = stages[stage_index]
    attempts = dict(task["attempts"])
    key = str(stage_index)
    attempts[key] = attempts.get(key, 0) + 1
    attempt = attempts[key]
    if len(idxs) == 1:
        step = task["steps"][idxs[0]]
        message_id = dispatch_step(
            hub, task_id, task, step, from_agent, note, handoff_label(stage_index, len(stages), attempt, step["agent"])
        )
        window = _Window(message_id)
        watermark: str | None = message_id
    else:
        prepared = _preflight_stage_inputs(hub, task_id, task, idxs, note)
        watermark = _stamp_stage_watermark(hub, task_id, task["workspace_path"], f"{stage_index + 1}/{len(stages)}")
        window = _Window(None, [], [task["steps"][i]["agent"] for i in idxs])
        wake_now = idxs[: min(task["max_parallel"], len(idxs))]
        for si, handoff in zip(wake_now, prepared):
            step = task["steps"][si]
            label = handoff_label(stage_index, len(stages), attempt, step["agent"])
            _dispatch_and_persist(
                hub, task_id, task, step, from_agent, note, label, stage_index, window, watermark, attempts, handoff
            )
    status = aggregate_wait_status(hub, task, stage_index, attempt)
    persist_task_runtime(
        hub, task_id, status, stage_index, window.last_handoff, watermark, attempts, window.open, window.pending
    )
    return must_get_task(hub, task_id)
