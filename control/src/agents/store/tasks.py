"""Workflow tasks (``store/tasks/``): create, advance, parallel stages, retry, cancel.

A task is a list of steps grouped into stages (``tasks_steps.workflow_stages``). Advancing
dispatches the next stage: each step becomes a ``handoff`` message to its agent plus a wake.
A parallel stage first stamps a ``system`` watermark message, then wakes up to
``max_parallel`` members and queues the rest. ``tasks_subflow`` runs steps that name a child
task (``sub_task_id``); ``guardrails`` screens what is sent and accepted back;
``tasks_handoff`` applies ``context_filter`` and audits ``handoff_metadata``; ``tasks_branch``
routes a stage with a ``branch``.

Not ported (refused with 501 rather than skipped): remote ``peer`` steps (TCP delegation and the
pairing secret; ``crates/hub/src/peer.rs``). Branch criteria need Schedule's gate evaluator, which a
serving control installs (``src.agents.seam_wiring``).
"""

from __future__ import annotations

import json
import uuid
from contextlib import contextmanager

from src.agents.store import guardrails, sync_lock, tasks_branch
from src.agents.store._sql import load_sql
from src.agents.store.agents import upsert_agent
from src.agents.store.clock import now_rfc3339
from src.agents.store.errors import invalid, not_found
from src.agents.store.hub import Hub
from src.agents.store.jsontext import to_compact
from src.agents.store.oversight import sweep_oversight_exceptions
from src.agents.store.tasks_handoff import (
    validate_step_handoff,
)
from src.agents.store.tasks_steps import (
    IN_PROGRESS,
    INTERRUPTED,
    U32_MAX,
    after_local_dispatch,
    is_terminal,
    parse_status,
    steps_from_json,
    steps_json,
    try_status,
    workflow_stages,
)
from src.agents.store.text import trim
from src.shared.errors import JobError

NOT_PORTED = 501
_SQL = load_sql("tasks")


class _ImmediateConn:
    """Forward SQL, turning a nested ``BEGIN IMMEDIATE`` into a savepoint.

    Dispatch writes audit rows that start their own immediate transaction. Retry and
    parallel complete hold one outer ``BEGIN IMMEDIATE``, so those inner begins must
    not fail and must not commit the outer write.
    """

    def __init__(self, conn) -> None:
        self._conn = conn
        self._depth = 0

    def execute(self, sql, parameters=()):
        text = " ".join(sql.split()).upper() if isinstance(sql, str) else ""
        if text == "BEGIN IMMEDIATE":
            if self._conn.in_transaction:
                self._depth += 1
                return self._conn.execute(f"SAVEPOINT task_nest_{self._depth}")
            return self._conn.execute(sql) if parameters == () else self._conn.execute(sql, parameters)
        if text == "COMMIT" and self._depth:
            depth = self._depth
            self._depth -= 1
            return self._conn.execute(f"RELEASE SAVEPOINT task_nest_{depth}")
        if text == "ROLLBACK" and self._depth:
            depth = self._depth
            self._depth -= 1
            self._conn.execute(f"ROLLBACK TO SAVEPOINT task_nest_{depth}")
            return self._conn.execute(f"RELEASE SAVEPOINT task_nest_{depth}")
        if parameters == ():
            return self._conn.execute(sql)
        return self._conn.execute(sql, parameters)

    def __getattr__(self, name: str):
        return getattr(self._conn, name)


@contextmanager
def _immediate(hub: Hub):
    """``BEGIN IMMEDIATE`` for one task write; nested audit begins become savepoints."""
    original = hub.conn
    proxy = _ImmediateConn(original)
    hub.conn = proxy
    proxy.execute(_SQL["begin_immediate"])
    try:
        yield
    except BaseException:
        if original.in_transaction:
            original.execute(_SQL["rollback"])
        raise
    else:
        if original.in_transaction:
            original.execute(_SQL["commit"])
    finally:
        hub.conn = original


def _runtime_snapshot(hub: Hub, task_id: str) -> tuple[str, str, str, str]:
    row = hub.conn.execute(_SQL["get_task_runtime"], (task_id,)).fetchone()
    if row is None:
        raise not_found(task_id)
    return row[0], row[1], row[2], row[3]


PEER_HINT = (
    "there is no CA route or command for it yet (Rust: crates/hub/src/peer.rs); clear the step's"
    " `peer` to run it on a local agent"
)


def not_ported(what: str) -> JobError:
    return JobError(f"{what} is not ported to CA control yet: {PEER_HINT}", NOT_PORTED)


# ---------------------------------------------------------------------------- records


def _json_or(text: object, default: object, check) -> object:
    try:
        value = json.loads(text) if isinstance(text, str) else None
    except ValueError:
        return default
    return value if check(value) else default


def _is_attempts(value: object) -> bool:
    return isinstance(value, dict) and all(
        isinstance(v, int) and not isinstance(v, bool) and 0 <= v <= U32_MAX for v in value.values()
    )


def _is_names(value: object) -> bool:
    return isinstance(value, list) and all(isinstance(v, str) for v in value)


def _record(row: tuple) -> dict:
    """``map_task_row``: unreadable JSON columns fall back to their defaults."""
    max_parallel = row[12] if isinstance(row[12], int) else 4
    approval = row[13] if isinstance(row[13], int) else 1
    return {
        "id": row[0],
        "title": row[1],
        "workspace_path": row[2],
        "status": row[3],
        "step_index": row[4],
        "steps": steps_from_json(row[5]),
        "created_at": row[6],
        "updated_at": row[7],
        "last_message_id": row[8],
        "output_watermark_id": row[14],
        "attempts": _json_or(row[9], {}, _is_attempts),
        "open_agents": _json_or(row[10], [], _is_names),
        "pending_agents": _json_or(row[11], [], _is_names),
        "max_parallel": max(max_parallel, 1),
        "require_human_approval": approval > 0,
    }


def get_task(hub: Hub, task_id: str) -> dict | None:
    row = hub.conn.execute(_SQL["get_task"], (task_id,)).fetchone()
    return None if row is None else _record(row)


def must_get_task(hub: Hub, task_id: str) -> dict:
    task = get_task(hub, task_id)
    if task is None:
        raise not_found(task_id)
    return task


def list_tasks(hub: Hub, status: str | None = None) -> list[dict]:
    """The 100 most recently updated tasks, optionally of one status."""
    if status is None:
        rows = hub.conn.execute(_SQL["list_tasks"])
    else:
        rows = hub.conn.execute(_SQL["list_tasks_by_status"], (parse_status(status),))
    return [_record(r) for r in rows.fetchall()]


def _refuse_unported_step(step: dict, index: int) -> None:
    if trim(step.get("peer") or ""):
        raise not_ported(f"step {index}: remote peer dispatch")


def create_task(
    hub: Hub,
    title: str,
    workspace_path: str | None,
    steps: list[dict],
    max_parallel: int = 4,
    require_human_approval: bool = True,
) -> dict:
    """``create_task_with_parallel``: a pending task; every step agent joins the roster."""
    sync_lock.ensure_mutable(hub.data_dir)
    if not trim(title):
        raise invalid("task title must not be empty")
    if not steps:
        raise invalid("task needs at least one workflow step")
    max_parallel = max(max_parallel, 1)
    for i, step in enumerate(steps):
        if not trim(step["agent"]):
            raise invalid(f"step {i}: agent required")
        if not trim(step["instruction"]):
            raise invalid(f"step {i}: instruction required")
        validate_step_handoff(step, i)
        upsert_agent(hub, step["agent"], step["agent"])
    tasks_branch.validate_branches(steps, workflow_stages(steps), workspace_path)
    # After every refusal Rust makes (its roster upserts stay, as in Rust).
    for i, step in enumerate(steps):
        _refuse_unported_step(step, i)
    task_id = str(uuid.uuid4())
    now = now_rfc3339()
    hub.conn.execute(
        _SQL["insert_task"],
        (task_id, title, workspace_path, steps_json(steps), now, now, max_parallel, 1 if require_human_approval else 0),
    )
    return must_get_task(hub, task_id)


# ---------------------------------------------------------------------------- runtime state


def persist_task_runtime(
    hub: Hub,
    task_id: str,
    status: str,
    stage_index: int,
    last_message_id: str | None,
    output_watermark_id: str | None,
    attempts: dict,
    open_agents: list[str],
    pending_agents: list[str],
    expected: tuple[str, str, str, str] | None = None,
) -> None:
    """Store a task's runtime fields; a terminal status releases parents waiting on it.

    ``expected`` is the ``(status, attempts_json, open_agents_json, pending_agents_json)``
    snapshot read under ``BEGIN IMMEDIATE``. A mismatch means another writer won.
    """
    from src.agents.store import tasks_subflow as sub

    now = now_rfc3339()
    if last_message_id == sub.SUB_DISPATCH_TOKEN:
        last_message_id = None
    if output_watermark_id == sub.SUB_DISPATCH_TOKEN:
        output_watermark_id = None
    open_agents, pending_agents = sub.adjusted_sub_wait_sets(hub, task_id, status, stage_index, open_agents, pending_agents)
    values = (
        status,
        stage_index,
        now,
        last_message_id,
        output_watermark_id,
        to_compact(attempts),
        to_compact(open_agents),
        to_compact(pending_agents),
        task_id,
    )
    if expected is None:
        hub.conn.execute(_SQL["persist_task_runtime"], values)
    else:
        changed = hub.conn.execute(_SQL["persist_task_runtime_cas"], values + expected).rowcount
        if changed == 0:
            raise invalid("task changed concurrently")
    if is_terminal(status):
        sub.reconcile_after_terminal(hub, task_id)


# ---------------------------------------------------------------------------- wake correlation


def _attempt_handoff_ids(hub: Hub, task_id: str, stage_index: int, stage_count: int, attempt: int) -> list[str]:
    like = f"[{stage_index + 1}/{max(stage_count, 1)}/a{attempt}/%"
    rows = hub.conn.execute(_SQL["list_attempt_handoff_ids"], (task_id, like))
    return [r[0] for r in rows.fetchall()]


def _latest_wake_for_message(hub: Hub, message_id: str) -> tuple[str, int] | None:
    row = hub.conn.execute(_SQL["latest_wake_for_message"], (message_id,)).fetchone()
    return None if row is None else (row[0], row[1])


def aggregate_wait_status(hub: Hub, task: dict, stage_index: int, attempt: int) -> str:
    """The waiting state of one attempt, from its handoffs' gated wakes only."""
    stage_count = len(workflow_stages(task["steps"]))
    any_cancelled = False
    any_pending_gate = False
    for message_id in _attempt_handoff_ids(hub, task["id"], stage_index, stage_count, attempt):
        found = _latest_wake_for_message(hub, message_id)
        if found is None or found[1] == 0:
            continue
        if found[0] == "cancelled":
            any_cancelled = True
        elif found[0] == "pending":
            any_pending_gate = True
    if any_pending_gate:
        return after_local_dispatch(task["require_human_approval"], True)
    return "failed" if any_cancelled else "running"


def apply_wake_resolution_to_task(hub: Hub, message_id: str | None, wake_status: str) -> None:
    """Recompute a waiting task when a wake on one of its current handoffs resolves.

    For the wakes lane (``set_wake_status_via`` calls it after a pending wake resolves).
    """
    message_id = trim(message_id) if message_id is not None else ""
    if not message_id or wake_status == "pending":
        return
    row = hub.conn.execute(_SQL["get_message_task_id"], (message_id,)).fetchone()
    if row is None or not row[0]:
        return
    task = get_task(hub, row[0])
    if task is None or try_status(task["status"]) not in INTERRUPTED:
        return
    stages = workflow_stages(task["steps"])
    if not 0 <= task["step_index"] < len(stages):
        return
    attempt = task["attempts"].get(str(task["step_index"]), 1)
    if message_id not in _attempt_handoff_ids(hub, task["id"], task["step_index"], len(stages), attempt):
        return
    following = aggregate_wait_status(hub, task, task["step_index"], attempt)
    now = now_rfc3339()
    if following == "failed":
        changed = hub.conn.execute(
            _SQL["fail_task_if_status"],
            (following, now, task["id"], task["status"]),
        ).rowcount
        if changed > 0:
            from src.agents.store import tasks_subflow as sub

            sub.reconcile_after_terminal(hub, task["id"])
    elif following != task["status"]:
        hub.conn.execute(
            _SQL["update_task_status_if_status"],
            (following, now, task["id"], task["status"]),
        )




def _finish_task(hub: Hub, task_id: str, task: dict, status: str) -> dict:
    persist_task_runtime(
        hub, task_id, status, task["step_index"], task["last_message_id"], task["output_watermark_id"],
        task["attempts"], [], [],
    )
    sweep_oversight_exceptions(hub)
    return must_get_task(hub, task_id)


def advance_task(hub: Hub, task_id: str, from_agent: str | None, note: str | None) -> dict:
    """Start a pending task, or move a running one to its next stage (or finish it)."""
    from src.agents.store import tasks_subflow as sub

    task = must_get_task(hub, task_id)
    status = parse_status(task["status"])
    if status in ("done", "cancelled", "failed"):
        raise invalid(f"task is already {task['status']}")
    if status in INTERRUPTED:
        raise invalid("approval gates are still unresolved")
    sub.reconcile_sub_workflow_wait(hub, task_id)
    task = must_get_task(hub, task_id)
    status = parse_status(task["status"])
    if status in ("done", "cancelled", "failed"):
        raise invalid(f"task is already {task['status']}")
    if task["open_agents"]:
        raise invalid(f"parallel stage still open for agents: {', '.join(task['open_agents'])}")
    if task["pending_agents"]:
        raise invalid(f"parallel stage still has queued agents: {', '.join(task['pending_agents'])}")
    stages = workflow_stages(task["steps"])
    if not stages:
        raise invalid("task has no steps")
    if status != "pending":
        from src.agents.store.tasks_dispatch import _stage_agents

        # Output guardrails screen the stage's replies and the note before the workflow acts.
        guardrails.enforce_stage_output_guardrails(hub, task, _stage_agents(task, stages), note)
        decision, value = tasks_branch.decide_next_stage(hub, task, stages)
        if decision == "complete":
            return _finish_task(hub, task_id, task, "done")
        if decision == "fail":
            return _finish_task(hub, task_id, task, "failed")
        next_stage = value
    else:
        next_stage = 0
    from src.agents.store.tasks_dispatch import activate_stage

    return activate_stage(hub, task_id, task, next_stage, from_agent if from_agent is not None else "human", note)


def complete_parallel_member(hub: Hub, task_id: str, agent: str, note: str | None) -> dict:
    """Mark one agent finished in the current parallel stage and refill the window."""
    with _immediate(hub):
        snapshot = _runtime_snapshot(hub, task_id)
        task = must_get_task(hub, task_id)
        status = try_status(task["status"]) or "pending"
        if status in INTERRUPTED:
            raise invalid("approval gates are still unresolved")
        if status not in IN_PROGRESS:
            raise invalid("task is not running")
        if not task["open_agents"] and not task["pending_agents"]:
            raise invalid("no open parallel stage (use advance_task for sequential steps)")
        if agent not in task["open_agents"]:
            raise invalid(f"agent '{agent}' is not in the open parallel set")
        from src.agents.store.tasks_dispatch import _Window

        guardrails.enforce_stage_output_guardrails(hub, task, [agent], note)
        window = _Window(task["last_message_id"], [a for a in task["open_agents"] if a != agent], list(task["pending_agents"]))
        watermark = task["output_watermark_id"]
        stage_index = task["step_index"]
        attempts = dict(task["attempts"])
        attempt = attempts.get(str(stage_index), 1)
        # The completion is stored before the refill, so a failed refill keeps it.
        persist_task_runtime(
            hub, task_id, "running", stage_index, window.last_handoff, watermark, attempts, window.open, window.pending,
            expected=snapshot,
        )
    from src.agents.store.tasks_dispatch import _fill_parallel_window

    try:
        _fill_parallel_window(hub, task_id, task, agent, note, window, watermark)
        final = aggregate_wait_status(hub, task, stage_index, attempt)
        if final == "failed":
            window.open.clear()
            window.pending.clear()
        persist_task_runtime(hub, task_id, final, stage_index, window.last_handoff, watermark, attempts, window.open, window.pending)
    except BaseException:
        # Completion already committed; a failed refill must not put the agent back.
        raise
    return must_get_task(hub, task_id)


def retry_task(hub: Hub, task_id: str, from_agent: str | None, note: str | None) -> dict:
    """Dispatch queued members, or re-dispatch the current stage within ``max_retries``."""
    sync_lock.ensure_mutable(hub.data_dir)
    with _immediate(hub):
        snapshot = _runtime_snapshot(hub, task_id)
        task = must_get_task(hub, task_id)
        if try_status(task["status"]) not in IN_PROGRESS:
            raise invalid("can only retry a running task")
        if try_status(task["status"]) in INTERRUPTED:
            raise invalid("approval gates are still unresolved")
        stages = workflow_stages(task["steps"])
        stage_index = task["step_index"]
        if not 0 <= stage_index < len(stages):
            raise invalid("invalid stage index")
        idxs = stages[stage_index]
        sender = from_agent if from_agent is not None else "human"
        if task["pending_agents"]:
            window_full = len(task["open_agents"]) >= task["max_parallel"]
            nothing_completed_yet = len(task["open_agents"]) + len(task["pending_agents"]) == len(idxs)
            if not window_full or not nothing_completed_yet:
                if window_full:
                    raise invalid("parallel window is full; complete an open member to wake queued agents")
                from src.agents.store.tasks_dispatch import _fill_parallel_window, _Window

                window = _Window(task["last_message_id"], list(task["open_agents"]), list(task["pending_agents"]))
                _fill_parallel_window(hub, task_id, task, sender, note, window, task["output_watermark_id"])
                attempt = task["attempts"].get(str(stage_index), 1)
                status = aggregate_wait_status(hub, task, stage_index, attempt)
                if status == "failed":
                    window.open.clear()
                    window.pending.clear()
                persist_task_runtime(
                    hub, task_id, status, stage_index, window.last_handoff, task["output_watermark_id"],
                    task["attempts"], window.open, window.pending,
                )
                return must_get_task(hub, task_id)
        max_retries = max((task["steps"][i]["max_retries"] for i in idxs), default=0)
        attempts = task["attempts"].get(str(stage_index), 1)
        if attempts > max_retries:
            persist_task_runtime(
                hub, task_id, "failed", stage_index, task["last_message_id"], task["output_watermark_id"],
                task["attempts"], [], [], expected=snapshot,
            )
            exhausted = invalid(
                f"max_retries ({max_retries}) exhausted for stage {stage_index} (attempts={attempts}); task marked failed"
            )
            retried = None
        else:
            from src.agents.store.tasks_dispatch import activate_stage

            # Keep the current window until redispatch succeeds; activate_stage writes the new one.
            # activate_stage bumps the attempt counter; the IMMEDIATE lock serialises that bump.
            exhausted = None
            retried = activate_stage(hub, task_id, task, task["step_index"], sender, note if note is not None else "retry")
    if exhausted is not None:
        raise exhausted
    return retried


def cancel_task(hub: Hub, task_id: str) -> dict:
    from src.agents.store import tasks_subflow as sub

    changed = hub.conn.execute(_SQL["cancel_task"], (now_rfc3339(), task_id)).rowcount
    if changed == 0:
        raise not_found(task_id)
    sub.reconcile_after_terminal(hub, task_id)
    return must_get_task(hub, task_id)
