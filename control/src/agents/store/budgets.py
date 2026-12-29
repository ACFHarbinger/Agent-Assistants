"""Agent spend budgets and the provider-call gate (``policies/mod.rs``, ``budget_gate.rs``).

Units are caller-defined; the store only compares totals. A budget pauses once spend reaches
its limit, and a paused agent gets no wakes until a human calls ``resume_agent``. The
exhaustion and shutdown flows write a Markdown handoff under ``markdown/handoffs/`` and send a
handoff message, as Rust does.
"""

from __future__ import annotations

import math
from pathlib import Path

from src.agents.store import slice_stamp, sync_lock
from src.agents.store._sql import load_sql
from src.agents.store.agents import upsert_agent
from src.agents.store.clock import now_rfc3339
from src.agents.store.errors import StoreError, invalid, not_found
from src.agents.store.hub import Hub
from src.agents.store.jsontext import f64_display
from src.agents.store.messages import send_message

DEFAULT_PROVIDER_CALL_UNITS = 1.0

_SQL = load_sql("budgets")


def _status(row: tuple) -> dict:
    return {
        "agent_id": row[0],
        "limit_units": float(row[1]),
        "spent_units": float(row[2]),
        "paused": row[3] != 0,
        "updated_at": row[4],
    }


def get_budget(hub: Hub, agent_id: str) -> dict | None:
    row = hub.conn.execute(_SQL["get_budget"], (agent_id,)).fetchone()
    return None if row is None else _status(row)


def _must_get(hub: Hub, agent_id: str) -> dict:
    found = get_budget(hub, agent_id)
    if found is None:
        raise not_found(agent_id)
    return found


def set_agent_budget(hub: Hub, agent_id: str, limit_units: float) -> dict:
    """Set or reset a budget: spend goes back to 0 and any pause clears."""
    sync_lock.ensure_mutable(hub.data_dir)
    if limit_units <= 0.0:  # as Rust: NaN is not refused here (JSON cannot carry one)
        raise invalid("limit_units must be > 0")
    upsert_agent(hub, agent_id, agent_id)
    hub.conn.execute(_SQL["upsert_budget"], (agent_id, float(limit_units), now_rfc3339()))
    return _must_get(hub, agent_id)


def _begin(hub: Hub) -> None:
    hub.conn.execute(_SQL["begin_immediate"])


def _commit(hub: Hub) -> None:
    hub.conn.execute(_SQL["commit"])


def _rollback(hub: Hub) -> None:
    if hub.conn.in_transaction:
        hub.conn.execute(_SQL["rollback"])


def record_budget_usage(hub: Hub, agent_id: str, amount: float) -> dict:
    """Add spend after the fact; pauses at the limit but writes no handoff."""
    sync_lock.ensure_mutable(hub.data_dir)
    amount = float(amount)
    _check_amount(amount)
    _begin(hub)
    try:
        budget = get_budget(hub, agent_id)
        if budget is None:
            raise not_found(f"no budget set for {agent_id}")
        hub.conn.execute(_SQL["add_spend"], (amount, amount, now_rfc3339(), agent_id))
        status = _must_get(hub, agent_id)
        _commit(hub)
        return status
    except BaseException:
        _rollback(hub)
        raise


def _check_amount(amount: float) -> None:
    if not math.isfinite(amount) or amount <= 0.0:
        raise invalid("budget amount must be finite and > 0")


def try_consume_budget(hub: Hub, agent_id: str, amount: float) -> dict:
    """Reserve spend before a call; a reservation past the limit pauses and is refused."""
    sync_lock.ensure_mutable(hub.data_dir)
    amount = float(amount)
    _check_amount(amount)
    _begin(hub)
    try:
        budget = get_budget(hub, agent_id)
        if budget is None:
            raise not_found(f"no budget set for {agent_id}")
        if budget["paused"]:
            raise invalid(f"{agent_id} budget is paused")
        now = now_rfc3339()
        changed = hub.conn.execute(
            _SQL["consume_spend"],
            (amount, amount, now, agent_id, amount),
        ).rowcount
        if changed == 0:
            current = get_budget(hub, agent_id)
            if current is None:
                raise not_found(f"no budget set for {agent_id}")
            if current["paused"]:
                raise invalid(f"{agent_id} budget is paused")
            next_spent = current["spent_units"] + amount
            hub.conn.execute(_SQL["pause_budget"], (now, agent_id))
            _commit(hub)
            raise invalid(
                f"budget exceeded for {agent_id}: {f64_display(next_spent)}/{f64_display(current['limit_units'])} units"
            )
        status = _must_get(hub, agent_id)
        _commit(hub)
        return status
    except StoreError:
        _rollback(hub)
        raise
    except BaseException:
        _rollback(hub)
        raise


def resume_agent(hub: Hub, agent_id: str) -> dict:
    """Clear a budget pause (an owner action)."""
    sync_lock.ensure_mutable(hub.data_dir)
    changed = hub.conn.execute(_SQL["resume_budget"], (now_rfc3339(), agent_id)).rowcount
    if changed == 0:
        raise not_found(agent_id)
    return _must_get(hub, agent_id)


def _handoff_path(hub: Hub, now: str, agent_id: str, suffix: str) -> Path:
    handoffs = hub.data_dir / "markdown" / "handoffs"
    try:
        handoffs.mkdir(parents=True, exist_ok=True)
    except OSError as err:
        raise StoreError("io", str(err)) from err
    stamp = now.replace(":", "-").replace(".", "-")
    return handoffs / f"{stamp}-{agent_id.replace('/', '__')}{suffix}.md"


def _write(path: Path, text: str) -> None:
    """``fs::write``; any failure, a NUL in the agent id included, is ``HubError::Io`` (500)."""
    try:
        path.write_text(text, encoding="utf-8")
    except (OSError, ValueError) as err:
        raise StoreError("io", str(err)) from err


def pause_for_budget(
    hub: Hub,
    agent_id: str,
    task_id: str | None,
    objective: str,
    completed: str,
    missing: str,
    delegate_to: str | None,
) -> dict:
    """Pause the agent, write the exhaustion summary and hand the work to ``delegate_to``."""
    sync_lock.ensure_mutable(hub.data_dir)
    if get_budget(hub, agent_id) is None:
        raise not_found(f"no budget set for {agent_id}")
    now = now_rfc3339()
    hub.conn.execute(_SQL["pause_budget"], (now, agent_id))
    status = _must_get(hub, agent_id)
    delegate = delegate_to if delegate_to is not None else "human"
    summary = (
        f"# Budget-exhaustion handoff: {agent_id}\n\n"
        f"Generated: {now}\n\n"
        f"- agent: `{agent_id}`\n"
        f"- task: `{task_id if task_id is not None else '-'}`\n"
        f"- spent: {f64_display(status['spent_units'])} / {f64_display(status['limit_units'])} units\n\n"
        f"## Objective\n\n{objective}\n\n"
        f"## Completed\n\n{completed}\n\n"
        f"## Missing / next steps\n\n{missing}\n\n"
        f"## Delegated to\n\n`{delegate}`\n"
    )
    path = _handoff_path(hub, now, agent_id, "")
    _write(path, summary)
    message = send_message(
        hub, agent_id, delegate, "handoff", summary, "budget exhausted: handoff", None, task_id
    )
    return {"status": status, "summary_path": str(path), "handoff_message_id": message["id"]}


def record_shutdown(
    hub: Hub,
    agent_id: str,
    task_id: str | None,
    objective: str,
    reason: str,
    delegate_to: str | None,
) -> dict:
    """Pause any budget, write a shutdown summary and hand the work on."""
    sync_lock.ensure_mutable(hub.data_dir)
    hub.conn.execute(_SQL["pause_budget"], (now_rfc3339(), agent_id))
    delegate = delegate_to if delegate_to is not None else "human"
    now = now_rfc3339()
    summary = (
        f"# Shutdown handoff: {agent_id}\n\nGenerated: {now}\n\n"
        f"- task: `{task_id if task_id is not None else '-'}`\n- delegated to: `{delegate}`\n"
        f"- reason: {reason}\n\n## Objective\n\n{objective}\n"
    )
    path = _handoff_path(hub, now, agent_id, "-shutdown")
    _write(path, summary)
    message = send_message(
        hub, agent_id, delegate, "handoff", summary, "shutdown: handoff required", None, task_id
    )
    return {"summary_path": str(path), "handoff_message_id": message["id"]}


def _gate_audit(hub: Hub, operation: str, agent_id: str, amount: float, status: dict, stamp: dict) -> None:
    """``record_budget_gate_audit``; best effort, as Rust ignores its result."""
    stamp = dict(stamp)
    if stamp.get("agent") is None:
        stamp["agent"] = agent_id
    process = {
        "kind": "budget_gate",
        "agent": agent_id,
        "amount": amount,
        "spent_units": status["spent_units"],
        "limit_units": status["limit_units"],
        "paused": status["paused"],
    }
    try:
        slice_stamp.record_stamped_audit(hub, hub.data_dir, operation, process, stamp)
    except StoreError:
        pass


def gate_provider_call(
    hub: Hub,
    agent_id: str,
    amount: float,
    stamp: dict,
    objective: str,
    completed: str,
    missing: str,
    delegate_to: str | None,
) -> dict:
    """Decide whether a provider call may start (``ProviderCallGate``).

    No budget: ``unmetered``. Already paused: ``stopped`` without a handoff. A reservation
    that fits: ``reserved`` and a ``budget.reserved`` audit row. One that does not: pause,
    write the exhaustion handoff, ``stopped`` with it, and a ``budget.stopped`` row.
    """
    amount = float(amount)
    _check_amount(amount)
    sync_lock.ensure_mutable(hub.data_dir)
    existing = get_budget(hub, agent_id)
    if existing is None:
        return {"decision": "unmetered"}
    if existing["paused"]:
        return {"decision": "stopped", "status": existing}
    try:
        status = try_consume_budget(hub, agent_id, amount)
    except StoreError as err:
        if err.kind != "invalid":
            raise
    else:
        _gate_audit(hub, "budget.reserved", agent_id, amount, status, stamp)
        return {"decision": "reserved", "status": status}
    outcome = pause_for_budget(hub, agent_id, stamp.get("task_id"), objective, completed, missing, delegate_to)
    _gate_audit(hub, "budget.stopped", agent_id, amount, outcome["status"], stamp)
    return {"decision": "stopped", "status": outcome["status"], "handoff": outcome}
