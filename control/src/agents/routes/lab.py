"""Research Lab routes, ``/ca/lab`` (Second-Mind ``src-tauri/src/lab`` native port).

| Second-Mind command | Route | Role |
| --- | --- | --- |
| ``lab_status`` | ``GET /ca/lab/status`` | ANY |
| ``lab_lint_claims`` | ``GET /ca/lab/claims`` | ANY |
| (new: run evidence) | ``POST /ca/lab/claims/evidence`` ``{path, kind, run}`` | OVERSEER |
| (new: goals) | ``GET /ca/lab/goals`` / ``POST /ca/lab/goals`` | ANY / OVERSEER |
| (new: one goal) | ``GET /ca/lab/goals/{id}`` | ANY |
| (new: proposals) | ``GET /ca/lab/goals/{id}/proposals`` | ANY |
| (new: propose) | ``POST /ca/lab/goals/{id}/propose`` ``{config?, model_config?}`` | OVERSEER |

Reads never fail because a Lab dependency is missing: status lists what is
absent. Writes are overseer-only. Propose runs through CA's orchestrator when
``config`` is present (same shape as ``POST /ca/run``); otherwise it stores
the offline heuristic and, optionally, one ``llm_seam`` turn.
"""

from __future__ import annotations

from src.agents.agent.types import ConfigError, parse_agent_config, parse_model_config
from src.agents.lab import cozo as lab_cozo
from src.agents.lab.claims import Evidence, EvidenceKind
from src.agents.lab.directions import propose_directions
from src.agents.lab.goals import create_goal, get_goal, list_goals, list_proposals
from src.agents.lab.status import lab_status
from src.agents.lab.vault import apply_evidence_at, lint_vault_claims
from src.agents.routes import ANY, OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request


def get_status(request: Request) -> dict:
    del request
    return lab_status()


def get_claims(request: Request) -> dict:
    del request
    reports = [report.to_dict() for report in lint_vault_claims()]
    idx = lab_cozo.index()
    for report in reports:
        idx.upsert_claim(report)
    return {"reports": reports}


def post_evidence(request: Request) -> dict:
    body = b.body_of(request)
    rel = b.text_arg(body, "path")
    kind = b.text_arg(body, "kind")
    run = b.text_arg(body, "run")
    if kind not in EvidenceKind.VALUES:
        raise JobError(f"kind must be one of {' | '.join(EvidenceKind.VALUES)}")
    try:
        evidence = Evidence(kind=kind, run=run)
        apply_evidence_at(rel, evidence)
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except ValueError as exc:
        raise JobError(str(exc)) from exc
    reports = [report.to_dict() for report in lint_vault_claims() if report.path == rel]
    return {"path": rel, "reports": reports}


def get_goals(request: Request) -> dict:
    del request
    return {"goals": [goal.to_dict() for goal in list_goals()]}


def post_goal(request: Request) -> dict:
    body = b.body_of(request)
    title = b.text_arg(body, "title")
    body_text = b.opt_text_arg(body, "body") or ""
    status = b.opt_text_arg(body, "status") or "active"
    try:
        goal = create_goal(title, body_text, status)
    except ValueError as exc:
        raise JobError(str(exc)) from exc
    lab_cozo.index().upsert_goal(goal.to_dict())
    from src.agents import events

    events.publish("lab-goal", {"id": goal.id, "title": goal.title})
    return {"goal": goal.to_dict()}


def get_goal_route(request: Request) -> dict:
    goal_id = request.args[0]
    try:
        return {"goal": get_goal(goal_id).to_dict()}
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except ValueError as exc:
        raise JobError(str(exc)) from exc


def get_proposals(request: Request) -> dict:
    goal_id = request.args[0]
    try:
        get_goal(goal_id)
        proposals = list_proposals(goal_id)
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except ValueError as exc:
        raise JobError(str(exc)) from exc
    return {"goal_id": goal_id, "proposals": [item.to_dict() for item in proposals]}


def post_propose(request: Request) -> dict:
    goal_id = request.args[0]
    body = b.body_of(request)
    config_raw = body.get("config")
    model_raw = body.get("model_config")
    config = None
    model_config = None
    try:
        if config_raw is not None:
            config = parse_agent_config(config_raw)
        if model_raw is not None:
            model_config = parse_model_config(model_raw, "model_config.")
        return propose_directions(goal_id, config=config, model_config=model_config)
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except (ValueError, ConfigError) as exc:
        raise JobError(str(exc)) from exc
    except Exception as exc:  # noqa: BLE001 — orchestrator failures are the request's error
        from src.agents.agent.commands import RunError
        from src.shared.errors import JobError as _Job

        if isinstance(exc, RunError):
            raise JobError(str(exc), exc.status or 400) from exc
        if isinstance(exc, _Job):
            raise
        raise JobError(str(exc) or type(exc).__name__, 400) from exc


ROUTES: tuple[Route, ...] = (
    Route("GET", "/ca/lab/status", ANY, get_status),
    Route("GET", "/ca/lab/claims", ANY, get_claims),
    Route("POST", "/ca/lab/claims/evidence", OVERSEER, post_evidence),
    Route("GET", "/ca/lab/goals", ANY, get_goals),
    Route("POST", "/ca/lab/goals", OVERSEER, post_goal),
    Route("GET", "/ca/lab/goals/{id}", ANY, get_goal_route),
    Route("GET", "/ca/lab/goals/{id}/proposals", ANY, get_proposals),
    Route("POST", "/ca/lab/goals/{id}/propose", OVERSEER, post_propose),
)
