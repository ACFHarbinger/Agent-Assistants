"""CAS (computer algebra) routes, ``/ca/cas``.

Port of Second-Mind ``middleware/src/second_mind/cas`` (FastAPI on 8742). Control already
owns HTTP, so the checks run in the ``cas`` worker (SymPy) instead of a second server.

| Second-Mind | Route | Role |
| --- | --- | --- |
| ``GET /health`` | ``GET /ca/cas/health`` | ANY |
| ``POST /verify-derivation`` | ``POST /ca/cas/verify-derivation`` ``{source, target}`` | ANY |
"""

from __future__ import annotations

from src.agents import workers
from src.agents.routes import ANY, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request


def cas_health(_request: Request) -> dict:
    result = workers.call("cas", "health", {})
    if not isinstance(result, dict):
        raise JobError("cas worker returned a bad health reply", 502)
    return result


def cas_verify_derivation(request: Request) -> dict:
    body = b.body(request)
    source = b.text(body, "source")
    target = b.text(body, "target")
    result = workers.call("cas", "verify_derivation", {"source": source, "target": target})
    if not isinstance(result, dict) or "verified" not in result:
        raise JobError("cas worker returned a bad verify reply", 502)
    return result


ROUTES = (
    Route("GET", "/ca/cas/health", ANY, cas_health),
    Route("POST", "/ca/cas/verify-derivation", ANY, cas_verify_derivation),
)
