"""CozoDB worker stub for the Second-Mind knowledge store.

Control stays standard-library only. Durable Cozo access (pycozo / cozo-embedded)
belongs here. Until those packages are installed, planner / recurrence / review
use the in-memory ``src.agents.knowledge.store.KnowledgeStore``.

Methods:

| Method | Params | Result |
| --- | --- | --- |
| ``ping`` | none | ``{"available": bool, "engine": str, "reason": str?}`` |
| ``schema_dir`` | none | absolute path of the migrated ``.cozo`` files |
"""

from __future__ import annotations

from pathlib import Path

from src.shared.errors import JobError

def schema_dir() -> Path:
    return Path(__file__).resolve().parents[2] / "knowledge" / "schemas"


def ping(_params: object = None) -> dict:
    try:
        import pycozo  # noqa: F401
    except ImportError:
        return {
            "available": False,
            "engine": "memory",
            "reason": "pycozo is not installed; control uses KnowledgeStore",
        }
    return {"available": True, "engine": "cozo-embedded"}


def schema_dir_call(_params: object = None) -> dict:
    path = schema_dir()
    files = sorted(p.name for p in path.glob("*.cozo")) if path.is_dir() else []
    return {"path": str(path), "files": files}


def run(_params: object = None) -> dict:
    """Reserved for the graph lane's Cozo queries. Not implemented in this PR."""
    raise JobError("Cozo run is not wired; use KnowledgeStore in control", 501)


HANDLERS = {
    "ping": ping,
    "schema_dir": schema_dir_call,
    "run": run,
}
