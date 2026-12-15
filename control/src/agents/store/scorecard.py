"""Team scorecard (``store/scorecard/``): agent, harness and provider rows, read from the audit chain.

Every figure carries its provenance (``measured``, ``estimated`` or ``unknown``); nothing
is ever folded into one score. The owner (no caller, a blank caller or ``human``) also gets
the review digest, the advisory probes and the reviewer signature. Other callers see only
what ``orchestration.scorecard_visibility`` allows.

The one write is best effort: a probe disagreement is recorded once as a
``scorecard.disagreement`` audit row. The quota probe is the only one that can disagree.
"""

from __future__ import annotations

import json
import math
import sys
from collections import defaultdict
from functools import cmp_to_key

from src.agents.store._sql import load_sql
from src.agents.store.clock import Rfc3339Error, now_ns, now_rfc3339, parse_rfc3339
from src.agents.store.hub import Hub
from src.agents.store.text import trim

OWNER_ONLY, AGENTS_OWN_CARD, ALL_AGENTS = "owner_only", "agents_own_card", "all_agents"
KNOWN_HARNESSES = (
    "claude", "cursor", "gemini", "grok", "opencode", "deepseek", "vibe", "muse", "qwen", "kimi", "hermes", "chat",
)
DIGEST_WINDOW_DAYS = 7
DISAGREEMENT_OP = "scorecard.disagreement"
REVIEW_FINDING_OP = "review.finding"
REVIEW_FINDING_CORRECTED_OP = "review.finding_corrected"
CURRENCY_EPSILON = 0.005
DIVERGENCE_FACTOR = 2.0
U64_MAX = 2**64 - 1
_NS = 1_000_000_000
_SQL = load_sql("scorecard")


# ---------------------------------------------------------------------------- serde_json Value helpers


def _reject_constant(name: str) -> None:
    raise ValueError(f"not JSON: {name}")


def loads(raw: str) -> object:
    """``serde_json::from_str::<Value>``; unreadable text is the ``_FAIL`` marker."""
    try:
        return json.loads(raw, parse_constant=_reject_constant)
    except (ValueError, RecursionError):
        return _FAIL


_FAIL = object()


def get(value: object, key: str) -> object:
    """``Value::get``: a key of an object, else None."""
    return value.get(key) if isinstance(value, dict) else None


def as_str(value: object) -> str | None:
    return value if isinstance(value, str) else None


def as_u64(value: object) -> int | None:
    if isinstance(value, int) and not isinstance(value, bool) and 0 <= value <= U64_MAX:
        return value
    return None


def as_f64(value: object) -> float | None:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    try:
        return float(value)
    except OverflowError:
        return None


def first_str(value: object, *keys: str) -> str | None:
    """``get(a).or_else(get(b))...and_then(as_str)``: the first key present decides."""
    if not isinstance(value, dict):
        return None
    for key in keys:
        if key in value:
            return as_str(value[key])
    return None


def _or(value: str | None, default: str) -> str:
    """``unwrap_or``: only a missing value takes the default; an empty string stays."""
    return default if value is None else value


def string_field(value: object, key: str) -> str | None:
    text = as_str(get(value, key))
    return (trim(text) or None) if text is not None else None


def slice_stamp(process_raw: str) -> dict:
    """``SliceStamp::from_json_str``: task, session and agent, trimmed, blank as None."""
    value = loads(process_raw)
    if value is _FAIL:
        value = None
    return {
        "task_id": string_field(value, "task_id"),
        "work_session_id": string_field(value, "work_session_id") or string_field(value, "session_id"),
        "agent": string_field(value, "agent"),
    }


def _ts_ns(text: str) -> int | None:
    try:
        return parse_rfc3339(text)
    except Rfc3339Error:
        return None


# ---------------------------------------------------------------------------- figures


def figure(value: float | None, provenance: str, unit: str, coverage: dict | None = None) -> dict:
    return {"value": value, "provenance": provenance, "unit": unit, "coverage": coverage}


def measured(value: float, unit: str) -> dict:
    return figure(float(value), "measured", unit)


def unknown(unit: str) -> dict:
    return figure(None, "unknown", unit)


def is_security_class_op(op: str) -> bool:
    return (
        op.startswith(("os_tool.", "vault.", "secret.", "oversight.", "mcp.invoke", "guardrail."))
        or op in ("tcp.auth_rejected", "budget.stopped")
    )


def is_open_security_event(status: str, op: str) -> bool:
    if status in ("approved", "resolved"):
        return False
    if op in ("os_tool.denied", "tcp.auth_rejected", "budget.stopped"):
        return True
    if op == "os_tool.proposed":
        return status in ("pending", "quarantined")
    return status == "quarantined"


class Usage:
    """``UsageAccumulator``: token and cost totals over ``provider.usage`` rows."""

    def __init__(self) -> None:
        self.prompt_tokens = 0
        self.completion_tokens = 0
        self.has_tokens = False
        self.cost = 0.0
        self.has_cost = False
        self.request_count = 0
        self.token_measurements = 0
        self.cost_measurements = 0

    def observe(self, row: object) -> None:
        prompt = as_u64(get(row, "prompt_tokens"))
        completion = as_u64(get(row, "completion_tokens"))
        self.prompt_tokens = min(self.prompt_tokens + (prompt or 0), U64_MAX)
        self.completion_tokens = min(self.completion_tokens + (completion or 0), U64_MAX)
        self.has_tokens |= prompt is not None or completion is not None
        self.token_measurements += int(prompt is not None and completion is not None)
        cost = as_f64(get(row, "cost"))
        if cost is not None and math.isfinite(cost) and cost >= 0.0:
            self.cost += cost
            self.has_cost = True
            self.cost_measurements += 1
        self.request_count += 1

    def _figure(self, present: bool, value: float, unit: str, count: int) -> dict:
        out = measured(value, unit) if present else unknown(unit)
        out["coverage"] = {"measured_requests": count, "total_requests": self.request_count}
        return out

    def tokens_figure(self) -> dict:
        total = float(self.prompt_tokens) + float(self.completion_tokens)
        return self._figure(self.has_tokens, total, "tokens", self.token_measurements)

    def cost_figure(self) -> dict:
        return self._figure(self.has_cost, self.cost, "currency", self.cost_measurements)



def _rows(hub: Hub, sql: str, args: tuple = ()) -> list[tuple]:
    return hub.conn.execute(sql, args).fetchall()


# ---------------------------------------------------------------------------- scorecard


def is_owner(caller: str | None) -> bool:
    return caller is None or not trim(caller) or caller == "human"


def _empty_view() -> dict:
    return {
        "agents": [], "harnesses": [], "providers": [], "digest": None, "aggregation_version": 1,
        "generated_at": now_rfc3339(), "probes": [], "reviewers": [],
    }


def _agent_order(a: dict, b: dict) -> int:
    """Open security rows, then the oldest pending human decision, then measured cost, then id."""
    if len(a["open_security_events"]) != len(b["open_security_events"]):
        return len(b["open_security_events"]) - len(a["open_security_events"])
    ta, tb = a["oldest_pending_human_decision"], b["oldest_pending_human_decision"]
    if ta is not None and tb is not None and ta != tb:
        return -1 if ta < tb else 1
    if (ta is None) != (tb is None):
        return -1 if ta is not None else 1
    ca, cb = a["measured_cost_units"], b["measured_cost_units"]
    if ca is not None and cb is not None and abs(ca - cb) > sys.float_info.epsilon:
        return -1 if cb < ca else (1 if cb > ca else 0)
    if (ca is None) != (cb is None):
        return -1 if ca is not None else 1
    return -1 if a["agent_id"] < b["agent_id"] else (1 if a["agent_id"] > b["agent_id"] else 0)


def _agent_row(
    agent_id: str, name: str, oversight: str | None, events: list, pending: str | None, budget: tuple | None,
    usage: Usage, badges: int,
) -> dict:
    limit, spent, paused = (budget[0], budget[1], budget[2]) if budget is not None else (None, None, False)
    if usage.has_cost:
        cost, provenance, measured_units, estimated_units = usage.cost_figure(), "measured", usage.cost, None
    elif spent is not None:
        cost, provenance, measured_units, estimated_units = figure(spent, "estimated", "units"), "estimated", None, spent
    else:
        cost, provenance, measured_units, estimated_units = usage.cost_figure(), "unknown", None, None
    return {
        "agent_id": agent_id,
        "display_name": name,
        "oversight_role": oversight,
        "open_security_events": events,
        "oldest_pending_human_decision": pending,
        "tokens": usage.tokens_figure(),
        "cost": cost,
        "measured_cost_units": measured_units,
        "estimated_cost_units": estimated_units,
        "budget_spent": spent,
        "budget_limit": limit,
        "budget_paused": paused,
        "provenance": provenance,
        "task_count": unknown("tasks"),
        "unresolved_disagreements": badges,
    }


def get_scorecard(hub: Hub, caller: str | None, visibility: str) -> dict:
    """``HubStore::get_scorecard``: the view ``caller`` may see under ``visibility``."""
    from src.agents.store.scorecard_digest import (
        _has_oversight_column,
        get_owner_digest,
        reviewer_signature,
    )
    from src.agents.store.scorecard_probes import (
        compute_probe_candidates,
        persist_probe_disagreements,
        unresolved_disagreement_counts,
    )

    owner = is_owner(caller)
    if not owner and visibility == OWNER_ONLY:
        return _empty_view()
    digest = get_owner_digest(hub, now_ns()) if owner else None
    probes = compute_probe_candidates(hub)
    persist_probe_disagreements(hub, probes)
    badges = unresolved_disagreement_counts(hub)

    agents_query = (
        _SQL["list_agents_with_oversight_role"] if _has_oversight_column(hub) else _SQL["list_agents_with_role"]
    )
    agents_map: dict[str, tuple[str, str | None]] = {
        r[0]: (r[1], r[2]) for r in _rows(hub, agents_query)
    }
    budgets = {
        r[0]: (float(r[1]), float(r[2]), r[3] != 0)
        for r in _rows(hub, _SQL["list_agent_budgets"])
    }
    oldest_decisions: dict[str, str] = {}
    for from_a, to_json, created in _rows(hub, _SQL["list_pending_gate_approvals_brief"]):
        targets = loads(to_json)
        if (
            isinstance(targets, list)
            and "human" in targets
            and (from_a not in oldest_decisions or created < oldest_decisions[from_a])
        ):
            oldest_decisions[from_a] = created

    security: dict[str, list[dict]] = defaultdict(list)
    agent_usage: dict[str, Usage] = defaultdict(Usage)
    provider_usage: dict[tuple[str, str | None], Usage] = defaultdict(Usage)
    for event_id, operation, observed_at, raw, status in _rows(hub, _SQL["list_audit_events_full"]):
        meta = loads(raw)
        if meta is _FAIL:
            meta = None
        actor = first_str(meta, "actor_agent", "agent", "actor")
        if operation == "provider.usage":
            provider = _or(as_str(get(meta, "provider")), "unknown")
            provider_usage[(provider, as_str(get(meta, "via_gateway")))].observe(meta)
            agent_usage[actor if actor is not None else "unattributed"].observe(meta)
        if is_security_class_op(operation) and is_open_security_event(status, operation):
            security[actor if actor is not None else "unattributed"].append({
                "id": event_id,
                "operation": operation,
                "observed_at": observed_at,
                "status": status,
                "task_id": as_str(get(meta, "task_id")),
                "work_session_id": first_str(meta, "work_session_id", "session_id"),
                "provenance": "measured",
            })
        if actor is not None and actor not in agents_map:
            agents_map[actor] = (actor, None)

    rows = []
    for agent_id in sorted(agents_map):
        name, oversight = agents_map[agent_id]
        rows.append(_agent_row(
            agent_id, name, oversight, security.pop(agent_id, []), oldest_decisions.pop(agent_id, None),
            budgets.pop(agent_id, None), agent_usage.pop(agent_id, None) or Usage(), badges.get(agent_id, 0),
        ))
    stray_events = security.pop("unattributed", [])
    stray_usage = agent_usage.pop("unattributed", None) or Usage()
    if stray_events or stray_usage.request_count > 0:
        row = _agent_row(
            "unattributed", "Unattributed Operations", None, stray_events, None, None, stray_usage,
            badges.get("unattributed", 0),
        )
        rows.append(row)
    rows.sort(key=cmp_to_key(_agent_order))

    harnesses = []
    workspaces: list[str] = []
    for harness, workspace, session_id, mode, state in _rows(hub, _SQL["list_harness_registrations"]):
        if workspace not in workspaces:
            workspaces.append(workspace)
        harnesses.append({
            "harness": harness,
            "workspace": workspace,
            "coverage": "managed" if mode == "managed" else "observed",
            "linked_agent_id": None,  # writer_owner is a lease token, not a roster agent
            "disk_session_id": session_id,
            "state": state,
            "session_count": measured(1.0, "sessions"),
        })
    for workspace in workspaces or ["default"]:
        for known in KNOWN_HARNESSES:
            if not any(h["harness"] == known and h["workspace"] == workspace for h in harnesses):
                harnesses.append({
                    "harness": known,
                    "workspace": workspace,
                    "coverage": "unregistered",
                    "linked_agent_id": None,
                    "disk_session_id": None,
                    "state": None,
                    "session_count": unknown("sessions"),
                })

    providers = []
    for provider, via in sorted(provider_usage, key=lambda k: (k[0], k[1] is not None, k[1] or "")):
        usage = provider_usage[(provider, via)]
        providers.append({
            "provider": provider,
            "via_gateway": via,
            "tokens": usage.tokens_figure(),
            "cost": usage.cost_figure(),
            "request_count": measured(float(usage.request_count), "requests"),
        })

    if not owner and visibility == AGENTS_OWN_CARD:
        rows = [r for r in rows if r["agent_id"] == caller]
        harnesses = [h for h in harnesses if h["linked_agent_id"] == caller]
        providers = []

    return {
        "agents": rows,
        "harnesses": harnesses,
        "providers": providers,
        "digest": digest,
        "aggregation_version": 1,
        "generated_at": now_rfc3339(),
        "probes": probes if owner else [],
        "reviewers": reviewer_signature(hub) if owner else [],
    }
