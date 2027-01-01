"""CozoDB session for the knowledge worker: open, migrate, run/query.

pycozo lives here. The control server never imports this module.
"""

from __future__ import annotations

import threading
import time
from typing import Any

from src.knowledge.migrations import (
    CREATE_LEDGER,
    MIGRATIONS,
    latest_version,
    load_script,
    statements,
)
from src.shared.errors import JobError

try:
    from pycozo.client import Client, QueryException
except ImportError as exc:  # pragma: no cover - worker start fails with a 503
    Client = None  # type: ignore[misc, assignment]
    QueryException = Exception  # type: ignore[misc, assignment]
    _IMPORT_ERROR = exc
else:
    _IMPORT_ERROR = None

LEDGER = "schema_migration"
HYPEREDGE_TYPE = "HYPEREDGE_MEMBER"
HYPEREDGE_NODE = "hyperedge"
V1_EDGE_TYPES = (
    "CONCERNS",
    "related",
    "MIGHT_UNBLOCK",
    "PURSUES",
    "DEPENDS_ON",
    "CONTAINS",
    HYPEREDGE_TYPE,
)


def require_cozo() -> None:
    if Client is None:
        raise JobError(f"CozoDB bindings unavailable: {_IMPORT_ERROR}", 503)


def as_rows(result: object) -> list[list[Any]]:
    if isinstance(result, dict):
        rows = result.get("rows")
        return list(rows) if isinstance(rows, list) else []
    rows = getattr(result, "values", None)
    if callable(rows):
        return [list(row) for row in rows()]
    return []


def as_headers(result: object) -> list[str]:
    if isinstance(result, dict):
        headers = result.get("headers")
        return list(headers) if isinstance(headers, list) else []
    columns = getattr(result, "columns", None)
    return list(columns) if columns is not None else []


def row_dict(headers: list[str], row: list[Any]) -> dict[str, Any]:
    return {headers[i]: row[i] if i < len(row) else None for i in range(len(headers))}


def as_uuid(value: object) -> str:
    """Coerce a Cozo Uuid (or anything else) to a hyphenated string for JSON."""
    if value is None:
        return ""
    return str(value)


def as_str_list(value: object) -> list[str]:
    if isinstance(value, list):
        return [str(item) for item in value]
    return []


def as_float(value: object, default: float = 0.0) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return default
    return float(value)


class KnowledgeEngine:
    """One Cozo client plus a write lock. Apply migrations on open."""

    def __init__(self, client: Any, path: str) -> None:
        self.client = client
        self.path = path
        self._lock = threading.RLock()

    @classmethod
    def open(cls, path: str) -> KnowledgeEngine:
        require_cozo()
        try:
            if path == ":memory:":
                client = Client(engine="mem", path="", dataframe=False)
            else:
                client = Client(engine="sqlite", path=path, dataframe=False)
        except ImportError as exc:
            # The Python client imports the optional embedded engine lazily.
            raise JobError(f"CozoDB bindings unavailable: {exc}", 503) from exc
        engine = cls(client, path)
        engine.migrate()
        engine._ensure_hyperedge_type()
        return engine

    def close(self) -> None:
        closer = getattr(self.client, "close", None)
        if callable(closer):
            closer()

    def run(self, script: str, params: dict[str, Any] | None = None) -> dict:
        try:
            result = self.client.run(script, params or {})
        except QueryException as exc:
            raise JobError(f"cozo: {exc}", 500) from exc
        except Exception as exc:  # noqa: BLE001
            raise JobError(f"cozo: {type(exc).__name__}: {exc}", 500) from exc
        if isinstance(result, dict):
            return result
        return {"headers": as_headers(result), "rows": as_rows(result)}

    def query(self, script: str, params: dict[str, Any] | None = None) -> dict:
        return self.run(script, params)

    def rows(self, script: str, params: dict[str, Any] | None = None) -> list[dict[str, Any]]:
        result = self.query(script, params)
        headers = as_headers(result)
        return [
            row_dict(headers, row) if not isinstance(row, dict) else row for row in as_rows(result)
        ]

    def one(self, script: str, params: dict[str, Any] | None = None) -> dict[str, Any] | None:
        found = self.rows(script, params)
        return found[0] if found else None

    def write_lock(self) -> Any:
        return self._lock

    def relation_names(self) -> list[str]:
        names = []
        for row in as_rows(self.query("::relations")):
            name = row[0] if row else None
            if isinstance(name, str) and ":" not in name:
                names.append(name)
        names.sort()
        return names

    def ledger_exists(self) -> bool:
        for row in as_rows(self.query("::relations")):
            if row and row[0] == LEDGER:
                return True
        return False

    def applied_version(self) -> int:
        if not self.ledger_exists():
            return 0
        found = self.one(
            "?[max(version)] := *schema_migration{version, complete}, complete",
        )
        if not found:
            return 0
        value = next(iter(found.values()), 0)
        return int(value or 0)

    def completed_versions(self) -> set[int]:
        if not self.ledger_exists():
            return set()
        out: set[int] = set()
        for row in self.rows("?[version] := *schema_migration{version, complete}, complete"):
            out.add(int(row["version"]))
        return out

    def statements_done(self, version: int) -> int:
        found = self.one(
            "?[statements] := *schema_migration{version: $version, statements}",
            {"version": version},
        )
        if not found:
            return 0
        return int(found.get("statements") or 0)

    def record(self, version: int, name: str, count: int, complete: bool) -> None:
        self.run(
            "?[version, name, applied_at, statements, complete] <- "
            "[[$version, $name, $applied_at, $statements, $complete]] "
            ":put schema_migration { version => name, applied_at, statements, complete }",
            {
                "version": version,
                "name": name,
                "applied_at": time.time(),
                "statements": count,
                "complete": complete,
            },
        )

    def migrate(self) -> int:
        with self._lock:
            if not self.ledger_exists():
                self.run(CREATE_LEDGER)
            done = self.completed_versions()
            for version, name in MIGRATIONS:
                if version in done:
                    continue
                parts = statements(load_script(name))
                started = self.statements_done(version)
                for index, statement in enumerate(parts):
                    if index < started:
                        continue
                    try:
                        self.run(statement)
                    except JobError as exc:
                        self.record(version, name, index, False)
                        raise JobError(
                            f"migration {name} statement {index + 1}: {exc}",
                            500,
                        ) from exc
                    self.record(version, name, index + 1, False)
                self.record(version, name, len(parts), True)
            return self.applied_version()

    def _ensure_hyperedge_type(self) -> None:
        found = self.one(
            "?[n] := *edge_type{name: n}, n = $t",
            {"t": HYPEREDGE_TYPE},
        )
        if found:
            return
        self.run(
            "?[name, acyclic, single_parent, description] <- "
            "[[$t, false, false, 'Hyperedge hub -> member (star topology)']] "
            ":put edge_type { name => acyclic, single_parent, description }",
            {"t": HYPEREDGE_TYPE},
        )

    def now(self) -> float:
        return time.time()

    def status(self) -> dict[str, Any]:
        return {
            "engine": "cozo",
            "path": self.path,
            "applied_version": self.applied_version(),
            "latest_version": latest_version(),
            "relations": self.relation_names(),
        }


_ENGINES: dict[str, KnowledgeEngine] = {}
_ENGINES_LOCK = threading.Lock()


def engine_for(path: str) -> KnowledgeEngine:
    with _ENGINES_LOCK:
        found = _ENGINES.get(path)
        if found is None:
            found = KnowledgeEngine.open(path)
            _ENGINES[path] = found
        return found
