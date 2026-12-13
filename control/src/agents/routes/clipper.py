"""Web clipper routes, ``/ca/clipper``.

| Route | Role |
| --- | --- |
| ``GET /ca/clipper/status`` | OVERSEER |
| ``POST /ca/clipper/clip`` ``{url, title?, html, truncated?, commit?}`` | OPEN |

OPEN because the Manifest V3 extension is not a dashboard account: it sends the
clipper bearer token stored under ``<CA_HOME>/clipper.token``. Preview
(``commit`` false or omitted) does not write; ``commit`` true files a ``#WebClip``.
"""

from __future__ import annotations

from datetime import datetime

from src.agents import events
from src.agents.clipper.extract import ClipRequest, MAX_HTML_BYTES, preview_clip
from src.agents.clipper.file import file_clip
from src.agents.clipper.gate import CLIP_PATH
from src.agents.clipper.token import load_or_create_token, tokens_match
from src.agents.routes import OPEN, OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request

CLIPPER_FILED = "hub:clipper-filed"
CLIP_BODY_LIMIT = 2 * 1024 * 1024
BODY_LIMITS = {("POST", CLIP_PATH): CLIP_BODY_LIMIT}


def status(_request: Request) -> dict:
    return {
        "host": "127.0.0.1",
        "path": CLIP_PATH,
        "token": load_or_create_token(),
        "default_port": 8878,
    }


def clip(request: Request) -> dict:
    expected = load_or_create_token()
    presented = _clipper_token(request)
    if not presented or not tokens_match(presented, expected):
        raise JobError("missing token", 401)
    data = b.body(request)
    url = b.text(data, "url")
    title = b.opt_text(data, "title") or ""
    html = b.opt_text(data, "html") or ""
    truncated = bool(data.get("truncated")) if data.get("truncated") is not None else False
    if data.get("truncated") is not None and not isinstance(data.get("truncated"), bool):
        raise JobError("truncated must be a boolean or null")
    commit = bool(data.get("commit")) if data.get("commit") else False
    if data.get("commit") is not None and not isinstance(data.get("commit"), bool):
        raise JobError("commit must be a boolean or null")
    captured = datetime.now().strftime("%Y-%m-%d")
    incoming = ClipRequest(
        url=url, title=title, html=html, truncated=truncated, captured_at=captured
    )
    if len(html) > MAX_HTML_BYTES:
        raise JobError("page is too large to clip")
    outcome = file_clip(incoming) if commit else preview_clip(incoming)
    if commit:
        events.publish(CLIPPER_FILED, {"path": outcome.path, "id": outcome.id})
    return outcome.to_json()


def _clipper_token(request: Request) -> str:
    value = (request.authorization or "").strip()
    if value.lower().startswith("bearer "):
        return value[7:].strip()
    return ""


ROUTES = (
    Route("GET", "/ca/clipper/status", OVERSEER, status),
    Route("POST", CLIP_PATH, OPEN, clip),
)
