"""Load named SQL queries from sibling ``sql/*.sql`` files.

Each ``.sql`` file contains one or more sections headed by::

    -- name: <query_id>
    SELECT ...;

Queries are parsed once per file and cached via :func:`functools.lru_cache`.
"""

from __future__ import annotations

from functools import lru_cache
from pathlib import Path

_DEFAULT_SQL_DIR = Path(__file__).resolve().parent / "sql"
_NAME_PREFIX = "-- name:"


@lru_cache(maxsize=64)
def load_sql_file(path: Path) -> dict[str, str]:
    """Parse ``-- name: <id>`` sections from *path* into a mapping."""
    queries: dict[str, str] = {}
    current_name: str | None = None
    lines: list[str] = []

    def _flush() -> None:
        if current_name is None:
            return
        body = "\n".join(lines).strip()
        if not body:
            raise ValueError(f"Empty SQL section {current_name!r} in {path}")
        if current_name in queries:
            raise ValueError(f"Duplicate SQL section {current_name!r} in {path}")
        queries[current_name] = body

    for raw_line in path.read_text(encoding="utf-8").splitlines():
        stripped = raw_line.strip()
        if stripped.startswith(_NAME_PREFIX):
            _flush()
            current_name = stripped[len(_NAME_PREFIX) :].strip()
            if not current_name:
                raise ValueError(f"Missing SQL section name in {path}")
            lines = []
        elif current_name is not None:
            lines.append(raw_line)

    _flush()
    return queries


def load_sql(module_name: str, sql_dir: Path | None = None) -> dict[str, str]:
    """Load all named queries for *module_name* from ``<sql_dir>/<module_name>.sql``."""
    base = _DEFAULT_SQL_DIR if sql_dir is None else sql_dir
    return load_sql_file((base / f"{module_name}.sql").resolve())


def sql(module_name: str, query_id: str, sql_dir: Path | None = None) -> str:
    """Return a single named SQL query for *module_name*."""
    queries = load_sql(module_name, sql_dir=sql_dir)
    try:
        return queries[query_id]
    except KeyError as exc:
        raise KeyError(
            f"Unknown SQL query {query_id!r} in {module_name}.sql"
        ) from exc
