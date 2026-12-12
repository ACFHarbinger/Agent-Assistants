"""``python -m src.agents.workers.cas``: SymPy CAS worker."""

from __future__ import annotations

from src.agents.workers.cas.verify import health, verify_derivation
from src.agents.workers.protocol import serve
from src.shared.errors import JobError


def _params(raw: object) -> dict:
    if not isinstance(raw, dict):
        raise JobError("params must be an object", 400)
    return raw


def _verify(raw: object) -> object:
    params = _params(raw)
    source = params.get("source")
    target = params.get("target")
    if not isinstance(source, str) or not isinstance(target, str):
        raise JobError("source and target must be strings", 400)
    return verify_derivation(source, target)


serve({"health": lambda params: health(), "verify_derivation": _verify})
