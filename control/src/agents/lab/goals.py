"""Lab goals and stored direction proposals.

A goal is a Markdown note under ``<CA_HOME>/lab/goals/<id>.md``. Proposals are
JSON files under ``<CA_HOME>/lab/proposals/<goal_id>/<id>.json``. The files are
the write authority; Cozo (when wired) is a rebuildable index.
"""

from __future__ import annotations

import json
import re
import uuid
from dataclasses import dataclass, field
from pathlib import Path

from src.agents import paths
from src.agents.store.clock import now_rfc3339
from src.agents.store.jsontext import to_compact
from src.agents.store.text import trim

_SLUG = re.compile(r"[^a-z0-9]+")
GOAL_STATUSES = ("active", "paused", "done")


def lab_root() -> Path:
    return paths.data_root() / "lab"


def goals_dir() -> Path:
    return lab_root() / "goals"


def proposals_dir(goal_id: str) -> Path:
    return lab_root() / "proposals" / goal_id


def _valid_id(value: str) -> bool:
    return bool(value) and all(ch.isalnum() or ch in "-_." for ch in value) and ".." not in value


def _slug(title: str) -> str:
    slug = _SLUG.sub("-", title.casefold()).strip("-")
    return (slug[:48] or "goal").strip("-")


@dataclass
class Goal:
    id: str
    title: str
    body: str
    created_at: str
    updated_at: str
    status: str = "active"

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "title": self.title,
            "body": self.body,
            "created_at": self.created_at,
            "updated_at": self.updated_at,
            "status": self.status,
        }

    def render(self) -> str:
        return (
            f"---\n"
            f"id: {self.id}\n"
            f"title: {json.dumps(self.title)}\n"
            f"status: {self.status}\n"
            f"created_at: {self.created_at}\n"
            f"updated_at: {self.updated_at}\n"
            f"---\n{self.body.rstrip()}\n"
        )


@dataclass
class Proposal:
    id: str
    goal_id: str
    title: str
    rationale: str
    learn_next: list[str] = field(default_factory=list)
    related_claims: list[str] = field(default_factory=list)
    confidence: float | None = None
    agent: str | None = None
    created_at: str = ""
    task_id: str | None = None
    source: str = "heuristic"

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "goal_id": self.goal_id,
            "title": self.title,
            "rationale": self.rationale,
            "learn_next": list(self.learn_next),
            "related_claims": list(self.related_claims),
            "confidence": self.confidence,
            "agent": self.agent,
            "created_at": self.created_at,
            "task_id": self.task_id,
            "source": self.source,
        }


def _parse_goal(raw: str, fallback_id: str) -> Goal:
    from src.agents.lab.claims import _bounds, _entries, _find, _optional_text

    bounds = _bounds(raw)
    now = now_rfc3339()
    if bounds is None:
        return Goal(
            id=fallback_id,
            title=fallback_id,
            body=raw,
            created_at=now,
            updated_at=now,
        )
    entries = _entries(raw, bounds)
    status = _optional_text(entries, "status") or "active"
    if status not in GOAL_STATUSES:
        status = "active"
    title = _optional_text(entries, "title") or fallback_id
    return Goal(
        id=_optional_text(entries, "id") or fallback_id,
        title=title,
        body=raw[bounds.body_start :],
        created_at=_optional_text(entries, "created_at") or now,
        updated_at=_optional_text(entries, "updated_at") or now,
        status=status,
    )


def create_goal(title: str, body: str = "", status: str = "active") -> Goal:
    title = trim(title)
    if not title:
        raise ValueError("title must not be empty")
    if status not in GOAL_STATUSES:
        raise ValueError(f"status must be one of {' | '.join(GOAL_STATUSES)}")
    now = now_rfc3339()
    short = uuid.uuid4().hex[:8]
    goal_id = f"{_slug(title)}-{short}"
    goal = Goal(
        id=goal_id,
        title=title,
        body=body or "",
        created_at=now,
        updated_at=now,
        status=status,
    )
    directory = goals_dir()
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / f"{goal.id}.md"
    path.write_text(goal.render(), encoding="utf-8")
    return goal


def list_goals() -> list[Goal]:
    directory = goals_dir()
    if not directory.is_dir():
        return []
    goals: list[Goal] = []
    for path in sorted(directory.glob("*.md")):
        raw = path.read_text(encoding="utf-8")
        goals.append(_parse_goal(raw, path.stem))
    return goals


def get_goal(goal_id: str) -> Goal:
    if not _valid_id(goal_id):
        raise ValueError(f"goal id `{goal_id}` is not a plain name")
    path = goals_dir() / f"{goal_id}.md"
    if not path.is_file():
        raise FileNotFoundError(f"goal `{goal_id}` is not a file")
    return _parse_goal(path.read_text(encoding="utf-8"), goal_id)


def save_proposal(proposal: Proposal) -> Proposal:
    if not proposal.created_at:
        proposal.created_at = now_rfc3339()
    directory = proposals_dir(proposal.goal_id)
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / f"{proposal.id}.json"
    path.write_text(to_compact(proposal.to_dict()) + "\n", encoding="utf-8")
    return proposal


def list_proposals(goal_id: str) -> list[Proposal]:
    if not _valid_id(goal_id):
        raise ValueError(f"goal id `{goal_id}` is not a plain name")
    directory = proposals_dir(goal_id)
    if not directory.is_dir():
        return []
    out: list[Proposal] = []
    for path in sorted(directory.glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            continue
        out.append(
            Proposal(
                id=str(data.get("id") or path.stem),
                goal_id=str(data.get("goal_id") or goal_id),
                title=str(data.get("title") or ""),
                rationale=str(data.get("rationale") or ""),
                learn_next=[str(x) for x in data.get("learn_next") or [] if isinstance(x, str)],
                related_claims=[
                    str(x) for x in data.get("related_claims") or [] if isinstance(x, str)
                ],
                confidence=(
                    data.get("confidence")
                    if isinstance(data.get("confidence"), (int, float))
                    else None
                ),
                agent=data.get("agent") if isinstance(data.get("agent"), str) else None,
                created_at=str(data.get("created_at") or ""),
                task_id=data.get("task_id") if isinstance(data.get("task_id"), str) else None,
                source=str(data.get("source") or "stored"),
            )
        )
    return out
