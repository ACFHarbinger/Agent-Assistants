"""Agents proposing research directions toward a goal (Lab architecture).

Second-Mind's Lab brief: agents propose research directions toward a goal and
suggest what to learn next. This module:

1. Builds a context pack from the goal, claim inventory and existing proposals.
2. Always computes a deterministic **heuristic** from claim gaps (offline).
3. When an AgentConfig is supplied, runs CA's multi-agent orchestrator
   (``src.agents.agent.commands.run_agent_task``) and parses JSON directions
   from the role output.
4. When only a model_config is supplied, makes one ``llm_seam`` turn.

No network happens unless a runner or orchestrator call is requested. Tests
install a fake LLM client the same way ``/ca/run`` tests do.
"""

from __future__ import annotations

import json
import re
import uuid
from collections.abc import Callable
from typing import Any

from src.agents.lab.claims import ClaimReport, Empirical, Formal
from src.agents.lab.cozo import index as cozo_index
from src.agents.lab.goals import Goal, Proposal, get_goal, list_proposals, save_proposal
from src.agents.lab.vault import lint_vault_claims

TOPIC_LAB_PROPOSALS = "lab-proposals"

Runner = Callable[[str], str]


PROPOSE_INSTRUCTIONS = """You are the Research Lab. Propose research directions toward the goal
and what to learn next. Reply with a single JSON object, no markdown fences:

{"directions": [
  {
    "title": "short direction name",
    "rationale": "why this moves the goal",
    "learn_next": ["concrete thing to learn or read next"],
    "related_claims": ["vault-relative claim path"],
    "confidence": 0.0
  }
]}

Rules:
- Do not say a claim is proved unless its record has formal: formalized,
  faithfulness: reviewed-statement, and review: reviewed.
- A run may only add SUPPORTS or REFUTES evidence; it never writes formal,
  faithfulness, or review.
- Prefer directions that close a documented gap (missing formalisation,
  unchecked faithfulness, no empirical run, a refutation that still sits
  at review: reviewed).
- learn_next must be specific (a paper, a definition, a Lean declaration,
  a dataset, a method).
"""


def build_context(goal: Goal, reports: list[ClaimReport], existing: list[Proposal]) -> str:
    """Prompt body: the goal, claim inventory, and directions already on file."""
    lines = [
        f"# Goal: {goal.title}",
        f"status: {goal.status}",
        "",
        goal.body.strip() or "(no body)",
        "",
        "## Claim inventory",
    ]
    if not reports:
        lines.append("(no #Claim notes in the vault)")
    for report in reports:
        record = report.lint.record
        lines.append(
            f"- {report.path}: empirical={record.empirical} formal={record.formal} "
            f"faithfulness={record.faithfulness} review={record.review} "
            f"verdict={report.lint.verdict}"
        )
        for finding in report.lint.findings:
            lines.append(f"  - {finding.severity} {finding.code}: {finding.message}")
    lines.append("")
    lines.append("## Existing proposals")
    if not existing:
        lines.append("(none)")
    for proposal in existing:
        lines.append(f"- {proposal.title}: {proposal.rationale}")
    lines.append("")
    lines.append(PROPOSE_INSTRUCTIONS)
    return "\n".join(lines)


def heuristic_proposals(goal: Goal, reports: list[ClaimReport]) -> list[Proposal]:
    """Offline directions from claim-gap rules. No model, no network."""
    out: list[Proposal] = []
    now_source = "heuristic"

    def add(title: str, rationale: str, learn_next: list[str], related: list[str]) -> None:
        out.append(
            Proposal(
                id=uuid.uuid4().hex[:12],
                goal_id=goal.id,
                title=title,
                rationale=rationale,
                learn_next=learn_next,
                related_claims=related,
                confidence=0.4,
                agent="lab-heuristic",
                source=now_source,
            )
        )

    if not reports:
        add(
            f"Map what must be known to reach {goal.title}",
            "The vault has no #Claim notes yet, so the first step is to write the "
            "claims the goal depends on and tag them #Claim with the four ADR-001 fields.",
            [
                "Write one #Claim note per load-bearing statement of the goal",
                "Fill empirical, formal, faithfulness and review (defaults are the lowest values)",
            ],
            [],
        )
        return out

    unchecked = [r for r in reports if r.lint.record.faithfulness == "unchecked"]
    missing_formal = [r for r in reports if r.lint.record.formal == Formal.MISSING]
    no_run = [r for r in reports if r.lint.record.empirical == Empirical.NONE]
    refuted = [r for r in reports if r.lint.record.empirical == Empirical.REFUTED]
    failing = [r for r in reports if r.lint.verdict == "fail"]

    if failing:
        paths = [r.path for r in failing[:5]]
        add(
            "Repair claim records that fail the promotion rules",
            "ADR-001 §4 rejects these notes, so no direction that treats them as proved "
            "is sound until the findings are fixed.",
            [f"Open {path} and clear its lint findings" for path in paths],
            paths,
        )
    if unchecked:
        paths = [r.path for r in unchecked[:5]]
        add(
            "Review formal statements against the intended theorems",
            "faithfulness is still unchecked: a Lean build accepting a proof is not "
            "enough until a human confirms the statement file matches the textbook claim.",
            [
                "Read each statement file against the definition the goal uses",
                "Set faithfulness: reviewed-statement or concern; concern blocks promotion",
            ],
            paths,
        )
    if missing_formal:
        paths = [r.path for r in missing_formal[:5]]
        add(
            "Formalise the claims that still have formal: missing",
            "Without a named Lean declaration (or a reviewed bibliographic source) "
            "the record cannot be reviewed, and prose must not say the claim is proved.",
            [
                "Name the Lean declaration or add a reviewed_source",
                "Record axioms from a Lean build (axioms_source: build)",
            ],
            paths,
        )
    if no_run:
        paths = [r.path for r in no_run[:5]]
        add(
            "Design runs that can SUPPORT or REFUTE the open claims",
            "A run may write empirical and evidence only. Until a run exists, empirical "
            "stays none and the goal has no experimental spine.",
            [
                "Pre-register the metric, seeds and budget in the experiment card",
                "Import one archived run before launching a new graph",
            ],
            paths,
        )
    if refuted:
        paths = [r.path for r in refuted[:5]]
        add(
            "Revisit refuted claims instead of promoting them",
            "review: reviewed is illegal while empirical is refuted. Either demote "
            "the review or design a follow-up that can change the evidence.",
            [f"Decide whether {path} is withdrawn or still in play" for path in paths],
            paths,
        )
    if not out:
        add(
            f"Next learning step for {goal.title}",
            "The claim inventory currently passes the promotion rules. The next work "
            "is to pick the gap between those claims and the goal itself.",
            [
                "Name one capability the goal needs that no current claim covers",
                "Write that capability as a new #Claim note",
            ],
            [r.path for r in reports[:5]],
        )
    return out


_JSON_OBJECT = re.compile(r"\{.*\}", re.DOTALL)


def parse_directions_json(text: str, goal_id: str, *, agent: str | None, task_id: str | None,
                          source: str) -> list[Proposal]:
    """Pull a ``directions`` array out of model text. Invalid JSON yields nothing."""
    blob = text.strip()
    if blob.startswith("```"):
        blob = re.sub(r"^```(?:json)?\s*", "", blob)
        blob = re.sub(r"\s*```$", "", blob)
    match = _JSON_OBJECT.search(blob)
    if match is None:
        return []
    try:
        data = json.loads(match.group(0))
    except json.JSONDecodeError:
        return []
    rows = data.get("directions") if isinstance(data, dict) else None
    if not isinstance(rows, list):
        return []
    out: list[Proposal] = []
    for row in rows:
        if not isinstance(row, dict):
            continue
        title = row.get("title")
        rationale = row.get("rationale")
        if not isinstance(title, str) or not title.strip():
            continue
        if not isinstance(rationale, str):
            rationale = ""
        learn = row.get("learn_next") if isinstance(row.get("learn_next"), list) else []
        related = row.get("related_claims") if isinstance(row.get("related_claims"), list) else []
        confidence = row.get("confidence")
        if not isinstance(confidence, (int, float)) or isinstance(confidence, bool):
            confidence = None
        out.append(
            Proposal(
                id=uuid.uuid4().hex[:12],
                goal_id=goal_id,
                title=title.strip(),
                rationale=rationale.strip(),
                learn_next=[str(item) for item in learn if isinstance(item, str) and item.strip()],
                related_claims=[
                    str(item) for item in related if isinstance(item, str) and item.strip()
                ],
                confidence=None if confidence is None else float(confidence),
                agent=agent,
                task_id=task_id,
                source=source,
            )
        )
    return out


def _store(proposals: list[Proposal]) -> list[dict]:
    stored = []
    idx = cozo_index()
    for proposal in proposals:
        saved = save_proposal(proposal)
        payload = saved.to_dict()
        idx.upsert_proposal(payload)
        stored.append(payload)
    return stored


def propose_directions(
    goal_id: str,
    *,
    config: Any | None = None,
    model_config: dict | None = None,
    runner: Runner | None = None,
    work_dir: str | None = None,
) -> dict:
    """Propose directions for ``goal_id``. Returns the stored proposals and the context used.

    ``config`` is an ``AgentConfig`` (the ``/ca/run`` shape) and runs the
    orchestrator. ``model_config`` is a single-turn ``llm_seam`` call.
    ``runner`` is a test seam that receives the context prompt and returns text.
    Heuristic proposals are always included; orchestrator/model rows are extra.
    """
    from src.agents import events

    goal = get_goal(goal_id)
    reports = lint_vault_claims()
    existing = list_proposals(goal_id)
    context = build_context(goal, reports, existing)
    heuristic = heuristic_proposals(goal, reports)
    generated: list[Proposal] = []
    task_id: str | None = None
    result_text: str | None = None

    if runner is not None:
        result_text = runner(context)
        generated = parse_directions_json(
            result_text, goal.id, agent="runner", task_id=None, source="runner"
        )
    elif config is not None:
        from src.agents.agent import commands, llm_seam

        outcome = commands.run_agent_task(config, context, client=llm_seam.client())
        task_id = outcome.get("task_id")
        result_text = str(outcome.get("result") or "")
        generated = parse_directions_json(
            result_text, goal.id, agent="orchestrator", task_id=task_id, source="orchestrator"
        )
    elif model_config is not None:
        from src.agents.agent import llm_seam
        import threading

        result_text = llm_seam.client().chat_completion(
            model_config, context, work_dir, "Lab directions", None, threading.Event()
        )
        generated = parse_directions_json(
            result_text, goal.id, agent="lab", task_id=None, source="model"
        )

    stored = _store(heuristic + generated)
    events.publish(
        TOPIC_LAB_PROPOSALS,
        {"goal_id": goal.id, "count": len(stored), "task_id": task_id},
    )
    return {
        "goal": goal.to_dict(),
        "proposals": stored,
        "heuristic_count": len(heuristic),
        "model_count": len(generated),
        "task_id": task_id,
        "context": context,
    }
