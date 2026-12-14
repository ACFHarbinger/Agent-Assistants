"""Private catalog session on an explicitly configured loopback server."""

from __future__ import annotations

import math
import secrets
import threading
import time
from collections.abc import Callable
from typing import Any

from src.server.security import is_loopback
from src.shared.errors import JobError


class CatalogSession:
    """One desktop lease at a time, with an injected host catalog."""

    def __init__(self, token: str, catalog_factory: Callable[..., Any], mode: str, *, lifetime: int = 300):
        self.mode = mode
        self.lifetime = lifetime
        self._authorization = f"Bearer {token}"
        self._catalog_factory = catalog_factory
        self._changed = threading.Condition()
        self._catalog = None
        self._lease = ""
        self._expires = 0.0
        self._timer: threading.Timer | None = None
        self._watching = ""
        self._closed = False

    @classmethod
    def configured(cls, host: str, *, catalog_factory=None, catalog_token=None,
                   catalog_mode: str = "synthetic") -> CatalogSession | None:
        if catalog_factory is None and catalog_token is None:
            return None
        if not (is_loopback(host) and callable(catalog_factory) and catalog_token
                and catalog_token.isascii() and catalog_mode in {"synthetic", "personal"}):
            raise ValueError("invalid private catalog server configuration")
        return cls(catalog_token, catalog_factory, catalog_mode)

    def authorized(self, value: str) -> bool:
        return value.isascii() and secrets.compare_digest(self._authorization, value)

    def prepare_hybrid(self) -> None:
        with self._changed:
            if self.mode != "synthetic" or self._closed or self._catalog is not None:
                raise ValueError("hybrid prep requires an unused synthetic catalog")
            self._catalog = self._catalog_factory(hybrid=True)

    def close(self) -> None:
        with self._changed:
            self._closed = True
            self._relock()

    def _relock(self) -> None:
        if self._timer is not None:
            self._timer.cancel()
            self._timer = None
        self._lease = ""
        self._expires = 0.0
        self._changed.notify_all()
        if self._closed or self.mode == "personal":
            catalog, self._catalog = self._catalog, None
            if catalog is not None:
                catalog.close()

    def _require_lease(self, lease: str) -> float:
        remaining = self._expires - time.monotonic()
        if self._lease and remaining <= 0:
            self._relock()
        if not self._lease or not lease.isascii() or not secrets.compare_digest(self._lease, lease):
            raise JobError("catalog locked", 423)
        return remaining

    def _unlock(self) -> dict:
        if self._lease and self._expires <= time.monotonic():
            self._relock()
        if self._catalog is None:
            try:
                self._catalog = self._catalog_factory()
            except (ImportError, OSError, RuntimeError, ValueError) as exc:
                raise JobError("catalog unavailable", 503) from exc
        self._lease = secrets.token_urlsafe(32)
        self._expires = time.monotonic() + self.lifetime
        if self.mode == "personal":
            if self._timer is not None:
                self._timer.cancel()
            self._timer = threading.Timer(self.lifetime, self._expire, (self._lease,))
            self._timer.daemon = True
            self._timer.start()
        self._changed.notify_all()
        return {"mode": self.mode, "lease": self._lease, "expires_in": self.lifetime}

    def _expire(self, lease: str) -> None:
        with self._changed:
            if lease == self._lease:
                self._relock()

    def _watch(self, lease: str) -> None:
        if self._watching == lease:
            raise JobError("watch already active", 409)
        self._watching = lease
        try:
            while True:
                self._changed.wait(self._require_lease(lease))
        finally:
            if self._watching == lease:
                self._watching = ""

    def call(self, operation: str, body: dict, lease: str) -> dict | bytes:
        with self._changed:
            if self._closed:
                raise JobError("catalog unavailable", 503)
            if operation == "unlock":
                return self._unlock()
            remaining = self._require_lease(lease)
            if operation == "status":
                return {"locked": False, "expires_in": math.ceil(remaining)}
            if operation == "lock":
                self._relock()
                return {"locked": True}
            if operation == "watch":
                self._watch(lease)
            if operation == "preview":
                if set(body) != {"ref_id"} or not isinstance(body["ref_id"], str):
                    raise JobError("invalid preview request", 400)
                return self._catalog.preview(body["ref_id"])
            if operation == "query":
                return self._catalog.request(body)
            raise JobError("unknown catalog request", 404)


def handle(handler, method: str, path: str, query: str) -> None:
    session = getattr(handler.server, "catalog_session", None)
    if session is None or not is_loopback(handler.client_address[0]):
        raise JobError("catalog disabled", 404)
    if not session.authorized(handler.headers.get("Authorization", "")):
        raise JobError("catalog session required", 401)
    operation = path.removeprefix("/private/provenance/")
    if operation not in {"unlock", "lock", "query", "status", "watch", "preview"}:
        raise JobError("not found", 404)
    if method != "POST":
        handler._allow = "POST"
        raise JobError("method not allowed", 405)
    if query:
        raise JobError("invalid query", 400)
    body = handler._read_json(65536)
    if operation in {"unlock", "lock", "status", "watch"} and body:
        raise JobError("unexpected body fields", 400)
    try:
        lease = handler.headers.get("X-Catalog-Lease", "")
        result = session.call(operation, body, lease)
    except ImportError as exc:
        raise JobError("catalog unavailable", 503) from exc
    except KeyError as exc:
        raise JobError("not found", 404) from exc
    except (TypeError, ValueError, RecursionError) as exc:
        raise JobError("invalid request", 400) from exc
    if isinstance(result, bytes):
        content_type = "image/jpeg" if result.startswith(b"\xff\xd8") else "image/png"
        handler._send(200, result, content_type)
    else:
        handler._send(200, result)
