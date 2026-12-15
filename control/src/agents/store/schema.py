"""The hub.db schema, copied verbatim from the Rust store (``SCHEMA_VERSION = 3``).

SQLite keeps each ``CREATE`` statement's text in ``sqlite_master.sql`` exactly as written
(and appends a column there on ``ALTER TABLE ... ADD COLUMN``), so the SQL in
``sql/schema.sql`` keeps the Rust source's whitespace and runs in the Rust order. Do not
reformat it: ``test_store_schema`` compares ``sqlite_master`` with
``fixtures/golden/schema/tables.json``.

Not here: ``memory_vectors`` (vec0). See ``add_memory_vectors``.
"""

from __future__ import annotations

import sqlite3

from src.agents.store._sql import load_sql

SCHEMA_VERSION = 3

_SQL = load_sql("schema")


def _lines(section: str) -> tuple[str, ...]:
    return tuple(line for line in _SQL[section].splitlines() if line.strip())


MAIN = _SQL["main"]
BOARD = _SQL["board"]
BRANCH_LINKS = _SQL["branch_links"]
WORKSPACES = _SQL["workspaces"]
BUS_ENTRIES = _SQL["bus_entries"]
SCHEDULE = _SQL["schedule"]
SCHEDULE_ALTERS = _lines("schedule_alters")
GUARDRAILS = _SQL["guardrails"]
ALTERS = _lines("alters")
CUSTOM_NAME_FIX = _SQL["custom_name_fix"]
SPEND_KEYS = _SQL["spend_keys"]

# Everything vec0 owns. A hub.db created here lacks these until the memory worker runs
# ``add_memory_vectors``; ``sqlite_sequence`` exists only because two vec0 shadow tables
# use AUTOINCREMENT.
VEC0_TABLES = frozenset(
    {
        "memory_vectors",
        "memory_vectors_auxiliary",
        "memory_vectors_chunks",
        "memory_vectors_info",
        "memory_vectors_rowids",
        "memory_vectors_vector_chunks00",
        "sqlite_sequence",
    }
)

# The Rust statement, kept for the memory worker. Stdlib sqlite3 cannot run it.
MEMORY_VECTORS = _SQL["memory_vectors"]


def _soft(conn: sqlite3.Connection, sql: str) -> None:
    """Run one soft-migration statement; Rust ignores its error (e.g. a duplicate column)."""
    try:
        conn.execute(sql)
    except sqlite3.DatabaseError:
        pass


def create_tables(conn: sqlite3.Connection) -> None:
    """Every CREATE and soft ALTER of ``HubStore::migrate``, in Rust order, minus vec0."""
    conn.executescript(MAIN)
    conn.executescript(BOARD)
    conn.executescript(BRANCH_LINKS)
    conn.executescript(WORKSPACES)
    conn.executescript(BUS_ENTRIES)
    conn.executescript(SCHEDULE)
    for sql in SCHEDULE_ALTERS:
        _soft(conn, sql)
    conn.executescript(GUARDRAILS)
    for sql in ALTERS:
        _soft(conn, sql)
    _soft(conn, CUSTOM_NAME_FIX)
    conn.executescript(SPEND_KEYS)


def has_memory_vectors(conn: sqlite3.Connection) -> bool:
    row = conn.execute(_SQL["has_memory_vectors"]).fetchone()
    return bool(row and row[0] and "VIRTUAL TABLE" in row[0])


def add_memory_vectors(conn: sqlite3.Connection) -> None:
    """Create ``memory_vectors`` as Rust does. For the memory worker (lane P5) only.

    ``conn`` must have sqlite-vec loaded; stdlib sqlite3 cannot create a vec0 table, so a
    hub.db created by CA control has no ``memory_vectors`` until the worker calls this.
    Like Rust, it replaces a ``memory_vectors`` that is not a virtual table. The worker
    then owns ``meta.embedding_model`` too: it re-embeds every memory and writes the model
    name, as ``HubStore::migrate`` does when the marker is missing. CA control never
    writes that marker, so Rust opening a Python-created hub.db rebuilds the vectors.
    """
    if not has_memory_vectors(conn):
        conn.executescript(MEMORY_VECTORS)
