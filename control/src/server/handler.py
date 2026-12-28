"""HTTP request handler for the merged control server.

Part of :mod:`src.server` (split from one module; the package re-exports every name).

One handler class serves both products. After the request gate, which every route passes, a
path under ``/ca/`` is CA's: the route table of ``src.agents.routes``, the role contract (OPEN,
ANY, OVERSEER), the access log and serde_json body errors. Any other path, ``/health``
included, is Rogue Play's: ``_dispatch_rp`` runs Rogue Play's chain of checks and its own
``routes`` functions, logs to its audit file and reports body errors in its own words."""

from __future__ import annotations

import json
import os
import sys
import threading
import time
import traceback
from contextlib import suppress
from http.server import BaseHTTPRequestHandler
from pathlib import Path
from urllib.parse import unquote, urlparse

from src.agents import events
from src.agents.clipper.gate import clipper_cors_origin, clipper_extension_write
from src.agents.routes import OPEN, OVERSEER
from src.agents.serde_json import loads as serde_loads
from src.server import routes
from src.server.accounts import (
    access_log,
    accounts_initialized,
    audit,
    authenticate,
    require_role,
)
from src.shared.errors import JobError
from src.shared.request import Request, query_map

from .rp_handler import RPHandlerMixin
from .security import _IMAGE_LIMIT, _JSON_LIMIT

SERVICE = "ca-control"
# The service names this server answers as: CA's, and Rogue Play's, which its dashboard's probe
# looks for in the raw reply.
FAMILIES = ("ca-control", "rogue-play-dashboard")
# Methods whose JSON body is read. DELETE is one: ``DELETE /ca/harness/sessions/embedded`` takes
# ``{id}`` in its body (Cross's brief, 2026-12-11). An empty body reads as ``{}``.
_BODY_METHODS = frozenset({"POST", "PUT", "PATCH", "DELETE"})
# A successful OVERSEER GET is logged, attempt and outcome together, at most once per this many
# seconds per (account, route pattern) (Cross, 2026-12-11). Failures and every other method
# are logged every time.
GET_LOG_INTERVAL = 60.0
_THROTTLE_LOCK = threading.Lock()


# What a CORS preflight may ask for: Rogue Play's upload headers belong to its routes only.
_CORS_HEADERS = {
    "ca": "content-type, authorization",
    "rp": "content-type, x-image-name, x-file-name, x-caption, x-timestamp, authorization",
}


_NOT_ROGUE_PLAY = ("this route needs files of the host repository, which is not Rogue Play's "
                   "(it has no pipeline/)")


def _host_policy(path: str) -> str:
    """Which Host rule judges ``path``: CA's for ``/ca/``, either product's for ``/health``,
    Rogue Play's for the rest (see ``security._host_allowed``)."""
    return "health" if path == "/health" else _family_of(path)


def _family_of(path: str) -> str:
    """``"ca"`` for a path under ``/ca/``, ``"rp"`` (Rogue Play's, ``/health`` included) otherwise."""
    return "ca" if path.startswith("/ca/") else "rp"


def _decoded_url_path(path: str) -> str:
    """Percent-decode ``path`` until it stops changing, so mixed and nested encodings are visible."""
    decoded = path
    for _ in range(8):
        nxt = unquote(decoded)
        if nxt == decoded:
            return decoded
        decoded = nxt
    return decoded


def _unsafe_url_path(path: str) -> bool:
    """True when ``path`` or its decoded form walks up, uses a backslash, or carries a NUL."""
    decoded = _decoded_url_path(path)
    return any(token in value for value in (path, decoded) for token in ("..", "\\", "\x00"))


def _host_rejected(server: object, host: str, path: str) -> bool:
    """True when Host is missing or not on the allow-list. The Host rule is always in force."""
    return not host or not _host_allowed(server, host, _host_policy(path))


def _log_attempt_now(server: object, key: tuple[str, str]) -> bool:
    """Whether an OVERSEER GET writes its attempt line now. False while a success for ``key``
    was logged less than ``GET_LOG_INTERVAL`` ago on the server's ``access_clock`` (monotonic by
    default; tests set their own); the attempt is then held, and written with its outcome only
    if that is a failure. The state lives on the server, so servers do not share it."""
    clock = getattr(server, "access_clock", time.monotonic)
    with _THROTTLE_LOCK:
        previous = server.__dict__.setdefault("_access_get_logged", {}).get(key)
        return previous is None or clock() - previous >= GET_LOG_INTERVAL


def _logged_success(server: object, key: tuple[str, str]) -> None:
    """A success line for ``key`` was written: its minute starts now."""
    clock = getattr(server, "access_clock", time.monotonic)
    with _THROTTLE_LOCK:
        server.__dict__.setdefault("_access_get_logged", {})[key] = clock()


def _delete_request(query: dict[str, list[str]], body: dict) -> tuple[dict[str, list[str]], dict]:
    """A DELETE's arguments may come in the query (the dashboard sends no body) or in a JSON body.
    Each side gets the other's string values it lacks, so a route reads them from either. A key
    on both sides keeps its own value on each (the routes read the query first, so it wins)."""
    merged_query = dict(query)
    merged_body = dict(body)
    for key, values in query.items():
        merged_body.setdefault(key, values[0])
    for key, value in body.items():
        if isinstance(value, str):
            merged_query.setdefault(key, [value])
    return merged_query, merged_body


def _json_reason(exc: BaseException) -> str:
    """The serde_json error category for a refused body (the wording P7's routes already used)."""
    text = str(exc)
    if isinstance(exc, UnicodeDecodeError):
        return "invalid UTF-8"
    if "number out of range" in text or text.endswith(" is not JSON"):  # NaN / Infinity literals
        return "number out of range"
    if "surrogate" in text:
        return "lone surrogate in a string"
    if "recursion limit" in text or isinstance(exc, RecursionError):
        return "recursion limit exceeded"
    return "syntax error"


def _in_host(filename) -> bool:
    """True when ``filename`` lies under the host repository (not under the data root)."""
    from common.paths import repo_root

    try:
        Path(filename).resolve().relative_to(repo_root().resolve())
    except (TypeError, ValueError):
        return False
    return True


class ControlHandler(RPHandlerMixin, BaseHTTPRequestHandler):
    server_version = "CAControl/1.0"
    # Set per request: "ca" for a path under /ca/, "rp" for any other.
    _family = "rp"

    def _private_provenance(self) -> bool:
        path = getattr(self, "path", "").partition("?")[0]
        return path == "/private/provenance" or path.startswith("/private/provenance/")

    def send_header(self, keyword: str, value: str) -> None:
        # A preview handler can otherwise supply its own public max-age.
        if keyword.lower() == "cache-control" and self._private_provenance():
            return
        super().send_header(keyword, value)

    def end_headers(self) -> None:
        # Enforce this for every response, including HEAD, ranges, errors and preflight.
        if self._private_provenance():
            super().send_header("Cache-Control", "private, no-store")
        super().end_headers()

    def do_GET(self) -> None:
        self._dispatch("GET")

    def do_HEAD(self) -> None:
        self._dispatch("HEAD")

    def do_POST(self) -> None:
        self._dispatch("POST")

    def do_PUT(self) -> None:
        self._dispatch("PUT")

    def do_PATCH(self) -> None:
        self._dispatch("PATCH")

    def do_DELETE(self) -> None:
        self._dispatch("DELETE")

    def do_OPTIONS(self) -> None:
        host = self.headers.get("Host", "").strip().lower()
        path = urlparse(self.path).path
        self._family = _family_of(path)
        if getattr(self.server, "catalog_session", None) is not None:
            self._send(404, {"error": "not found"})
            return
        if _unsafe_url_path(path):
            self._send(404, {"error": "not found"})
            return
        if _host_rejected(self.server, host, path):
            self._send(403, {"error": "host not allowed"})
            return
        self.send_response(204)
        self._cors()
        self.end_headers()

    def log_message(self, fmt: str, *args: object) -> None:
        # Keep the terminal (and the dashboard's log tail) readable.
        return

    def _dispatch(self, method: str) -> None:
        self.account = None
        self.privileged_action = None
        self._throttle_key = None
        self._attempt_held = False
        self._allow = None
        self._family = "rp"
        try:
            parsed = urlparse(self.path)
            path = parsed.path
            if _unsafe_url_path(path):
                raise JobError("not found", 404)
            self._family = _family_of(path)
            # The request gate, before any route: see _host_allowed and _same_origin_write.
            # A missing Host skips DNS-rebinding defence, so it is refused like a foreign Host.
            host = self.headers.get("Host", "").strip().lower()
            if _host_rejected(self.server, host, path):
                raise JobError("host not allowed", 403)
            if (method not in _SAFE_METHODS
                    and not _same_origin_write(self.server, self.headers, host)
                    and not clipper_extension_write(path, self.headers)):
                raise JobError("cross-site request refused", 403)
            if getattr(getattr(self, "server", None), "catalog_session", None) is not None:
                if self._private_provenance():
                    from src.server.synthetic_catalog import handle

                    handle(self, method, path, parsed.query)
                elif method == "GET" and path == "/health":
                    self._send(200, {"ok": True, "service": SERVICE})
                else:
                    raise JobError("not found", 404)
            elif self._family == "ca":
                self._dispatch_ca(method, path, parsed)
            else:
                self._dispatch_rp(method, path, parsed)
        except (BrokenPipeError, ConnectionResetError):
            return  # the client went away (a held poll, a page reload, an aborted Range request)
        except JobError as exc:
            message = str(exc)
            if exc.status == 503 and message.startswith("catalog bridge communication failed") \
                    and self._family == "rp" and not routes.host_is_rogue_play():
                message = _NOT_ROGUE_PLAY  # the bridge starts in the host's pipeline/, which is not there
            # A revoked watch may wake after its window and connection have closed.
            with suppress(BrokenPipeError, ConnectionResetError):
                self._send(exc.status, {"error": message})
        except FileNotFoundError as exc:
            if (not self._private_provenance() and self._family == "rp"
                    and not routes.host_is_rogue_play() and _in_host(exc.filename)):
                # Rogue Play's handlers read game/, pipeline/ and .agent/ of the host repository.
                print(f"rogue play route {self.path.split('?')[0]}: missing {exc.filename}", file=sys.stderr)
                self._send(503, {"error": _NOT_ROGUE_PLAY})
            else:
                self._internal_error()
        except Exception:  # noqa: BLE001 — never expose local paths or credentials
            self._internal_error()

    def _internal_error(self) -> None:
        if self._private_provenance():
            print("private provenance request failed", file=sys.stderr)
        else:
            traceback.print_exc(file=sys.stderr)
        try:
            self._send(500, {"error": "internal error"})
        except (BrokenPipeError, ConnectionResetError):
            return

    def _dispatch_ca(self, method: str, path: str, parsed) -> None:
        """A ``/ca/`` request: CA's route table and role contract."""
        found = self.server.table.find(method, path)
        authorization = self.headers.get("Authorization", "")
        if found is not None and found[0].role == OPEN:
            try:
                self.account = authenticate(authorization)
            except JobError:
                self.account = None  # an OPEN row answers anyone
        else:
            # Unknown paths need an account too, so a stranger cannot map the table.
            self.account = authenticate(authorization)
        if found is None:
            allowed = self.server.table.methods(path)
            if allowed:
                self._allow = ", ".join(allowed)
                raise JobError("method not allowed", 405)
            raise JobError("not found", 404)
        row, args = found
        if row.role == OVERSEER:
            self.privileged_action = f"{method} {path}"
            require_role(self.account)
            if method == "GET":
                self._throttle_key = (self.account["name"], row.path)
                self._attempt_held = not _log_attempt_now(self.server, self._throttle_key)
            # Record the attempt before any privileged side effect (a GET in its quiet
            # minute holds it, and writes it with its outcome only if that fails).
            if not self._attempt_held:
                access_log(self.account["name"], self.privileged_action, "attempt")
        if isinstance(row.call, str):
            getattr(self, row.call)()
            return
        if row.call is None:
            raise JobError("not found", 404)
        body = self._read_json(self.server.table.body_limit(row)) if method in _BODY_METHODS else None
        query = query_map(parsed.query)
        if method == "DELETE":
            query, body = _delete_request(query, body or {})
        request = Request(args, query, body, authorization=authorization)
        status, payload, ctype = routes.call(row, request)
        self._send(status, payload, ctype)

    def _health(self) -> None:
        """RP's /health body (``ok``, ``service``, ``session``) plus pid, uptime, the event boot id
        and the ``families`` served.

        Open to anyone on a loopback bind. On a network bind, once accounts exist, it needs a
        valid token like any ANY row, so a stranger on the LAN learns nothing (Cross, 2026-12-11).
        """
        if self.server.session_kind != "loopback" and self.account is None and accounts_initialized():
            raise JobError("authentication required", 401)
        self._send(200, {"ok": True, "service": SERVICE, "families": list(FAMILIES),
                         "session": self._session(),
                         "pid": os.getpid(),
                         "uptime_seconds": int(time.monotonic() - self.server.started),
                         "boot": events.boot()})

    def _session(self) -> dict:
        return {"kind": getattr(self.server, "session_kind", "loopback"),
                "account": self.account,
                "accounts_initialized": accounts_initialized()}

    def _read_json(self, limit: int = _JSON_LIMIT) -> dict:
        raw = self._read_limited(limit)
        if not raw:
            return {}
        if self._family == "rp":
            try:
                # Same serde reader as CA bodies: NaN/Infinity, overflow, lone
                # surrogates and nesting past 127 are refused.
                value = serde_loads(raw.decode("utf-8"))
            # ValueError also covers an integer past Python's digit limit.
            except (ValueError, RecursionError) as exc:
                raise JobError("body must be JSON") from exc
            if not isinstance(value, dict):
                raise JobError("body must be a JSON object")
            return value
        try:
            # Read as serde_json reads a Tauri invoke payload: no NaN/Infinity, finite numbers,
            # no lone surrogates, at most 127 levels of nesting.
            value = serde_loads(raw.decode("utf-8"))
        # ValueError also covers an integer past Python's digit limit and invalid UTF-8.
        except (ValueError, RecursionError) as exc:
            raise JobError(f"request body is not valid JSON: {_json_reason(exc)}") from exc
        if not isinstance(value, dict):
            raise JobError("body must be a JSON object")
        return value

    def _read_bytes(self) -> bytes:
        return self._read_limited(_IMAGE_LIMIT)

    def _read_limited(self, limit: int) -> bytes:
        try:
            length = int(self.headers.get("Content-Length", "0") or 0)
        except ValueError as exc:
            raise JobError("bad content length") from exc
        if length < 0 or length > limit:
            raise JobError("body is too large", 413)
        return self.rfile.read(length) if length else b""

    def _cors(self) -> None:
        if getattr(self.server, "catalog_session", None) is not None:
            return
        origin = self.headers.get("Origin", "")
        path = urlparse(self.path).path
        # Only origins the overseer listed (allowed_origins) may read responses; never a wildcard.
        # The web-clipper extension is not a web page: echo its chrome-/moz-extension origin
        # on POST /ca/clipper/clip only.
        granted = origin.strip().lower() in getattr(self.server, "allowed_origins", ())
        if not granted and clipper_cors_origin(path, origin):
            granted = True
        if granted:
            self.send_header("Access-Control-Allow-Origin", origin)
            self.send_header("Access-Control-Allow-Headers", _CORS_HEADERS[self._family])
            self.send_header("Access-Control-Allow-Methods", "GET, POST, PUT, PATCH, DELETE, OPTIONS")
            self.send_header("Vary", "Origin")

    def _access_log_outcome(self, action: str, status: int) -> None:
        """CA's log lines for a privileged call's outcome (see ``GET_LOG_INTERVAL``)."""
        key = getattr(self, "_throttle_key", None)
        success = 200 <= status <= 299
        if getattr(self, "_attempt_held", False):
            if not success:  # the pair is written after all
                access_log(self.account["name"], action, "attempt")
                access_log(self.account["name"], action, str(status))
        else:
            access_log(self.account["name"], action, str(status))
            if key is not None and success:
                _logged_success(self.server, key)

    def _send(self, status: int, body: bytes | dict, content_type: str = "application/json; charset=utf-8") -> None:
        if getattr(self, "privileged_action", None) and self.account:
            action = self.privileged_action
            self.privileged_action = None
            if self._family == "rp":
                audit(self.account["name"], action, str(status))
            else:
                self._access_log_outcome(action, status)
        if status >= 400 and self._private_provenance():
            reason, _ = self.responses.get(status, ("Private request failed", ""))
            body, content_type = {"error": reason}, "application/json; charset=utf-8"
        elif status == 500 and self._family == "rp" and self.path.split("?")[0] != "/health" \
                and not routes.host_is_rogue_play():
            # A Rogue Play module that failed on a host without Rogue Play's files: say so (a 500
            # reads as a bug in this server). The original text goes to stderr.
            print(f"rogue play route {self.path.split('?')[0]}: {body!r}", file=sys.stderr)
            status, body = 503, {"error": _NOT_ROGUE_PLAY}
        data = body if isinstance(body, bytes) else json.dumps(_sanitize_json(body), allow_nan=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        if status == 405 and getattr(self, "_allow", None):
            self.send_header("Allow", self._allow)
        self._cors()
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(data)


# Sibling imports come last so the modules can import each other in any order.
from .security import (
    _SAFE_METHODS,
    _host_allowed,
    _same_origin_write,
    _sanitize_json,
)

# Rogue Play's name for the handler class (its tests and ``DashboardHTTPServer`` use it).
ArtLabHandler = ControlHandler
