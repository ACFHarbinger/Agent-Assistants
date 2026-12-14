"""Loopback-only dashboard pilot. Its only data source is the host's synthetic fixture."""

from __future__ import annotations

import hashlib
import math
import os
import secrets
import threading
import time
from collections.abc import Callable
from typing import Any

from src.server.accounts import audit, authenticate, require_role
from src.server.security import is_loopback
from src.shared.errors import JobError


class SyntheticCatalogSession:
    """One operator grant per server, with domain edits retained until server exit.

    The host fixture is injected (``catalog_factory`` / ``receipt``). Hybrid prep
    calls the factory with ``hybrid=True``. Control never imports the pipeline
    package; a missing fixture is ImportError → 503.
    """

    def __init__(self, receipt_account: str | None, *, lifetime: int = 300,
                 catalog_factory: Callable[..., Any] | None = None,
                 receipt: Callable[[str], dict] | None = None):
        self.receipt_account = receipt_account
        self.lifetime = lifetime
        self._catalog_factory = catalog_factory
        self._receipt = receipt
        self._changed = threading.Condition()
        self._catalog = None
        self._lease = ""
        self._credential = b""
        self._expires = 0.0
        self._watching = ""
        self._closed = False

    @classmethod
    def configured(cls, host: str, *, catalog_factory: Callable[..., Any] | None = None,
                   receipt: Callable[[str], dict] | None = None) -> SyntheticCatalogSession | None:
        if os.environ.get("RP_SYNTHETIC_CATALOG") == "1" and is_loopback(host):
            return cls(os.environ.get("RP_SYNTHETIC_RECEIPT_ACCOUNT") or None,
                       catalog_factory=catalog_factory, receipt=receipt)
        return None

    def prepare_hybrid(self) -> None:
        """Only the disposable launcher can opt in, before serving any requests."""
        if self._catalog_factory is None:
            raise ImportError("synthetic host unavailable")
        with self._changed:
            if self._closed or self._catalog is not None:
                raise ValueError("catalog already started or closed")
            self._catalog = self._catalog_factory(hybrid=True)

    def close(self) -> None:
        with self._changed:
            self._closed = True
            self._relock()
            if self._catalog is not None:
                self._catalog.close()
                self._catalog = None

    def _relock(self) -> None:
        self._lease = ""
        self._credential = b""
        self._expires = 0.0
        self._changed.notify_all()

    def _require_lease(self, lease: str, credential: bytes) -> float:
        remaining = self._expires - time.monotonic()
        if self._lease and remaining <= 0:
            self._relock()
        if (not self._lease or not lease.isascii()
                or not secrets.compare_digest(self._lease, lease)
                or not secrets.compare_digest(self._credential, credential)):
            raise JobError("catalog locked", 423)
        return remaining

    def _unlock(self, credential: bytes) -> dict:
        if self._catalog is None:
            if self._catalog_factory is None:
                raise ImportError("synthetic host unavailable")
            self._catalog = self._catalog_factory()
        self._credential = credential
        self._lease = secrets.token_urlsafe(32)
        self._expires = time.monotonic() + self.lifetime
        self._changed.notify_all()
        return {"mode": "synthetic", "lease": self._lease, "expires_in": self.lifetime}

    def _watch(self, lease: str, credential: bytes, authorization: str) -> None:
        # A single outstanding read completes on revocation. No periodic fetches of private rows.
        if self._watching == lease:
            raise JobError("watch already active", 409)
        self._watching = lease
        try:
            while True:
                remaining = self._require_lease(lease, credential)
                if self._changed.wait(min(remaining, 1.0)):
                    continue
                self._require_lease(lease, credential)
                # A rotated/disabled account should clear an idle screen too. Only the
                # server checks its local credentials; the client holds one revocation call.
                try:
                    require_role(authenticate(authorization))
                except Exception:  # noqa: BLE001 -- unreadable or damaged account rows revoke the grant
                    self._relock()
        finally:
            if self._watching == lease:
                self._watching = ""

    def call(self, operation: str, body: dict, lease: str, authorization: str) -> dict | bytes:
        credential = hashlib.sha256(authorization.encode("ascii")).digest()
        with self._changed:
            if self._closed:
                raise JobError("pilot unavailable", 503)
            if operation == "unlock":
                return self._unlock(credential)
            remaining = self._require_lease(lease, credential)
            if operation == "status":
                return {"locked": False, "expires_in": math.ceil(remaining)}
            if operation == "lock":
                self._relock()
                return {"locked": True}
            if operation == "watch":
                self._watch(lease, credential, authorization)
            if operation == "preview":
                if set(body) != {"ref_id"} or not isinstance(body["ref_id"], str):
                    raise JobError("invalid preview request", 400)
                return self._catalog.preview(body["ref_id"])
            if operation == "query":
                return self._catalog.request(body)
            raise JobError("unknown catalog request", 404)

    def receipt(self, account: dict, body: dict) -> dict:
        if (account.get("role") != "overseer"
                and (account.get("role") != "partner" or account["name"] != self.receipt_account)):
            raise JobError("receipt access required", 403)
        if set(body) != {"asset_handle"} or not isinstance(body["asset_handle"], str):
            raise JobError("invalid receipt request", 400)
        # This reader does not open the catalog or accept evidence asserted by a caller.
        if self._receipt is None:
            raise ImportError("synthetic host unavailable")
        receipt = self._receipt(body["asset_handle"])
        fields = ("schema", "asset_handle", "evidence")
        if (receipt["schema"] != "receipt-v1" or receipt["asset_handle"] != body["asset_handle"]
                or receipt["evidence"] not in {"observed", "attested", "gap"}):
            raise RuntimeError("invalid fixture receipt")
        return {key: receipt[key] for key in fields}


def handle(handler, method: str, path: str, query: str) -> None:
    session = getattr(handler.server, "synthetic_catalog", None)
    if session is None or not is_loopback(handler.client_address[0]):
        raise JobError("catalog disabled", 404)
    authorization = handler.headers.get("Authorization", "")
    if not authorization:
        # authenticate() deliberately gives implicit local overseer on a fresh public dashboard.
        # This panel requires an actual configured bearer even when the web server is local.
        raise JobError("named account required", 401)
    operation = path.removeprefix("/private/provenance/")
    if operation not in {"unlock", "lock", "query", "status", "watch", "preview", "receipt"}:
        raise JobError("not found", 404)
    if method != "POST":
        handler._allow = "POST"
        raise JobError("method not allowed", 405)
    if query:
        raise JobError("invalid query", 400)
    if operation != "receipt":
        require_role(handler.account)
        if operation in {"unlock", "query", "lock"}:
            handler.privileged_action = "POST /private/provenance"
            audit(handler.account["name"], handler.privileged_action, "attempt")
    body = handler._read_json(65536)
    if operation in {"unlock", "lock", "status", "watch"} and body:
        raise JobError("unexpected body fields", 400)
    try:
        if operation == "receipt":
            result = session.receipt(handler.account, body)
        else:
            lease = handler.headers.get("X-Catalog-Lease", "")
            result = session.call(operation, body, lease, authorization)
    except ImportError as exc:
        raise JobError("synthetic host unavailable", 503) from exc
    except KeyError as exc:
        raise JobError("not found", 404) from exc
    except (TypeError, ValueError, RecursionError) as exc:
        raise JobError("invalid request", 400) from exc
    if isinstance(result, bytes):
        handler._send(200, result, "image/png")
    else:
        handler._send(200, result)
