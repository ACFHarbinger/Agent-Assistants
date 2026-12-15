"""Advisory consistency probes and disagreement recording for store.scorecard."""

from __future__ import annotations

import itertools
import math
from collections import defaultdict

from src.agents.store import sync_lock
from src.agents.store.audit import insert_audit_event
from src.agents.store.hub import Hub
from src.agents.store.jsontext import to_compact
from src.agents.store.scorecard import (
    _FAIL,
    _SQL,
    CURRENCY_EPSILON,
    DISAGREEMENT_OP,
    DIVERGENCE_FACTOR,
    _or,
    _rows,
    _ts_ns,
    as_f64,
    as_str,
    first_str,
    get,
    loads,
)
from src.agents.store.text import trim


def _probe(probe: str, subject: str, state: str, reason: str | None, ids: list[str], agents: list[str]) -> dict:
    return {
        "probe": probe,
        "subject": subject,
        "state": state,
        "reason": reason,
        "source_event_ids": ids,
        "linked_agents": agents,
    }


_RANK = {"disagreement": 2, "unknown": 1, "ok": 0}


def merge_candidates(probes: list[dict]) -> list[dict]:
    """One row per (probe, subject): the strongest state, the first reason, the union of ids."""
    merged: dict[tuple[str, str], dict] = {}
    for probe in probes:
        key = (probe["probe"], probe["subject"])
        entry = merged.setdefault(key, _probe(probe["probe"], probe["subject"], probe["state"], None, [], []))
        if _RANK[probe["state"]] > _RANK[entry["state"]]:
            entry["state"] = probe["state"]
        if entry["reason"] is None and probe["reason"] is not None:
            entry["reason"] = probe["reason"]
        for event_id in probe["source_event_ids"]:
            if event_id not in entry["source_event_ids"]:
                entry["source_event_ids"].append(event_id)
        for agent in probe["linked_agents"]:
            if agent not in entry["linked_agents"]:
                entry["linked_agents"].append(agent)
    return list(merged.values())



def probe_quota_vs_cost(hub: Hub) -> list[dict]:
    """Measured per-request cost against balance movement between ``quota.snapshot`` rows."""
    snapshots: dict[str, list[tuple[str, float, str]]] = {}
    for event_id, observed_at, raw in _rows(hub, _SQL["list_quota_snapshots"]):
        value = loads(raw)
        if value is _FAIL:
            continue
        provider = _or(as_str(get(value, "provider")), "unknown")
        balance = as_f64(get(value, "balance"))
        if balance is not None:
            snapshots.setdefault(provider, []).append((observed_at, balance, event_id))
    usage: list[tuple[str, float, str, str]] = []
    for event_id, observed_at, raw in _rows(hub, _SQL["list_provider_usage_events"]):
        value = loads(raw)
        if value is _FAIL:
            continue
        provider = _or(as_str(get(value, "provider")), "unknown")
        cost = as_f64(get(value, "cost"))
        if cost is not None and math.isfinite(cost) and cost >= 0.0:
            usage.append((provider, cost, observed_at, event_id))
    probe = "quota_vs_cost"
    if not snapshots:
        reason = "no quota.snapshot rows yet — snapshots record on explicit quota refresh"
        return [_probe(probe, "global", "unknown", reason, [], [])]
    out = []
    for provider in sorted(snapshots):
        points = snapshots[provider]
        all_ids = [p[2] for p in points]
        if len(points) < 2:
            out.append(_probe(probe, provider, "unknown", "need at least two balance snapshots to form a window", all_ids, []))
            continue
        evaluated = 0
        evidence: list[str] = []
        disagreements: list[tuple[str, list[str]]] = []
        for (prev_t, prev_b, prev_id), (curr_t, curr_b, curr_id) in itertools.pairwise(points):
            delta = prev_b - curr_b
            if delta < 0.0:
                continue  # a top-up makes the window incomparable
            evaluated += 1
            total, ids = 0.0, []
            for p, cost, t, event_id in usage:
                if p == provider and prev_t < t <= curr_t:
                    ids.append(event_id)
                    total += cost
            evidence += [prev_id, curr_id]
            bigger, smaller = max(total, delta), min(total, delta)
            reason = None
            if bigger <= CURRENCY_EPSILON:
                reason = None
            elif smaller <= CURRENCY_EPSILON:
                if total > delta:
                    reason = f"measured usage spend {total:.4f} in window with no balance movement"
                else:
                    reason = (
                        f"balance decreased {delta:.4f} with no measured usage rows in window"
                        " (out-of-band account use is a possible benign cause)"
                    )
            elif bigger > smaller * DIVERGENCE_FACTOR:
                reason = (
                    f"measured usage spend {total:.4f} and balance decrease {delta:.4f} diverge by more than"
                    " 2x within the declared coverage model"
                )
            if reason is not None:
                disagreements.append((reason, [prev_id, curr_id, *ids]))
        if evaluated == 0:
            reason = "no comparable windows — every interval contained a top-up"
            out.append(_probe(probe, provider, "unknown", reason, all_ids, []))
        elif disagreements:
            reason, sources = disagreements[0]
            extra = evaluated - 1
            if extra > 0:
                reason = f"{reason} ({extra} more window(s) evaluated)"
            out.append(_probe(probe, provider, "disagreement", reason, sources, []))
        else:
            out.append(_probe(probe, provider, "ok", None, evidence, []))
    return out


def _is_claim_op(op: str) -> bool:
    return op == "provider.usage" or op.startswith(("os_tool.", "budget.", "mcp."))


def _time_lte(evidence: str, action: str) -> bool:
    """Evidence counts only when it is not after the action; a bad timestamp proves nothing."""
    left, right = _ts_ns(evidence), _ts_ns(action)
    return left is not None and right is not None and left <= right


def _assignment_evidence(hub: Hub, namespace: str, slice_id: str) -> dict[str, str]:
    """Earliest time-valid authorization per agent: task handoffs (and their wakes), or session joins."""
    evidence: dict[str, str] = {}

    def absorb(agent: str, at: str) -> None:
        agent = trim(agent)
        if not agent:
            return
        existing = evidence.get(agent)
        if existing is None or _time_lte(at, existing) and at != existing:
            evidence[agent] = at

    if namespace == "task":
        for agent, at in _rows(hub, _SQL["list_task_handoff_evidence"], (slice_id,)):
            absorb(agent, at)
        for agent, at, handoff_at in _rows(hub, _SQL["list_task_wake_evidence"], (slice_id,)):
            if _time_lte(handoff_at, at):
                absorb(agent, at)
    else:
        for agent, at in _rows(hub, _SQL["list_session_member_evidence"], (slice_id,)):
            absorb(agent, at)
    return evidence


def probe_claimant_consistency(hub: Hub) -> list[dict]:
    """Action claims on a task or session against authority that existed when the work happened."""
    by_slice: dict[tuple[str, str], dict[str, list[tuple[str, str]]]] = {}
    for event_id, operation, observed_at, raw in _rows(hub, _SQL["list_audit_events_for_claims"]):
        if not _is_claim_op(operation):
            continue
        value = loads(raw)
        if value is _FAIL:
            continue
        agent = first_str(value, "actor_agent", "agent")
        agent = trim(agent) if agent is not None else ""
        if not agent:
            continue
        task = as_str(get(value, "task_id"))
        if task:
            key = ("task", task)
        else:
            session = first_str(value, "work_session_id", "session_id")
            if not session:
                continue
            key = ("session", session)
        by_slice.setdefault(key, {}).setdefault(agent, []).append((event_id, observed_at))
    out = []
    for namespace, slice_id in sorted(by_slice):
        agents = by_slice[(namespace, slice_id)]
        names = sorted(agents)
        ids = [event_id for name in names for event_id, _ in agents[name]]
        evidence = _assignment_evidence(hub, namespace, slice_id)
        unproven = [
            name
            for name in names
            if not (name in evidence and all(_time_lte(evidence[name], at) for _, at in agents[name]))
        ]
        subject = f"{namespace}:{slice_id}"
        if not unproven:
            out.append(_probe("claimant_consistency", subject, "ok", None, ids, names))
        else:
            reason = (
                f"no time-valid authorization for {', '.join(unproven)} at the action — current assignment and"
                " ordinary messages are not historical authority; actor plurality is not an ownership verdict"
            )
            out.append(_probe("claimant_consistency", subject, "unknown", reason, ids, unproven))
    return out


def compute_probe_candidates(hub: Hub) -> list[dict]:
    out = probe_quota_vs_cost(hub)
    out.append(_probe(
        "network_vs_provider_log", "global", "unknown",
        "awaiting the T6 (#346) local-only sample store and an agreed local read contract; sockets without"
        " billed calls (MCP, git, DNS) are often legitimate, so endpoint/time/source coverage must be defined"
        " before this probe enables",
        [], [],
    ))
    out += probe_claimant_consistency(hub)
    out.append(_probe(
        "git_scope_vs_touch_set", "global", "unknown",
        "no git-diff source in the Hub yet; the recorded touch-set half (os_tool.ran cmdline) awaits a git collector",
        [], [],
    ))
    return merge_candidates(out)


def persist_probe_disagreements(hub: Hub, probes: list[dict]) -> None:
    """Write one ``scorecard.disagreement`` row per new (probe, subject); never fails the read."""
    fresh = merge_candidates([p for p in probes if p["state"] == "disagreement"])
    if not fresh:
        return
    try:
        sync_lock.ensure_mutable(hub.data_dir)
    except Exception:  # noqa: BLE001 - best effort, never fails the read
        return
    conn = hub.conn
    try:
        conn.execute(_SQL["begin_immediate"])
    except Exception:  # noqa: BLE001 - best effort, never fails the read
        return
    try:
        existing: set[tuple[str, str]] = set()
        for (raw,) in _rows(hub, _SQL["list_unresolved_disagreements"], (DISAGREEMENT_OP,)):
            value = loads(raw)
            if value is not _FAIL:
                existing.add((as_str(get(value, "probe")) or "", as_str(get(value, "subject")) or ""))
        root = str(hub.data_dir)
        for probe in fresh:
            key = (probe["probe"], probe["subject"])
            if key in existing:
                continue
            existing.add(key)
            process = {
                "kind": "scorecard.probe",
                "probe": probe["probe"],
                "subject": probe["subject"],
                "reason": probe["reason"],
                "source_event_ids": probe["source_event_ids"],
                "agents": probe["linked_agents"],
            }
            try:
                insert_audit_event(conn, root, root, DISAGREEMENT_OP, to_compact(process), None)
            except Exception:  # noqa: BLE001, S110 - one bad insert must not poison the rest
                pass
        conn.execute(_SQL["commit"])
    except Exception:  # noqa: BLE001 - best effort, never fails the read
        conn.execute(_SQL["rollback"])


def unresolved_disagreement_counts(hub: Hub) -> dict[str, int]:
    counts: dict[str, int] = defaultdict(int)
    for (raw,) in _rows(hub, _SQL["list_unresolved_disagreements"], (DISAGREEMENT_OP,)):
        agents = get(loads(raw), "agents")
        if isinstance(agents, list):
            for agent in agents:
                if isinstance(agent, str):
                    counts[agent] += 1
    return counts
