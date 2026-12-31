"""Read-only HTTP handlers for local CLI agent traces (AGENT-TELEMETRY-V1).

Queries ``$ROGUE_PLAY_DATA/telemetry/agent_traces.db`` strictly in SQLite read-only
URI mode (``?mode=ro`` + ``PRAGMA query_only = ON``). Never creates, mutates, or
touches the database or any CLI log directory. When the database file or schema
tables do not exist yet, every route returns a clean 200 JSON payload with
``db_exists: false`` (or ``schema_ready: false``) and empty collections.
"""

from __future__ import annotations

import json
import sqlite3
from collections import defaultdict
from contextlib import contextmanager
from pathlib import Path
from typing import Any, Iterator
from urllib.parse import quote, unquote

from src.dashboard.telemetry.agent_traces_artifacts import (
    _allowed_roots,
    artifact_image,
    derive_status_pill,
    extract_event_artifacts,
)
from src.shared.errors import JobError
from src.shared.paths import data_root

_VALID_SEVERITIES = frozenset({"", "ALL", "HIGH", "MEDIUM", "LOW", "CLEAN"})
_SEVERITY_RANK = {"CLEAN": 0, "LOW": 1, "MEDIUM": 2, "HIGH": 3}
_KNOWN_RULES = (
    "SCOPE_BREACH",
    "SILENT_DROP",
    "CLAIM_DIFF_MISMATCH",
    "RETRY_LOOP",
    "REFUSAL_OR_SKIP",
    "PROVIDER_REJECTION",
)
_EMPTY_DB_NOTICE = (
    "No agent_traces.db found yet under data root (telemetry/agent_traces.db). "
    "Run 'just telemetry ingest' to populate local CLI traces."
)


def db_path() -> Path:
    """Resolve ``<data_root>/telemetry/agent_traces.db`` without creating directories."""
    return data_root() / "telemetry" / "agent_traces.db"


def _first(query: dict[str, list[str]], key: str, default: str = "") -> str:
    values = query.get(key)
    if not values:
        return default
    return str(values[0]).strip()


def _parse_int(query: dict[str, list[str]], key: str, *, default: int, lo: int, hi: int) -> int:
    raw = _first(query, key, "")
    if not raw:
        return default
    try:
        value = int(raw)
    except ValueError as exc:
        raise JobError(f"{key} must be an integer", 400) from exc
    if value < lo or value > hi:
        raise JobError(f"{key} must be between {lo} and {hi}", 400)
    return value


def _parse_severity(query: dict[str, list[str]]) -> str:
    raw = _first(query, "severity", "").upper()
    if raw not in _VALID_SEVERITIES:
        raise JobError(
            "severity must be one of HIGH, MEDIUM, LOW, CLEAN, or ALL",
            400,
        )
    return "" if raw == "ALL" else raw


def _redact_home(value: Any) -> str:
    if value is None:
        return ""
    text = str(value)
    home = str(Path.home())
    if home and text.startswith(home):
        return "~" + text[len(home):]
    return text


def _safe_int(value: Any) -> int:
    if value is None or isinstance(value, bool):
        return 0
    try:
        return int(value)
    except (TypeError, ValueError):
        return 0


def _norm_severity(value: Any) -> str:
    text = str(value or "").strip().upper()
    return text if text in ("HIGH", "MEDIUM", "LOW") else "LOW"


def _max_severity(severities: list[str] | set[str]) -> str:
    best = "CLEAN"
    best_rank = 0
    for sev in severities:
        up = str(sev or "").strip().upper()
        rank = _SEVERITY_RANK.get(up, 0)
        if rank > best_rank:
            best = up
            best_rank = rank
    return best


def _parse_evidence(raw: Any) -> Any:
    if raw is None or raw == "":
        return {}
    if isinstance(raw, (dict, list)):
        return raw
    text = str(raw)
    try:
        return json.loads(text)
    except ValueError:
        return {"raw": text}


@contextmanager
def _connect_ro() -> Iterator[tuple[sqlite3.Connection | None, bool, str]]:
    """Yield ``(conn, db_exists, notice)`` in strict SQLite read-only mode."""
    path = db_path()
    if not path.is_file():
        yield None, False, _EMPTY_DB_NOTICE
        return
    uri = f"file:{quote(str(path.resolve()), safe='/')}?mode=ro"
    conn: sqlite3.Connection | None = None
    try:
        conn = sqlite3.connect(uri, uri=True, timeout=2.0, check_same_thread=False)
        conn.row_factory = sqlite3.Row
        conn.execute("PRAGMA query_only = ON;")
    except sqlite3.Error as exc:
        if conn is not None:
            conn.close()
        yield None, True, f"Unable to open agent_traces.db read-only: {exc}"
        return
    try:
        yield conn, True, ""
    finally:
        conn.close()


def _existing_tables(conn: sqlite3.Connection) -> set[str]:
    rows = conn.execute("SELECT name FROM sqlite_master WHERE type='table'").fetchall()
    return {str(r["name"]) for r in rows}


def _table_columns(conn: sqlite3.Connection, table: str) -> set[str]:
    rows = conn.execute(f"PRAGMA table_info({table})").fetchall()
    return {str(r["name"]) for r in rows}


def _col_expr(cols: set[str], alias: str, name: str, default_sql: str = "''") -> str:
    if name in cols:
        return f"{alias}.{name}"
    return f"{default_sql} AS {name}"


def _session_where(
    cols: set[str],
    *,
    agent: str = "",
    worktree: str = "",
    branch: str = "",
    since: str = "",
) -> tuple[str, list[Any]]:
    clauses: list[str] = []
    params: list[Any] = []
    if agent and "agent" in cols:
        clauses.append("LOWER(COALESCE(s.agent, '')) = LOWER(?)")
        params.append(agent)
    if worktree and "worktree" in cols:
        clauses.append("INSTR(LOWER(COALESCE(s.worktree, '')), LOWER(?)) > 0")
        params.append(worktree)
    if branch and "branch" in cols:
        clauses.append("INSTR(LOWER(COALESCE(s.branch, '')), LOWER(?)) > 0")
        params.append(branch)
    if since and "started_at" in cols:
        clauses.append("COALESCE(s.started_at, '') >= ?")
        params.append(since)
    return (" WHERE " + " AND ".join(clauses)) if clauses else "", params


def _load_session_stats(
    conn: sqlite3.Connection,
    tables: set[str],
    session_ids: list[str],
    worktrees_by_sid: dict[str, str] | None = None,
) -> tuple[dict[str, tuple[int, int]], dict[str, dict[str, int]], dict[str, dict[str, Any]]]:
    """Return (event_counts_by_sid, flag_counts_by_sid, summary_meta_by_sid)."""
    ev_stats: dict[str, tuple[int, int]] = {}
    flag_stats: dict[str, dict[str, int]] = {}
    meta_by_sid: dict[str, dict[str, Any]] = {}
    if not session_ids:
        return ev_stats, flag_stats, meta_by_sid

    placeholders = ",".join("?" for _ in session_ids)
    roots = _allowed_roots()
    if "events" in tables:
        ecols = _table_columns(conn, "events")
        if "session_id" in ecols:
            eselect = ", ".join([
                _col_expr(ecols, "e", "event_id"),
                _col_expr(ecols, "e", "session_id"),
                _col_expr(ecols, "e", "seq", "0"),
                _col_expr(ecols, "e", "ts"),
                _col_expr(ecols, "e", "kind"),
                _col_expr(ecols, "e", "target_path"),
                _col_expr(ecols, "e", "command"),
                _col_expr(ecols, "e", "exit_code", "NULL"),
                _col_expr(ecols, "e", "summary"),
                _col_expr(ecols, "e", "raw_ref"),
                _col_expr(ecols, "e", "artifacts_json", "''"),
            ])
            sql = (
                f"SELECT {eselect} FROM events e "
                f"WHERE e.session_id IN ({placeholders}) "
                "ORDER BY COALESCE(e.seq, 0) ASC, e.event_id ASC"
            )
            for row in conn.execute(sql, session_ids).fetchall():
                sid = str(row["session_id"])
                cnt, errs = ev_stats.get(sid, (0, 0))
                kind = str(row["kind"] or "")
                raw_exit = row["exit_code"]
                exit_code = None if raw_exit is None else _safe_int(raw_exit)
                is_err = kind.lower() == "error" or (exit_code is not None and exit_code != 0)
                ev_stats[sid] = (cnt + 1, errs + (1 if is_err else 0))

                meta = meta_by_sid.setdefault(
                    sid,
                    {
                        "kinds": [],
                        "commands": [],
                        "targets": [],
                        "shell_total": 0,
                        "shell_ok": 0,
                        "trailing_error": False,
                        "artifact_count": 0,
                        "latest_artifact": "",
                        "latest_output": "",
                        "last_event_at": None,
                    },
                )
                meta["kinds"].append(kind)
                event_ts = str(row["ts"] or "")
                if event_ts and (meta["last_event_at"] is None or event_ts > meta["last_event_at"]):
                    meta["last_event_at"] = event_ts
                cmd = str(row["command"] or "")
                tpath = _redact_home(row["target_path"])
                if cmd:
                    meta["commands"].append(cmd)
                if tpath:
                    meta["targets"].append(tpath)
                    if kind.lower() in ("file_touch", "git_commit", "tool_call", "tool_result"):
                        meta["latest_output"] = tpath
                if kind.lower() == "shell":
                    meta["shell_total"] += 1
                    if exit_code == 0:
                        meta["shell_ok"] += 1
                meta["trailing_error"] = is_err

                wt = (worktrees_by_sid or {}).get(sid, "")
                arts = extract_event_artifacts(
                    event_id=str(row["event_id"] or ""),
                    seq=_safe_int(row["seq"]),
                    kind=kind,
                    target_path=str(row["target_path"] or ""),
                    command=cmd,
                    summary=str(row["summary"] or ""),
                    raw_ref=str(row["raw_ref"] or ""),
                    exit_code=exit_code,
                    flags=[],
                    worktree=wt,
                    explicit_artifacts_raw=row["artifacts_json"],
                    allowed_roots=roots,
                )
                if arts:
                    meta["artifact_count"] += len(arts)
                    meta["latest_artifact"] = arts[-1]["display_path"]
                    meta["latest_output"] = arts[-1]["display_path"]

    if "flags" in tables:
        fcols = _table_columns(conn, "flags")
        if "session_id" in fcols:
            sev_expr = "UPPER(COALESCE(severity, 'LOW'))" if "severity" in fcols else "'LOW'"
            res_filter = "AND COALESCE(resolved, 0) = 0" if "resolved" in fcols else ""
            sql = (
                f"SELECT session_id, {sev_expr} AS sev, COUNT(*) AS cnt "
                f"FROM flags WHERE session_id IN ({placeholders}) {res_filter} "
                f"GROUP BY session_id, sev"
            )
            for row in conn.execute(sql, session_ids).fetchall():
                sid = str(row["session_id"])
                bucket = flag_stats.setdefault(sid, {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0})
                sev = _norm_severity(row["sev"])
                cnt = _safe_int(row["cnt"])
                bucket[sev] += cnt
                bucket["total"] += cnt

    return ev_stats, flag_stats, meta_by_sid


def _row_value(row: sqlite3.Row, key: str) -> Any:
    """Row value, or None when the column is absent (older database schemas)."""
    return row[key] if key in row.keys() else None


def _row_int_or_none(row: sqlite3.Row, key: str) -> int | None:
    value = _row_value(row, key)
    if value is None or isinstance(value, bool):
        return None
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


def _context_fill(row: sqlite3.Row, limits: dict[str, int] | None) -> float | None:
    """Last-turn input context over the model's recorded limit, clamped to [0, 1].

    None when the session has no captured context size, the model has no recorded
    limit, or the limit is not positive (null-when-unknown per the CLASSROOM task).
    """
    tokens = _row_int_or_none(row, "last_input_context_tokens")
    model = str(_row_value(row, "model") or "")
    limit = (limits or {}).get(model)
    if tokens is None or not limit or limit <= 0:
        return None
    return round(min(1.0, max(0.0, tokens / limit)), 4)


def _load_context_limits(conn: sqlite3.Connection, tables: set[str]) -> dict[str, int] | None:
    """Model -> context limit map, or None when the table is absent (older schemas)."""
    if "model_context_limits" not in tables:
        return None
    try:
        rows = conn.execute("SELECT model, context_limit FROM model_context_limits").fetchall()
    except sqlite3.Error:
        return None
    return {str(row["model"]): _safe_int(row["context_limit"]) for row in rows}


def _format_session_row(
    row: sqlite3.Row,
    ev_stats: dict[str, tuple[int, int]],
    flag_stats: dict[str, dict[str, int]],
    meta_by_sid: dict[str, dict[str, Any]] | None = None,
    limits: dict[str, int] | None = None,
) -> dict[str, Any]:
    sid = str(row["session_id"])
    inp = _safe_int(row["input_tokens"])
    out = _safe_int(row["output_tokens"])
    cache = _safe_int(row["cache_tokens"])
    ev_count, err_count = ev_stats.get(sid, (0, 0))
    fcounts = dict(flag_stats.get(sid, {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0}))
    meta = (meta_by_sid or {}).get(sid, {})
    max_sev = "CLEAN"
    if fcounts["HIGH"] > 0:
        max_sev = "HIGH"
    elif fcounts["MEDIUM"] > 0:
        max_sev = "MEDIUM"
    elif fcounts["LOW"] > 0:
        max_sev = "LOW"
    status_pill = derive_status_pill(
        status=str(row["status"] or ""),
        event_count=ev_count,
        error_count=err_count,
        high_flags=fcounts["HIGH"],
        medium_flags=fcounts["MEDIUM"],
        artifact_count=_safe_int(meta.get("artifact_count", 0)),
        kinds=list(meta.get("kinds", ())),
        commands=list(meta.get("commands", ())),
        targets=list(meta.get("targets", ())),
        shell_total=_safe_int(meta.get("shell_total", 0)),
        shell_ok=_safe_int(meta.get("shell_ok", 0)),
        trailing_error=bool(meta.get("trailing_error", False)),
    )
    return {
        "session_id": sid,
        "agent": str(row["agent"] or ""),
        "model": str(row["model"] or ""),
        "worktree": _redact_home(row["worktree"]),
        "branch": str(row["branch"] or ""),
        "started_at": str(row["started_at"] or ""),
        "ended_at": str(row["ended_at"] or ""),
        "status": str(row["status"] or ""),
        "input_tokens": inp,
        "output_tokens": out,
        "cache_tokens": cache,
        "total_tokens": inp + out + cache,
        "last_input_context_tokens": _row_int_or_none(row, "last_input_context_tokens"),
        "context_fill": _context_fill(row, limits),
        "last_event_at": meta.get("last_event_at") or None,
        "event_count": ev_count,
        "error_count": err_count,
        "flag_counts": fcounts,
        "max_severity": max_sev,
        "status_pill": status_pill,
        "artifact_count": _safe_int(meta.get("artifact_count", 0)),
        "latest_artifact": str(meta.get("latest_artifact") or ""),
        "latest_output": str(meta.get("latest_output") or ""),
        "source_path": _redact_home(row["source_path"]),
    }


def sessions(query: dict[str, list[str]]) -> dict[str, Any]:
    """``GET /api/telemetry/agent-traces/sessions``."""
    agent = _first(query, "agent")
    worktree = _first(query, "worktree")
    branch = _first(query, "branch")
    severity = _parse_severity(query)
    since = _first(query, "since")
    limit = _parse_int(query, "limit", default=100, lo=1, hi=500)
    offset = _parse_int(query, "offset", default=0, lo=0, hi=100_000)

    empty = {
        "db_exists": False,
        "schema_ready": False,
        "notice": _EMPTY_DB_NOTICE,
        "sessions": [],
        "total": 0,
        "limit": limit,
        "offset": offset,
        "agents": [],
    }
    with _connect_ro() as (conn, exists, notice):
        if conn is None:
            return {**empty, "db_exists": exists, "notice": notice or _EMPTY_DB_NOTICE}
        try:
            tables = _existing_tables(conn)
            if "sessions" not in tables:
                return {
                    **empty,
                    "db_exists": True,
                    "schema_ready": False,
                    "notice": "agent_traces.db exists but has no 'sessions' table yet.",
                }
            scols = _table_columns(conn, "sessions")
            known_agents: list[str] = []
            if "agent" in scols:
                known_agents = [
                    str(r["agent"])
                    for r in conn.execute(
                        "SELECT DISTINCT agent FROM sessions "
                        "WHERE COALESCE(agent, '') != '' ORDER BY agent ASC"
                    ).fetchall()
                ]
            select_cols = ", ".join([
                _col_expr(scols, "s", "session_id"),
                _col_expr(scols, "s", "agent"),
                _col_expr(scols, "s", "model"),
                _col_expr(scols, "s", "worktree"),
                _col_expr(scols, "s", "branch"),
                _col_expr(scols, "s", "started_at"),
                _col_expr(scols, "s", "ended_at"),
                _col_expr(scols, "s", "status"),
                _col_expr(scols, "s", "input_tokens", "0"),
                _col_expr(scols, "s", "output_tokens", "0"),
                _col_expr(scols, "s", "cache_tokens", "0"),
                _col_expr(scols, "s", "source_path"),
                _col_expr(scols, "s", "last_input_context_tokens", "NULL"),
            ])
            limits = _load_context_limits(conn, tables)
            where_sql, params = _session_where(
                scols, agent=agent, worktree=worktree, branch=branch, since=since
            )
            order_sql = " ORDER BY COALESCE(s.started_at, '') DESC, s.session_id DESC"
            rows = conn.execute(
                f"SELECT {select_cols} FROM sessions s{where_sql}{order_sql}",
                params,
            ).fetchall()
            all_ids = [str(r["session_id"]) for r in rows]
            wt_by_sid = {str(r["session_id"]): str(r["worktree"] or "") for r in rows}
            ev_stats, flag_stats, meta_by_sid = _load_session_stats(conn, tables, all_ids, wt_by_sid)
            formatted = [_format_session_row(r, ev_stats, flag_stats, meta_by_sid, limits) for r in rows]
            if severity:
                formatted = [item for item in formatted if item["max_severity"] == severity]
            total = len(formatted)
            page = formatted[offset : offset + limit]
            return {
                "db_exists": True,
                "schema_ready": True,
                "notice": "",
                "sessions": page,
                "total": total,
                "limit": limit,
                "offset": offset,
                "agents": known_agents,
            }
        except sqlite3.Error as exc:
            return {
                **empty,
                "db_exists": True,
                "schema_ready": False,
                "notice": f"SQLite read error: {exc}",
            }


def session_events(raw_session_id: str | None, query: dict[str, list[str]]) -> dict[str, Any]:
    """``GET /api/telemetry/agent-traces/sessions/<id>/events``."""
    session_id = unquote(str(raw_session_id or "")).strip()
    if not session_id:
        raise JobError("session_id is required", 400)
    kind_filter = _first(query, "kind").lower()
    limit = _parse_int(query, "limit", default=1000, lo=1, hi=5000)
    offset = _parse_int(query, "offset", default=0, lo=0, hi=100_000)

    empty = {
        "db_exists": False,
        "schema_ready": False,
        "found": False,
        "notice": _EMPTY_DB_NOTICE,
        "session_id": session_id,
        "session": None,
        "events": [],
        "flags": [],
        "artifacts": [],
        "total_events": 0,
        "limit": limit,
        "offset": offset,
    }
    with _connect_ro() as (conn, exists, notice):
        if conn is None:
            return {**empty, "db_exists": exists, "notice": notice or _EMPTY_DB_NOTICE}
        try:
            tables = _existing_tables(conn)
            if "sessions" not in tables:
                return {
                    **empty,
                    "db_exists": True,
                    "schema_ready": False,
                    "notice": "agent_traces.db exists but has no 'sessions' table yet.",
                }
            scols = _table_columns(conn, "sessions")
            select_cols = ", ".join([
                _col_expr(scols, "s", "session_id"),
                _col_expr(scols, "s", "agent"),
                _col_expr(scols, "s", "model"),
                _col_expr(scols, "s", "worktree"),
                _col_expr(scols, "s", "branch"),
                _col_expr(scols, "s", "started_at"),
                _col_expr(scols, "s", "ended_at"),
                _col_expr(scols, "s", "status"),
                _col_expr(scols, "s", "input_tokens", "0"),
                _col_expr(scols, "s", "output_tokens", "0"),
                _col_expr(scols, "s", "cache_tokens", "0"),
                _col_expr(scols, "s", "source_path"),
                _col_expr(scols, "s", "last_input_context_tokens", "NULL"),
            ])
            limits = _load_context_limits(conn, tables)
            srow = conn.execute(
                f"SELECT {select_cols} FROM sessions s WHERE s.session_id = ?",
                (session_id,),
            ).fetchone()
            if srow is None:
                raise JobError(f"session {session_id!r} not found", 404)

            wt_map = {session_id: str(srow["worktree"] or "")}
            ev_stats, flag_stats, meta_by_sid = _load_session_stats(conn, tables, [session_id], wt_map)
            session_obj = _format_session_row(srow, ev_stats, flag_stats, meta_by_sid, limits)

            flags_list: list[dict[str, Any]] = []
            flags_by_event: dict[str, list[dict[str, Any]]] = defaultdict(list)
            if "flags" in tables:
                fcols = _table_columns(conn, "flags")
                fselect = ", ".join([
                    _col_expr(fcols, "f", "flag_id"),
                    _col_expr(fcols, "f", "session_id"),
                    _col_expr(fcols, "f", "event_id"),
                    _col_expr(fcols, "f", "ts"),
                    _col_expr(fcols, "f", "rule_id"),
                    _col_expr(fcols, "f", "severity", "'LOW'"),
                    _col_expr(fcols, "f", "title"),
                    _col_expr(fcols, "f", "evidence_json"),
                    _col_expr(fcols, "f", "resolved", "0"),
                ])
                frows = conn.execute(
                    f"SELECT {fselect} FROM flags f WHERE f.session_id = ? "
                    "ORDER BY COALESCE(f.ts, '') ASC, f.flag_id ASC",
                    (session_id,),
                ).fetchall()
                for fr in frows:
                    fobj = {
                        "flag_id": str(fr["flag_id"] or ""),
                        "session_id": str(fr["session_id"] or ""),
                        "event_id": str(fr["event_id"] or ""),
                        "ts": str(fr["ts"] or ""),
                        "rule_id": str(fr["rule_id"] or ""),
                        "severity": _norm_severity(fr["severity"]),
                        "title": str(fr["title"] or ""),
                        "evidence": _parse_evidence(fr["evidence_json"]),
                        "evidence_json": str(fr["evidence_json"] or ""),
                        "resolved": bool(_safe_int(fr["resolved"])),
                    }
                    flags_list.append(fobj)
                    if fobj["event_id"]:
                        flags_by_event[fobj["event_id"]].append(fobj)

            events_list: list[dict[str, Any]] = []
            session_artifacts: list[dict[str, Any]] = []
            seen_session_arts: set[str] = set()
            roots = _allowed_roots()
            total_events = 0
            if "events" in tables:
                ecols = _table_columns(conn, "events")
                eselect = ", ".join([
                    _col_expr(ecols, "e", "event_id"),
                    _col_expr(ecols, "e", "session_id"),
                    _col_expr(ecols, "e", "seq", "0"),
                    _col_expr(ecols, "e", "ts"),
                    _col_expr(ecols, "e", "kind"),
                    _col_expr(ecols, "e", "tool_name"),
                    _col_expr(ecols, "e", "target_path"),
                    _col_expr(ecols, "e", "command"),
                    _col_expr(ecols, "e", "exit_code", "NULL"),
                    _col_expr(ecols, "e", "lines_added", "0"),
                    _col_expr(ecols, "e", "lines_deleted", "0"),
                    _col_expr(ecols, "e", "summary"),
                    _col_expr(ecols, "e", "raw_ref"),
                    _col_expr(ecols, "e", "artifacts_json", "''"),
                ])
                clauses = ["e.session_id = ?"]
                params: list[Any] = [session_id]
                if kind_filter and "kind" in ecols:
                    clauses.append("LOWER(COALESCE(e.kind, '')) = ?")
                    params.append(kind_filter)
                where_sql = " WHERE " + " AND ".join(clauses)
                total_events = _safe_int(
                    conn.execute(f"SELECT COUNT(*) AS cnt FROM events e{where_sql}", params).fetchone()["cnt"]
                )
                erows = conn.execute(
                    f"SELECT {eselect} FROM events e{where_sql} "
                    "ORDER BY COALESCE(e.seq, 0) ASC, COALESCE(e.ts, '') ASC, e.event_id ASC "
                    "LIMIT ? OFFSET ?",
                    [*params, limit, offset],
                ).fetchall()
                for er in erows:
                    eid = str(er["event_id"] or "")
                    kind = str(er["kind"] or "")
                    raw_exit = er["exit_code"]
                    exit_code = None if raw_exit is None else _safe_int(raw_exit)
                    attached = flags_by_event.get(eid, [])
                    unresolved = [f for f in attached if not f["resolved"]]
                    is_error = kind.lower() == "error" or (exit_code is not None and exit_code != 0)
                    is_loop = any(f["rule_id"] == "RETRY_LOOP" for f in unresolved)
                    ev_artifacts = extract_event_artifacts(
                        event_id=eid,
                        seq=_safe_int(er["seq"]),
                        kind=kind,
                        target_path=str(er["target_path"] or ""),
                        command=str(er["command"] or ""),
                        summary=str(er["summary"] or ""),
                        raw_ref=str(er["raw_ref"] or ""),
                        exit_code=exit_code,
                        flags=attached,
                        worktree=str(srow["worktree"] or ""),
                        explicit_artifacts_raw=er["artifacts_json"],
                        allowed_roots=roots,
                    )
                    for art in ev_artifacts:
                        key = art["display_path"].lower()
                        if key not in seen_session_arts:
                            seen_session_arts.add(key)
                            session_artifacts.append(art)
                    events_list.append({
                        "event_id": eid,
                        "session_id": str(er["session_id"] or ""),
                        "seq": _safe_int(er["seq"]),
                        "ts": str(er["ts"] or ""),
                        "kind": kind,
                        "tool_name": str(er["tool_name"] or ""),
                        "target_path": _redact_home(er["target_path"]),
                        "command": str(er["command"] or ""),
                        "exit_code": exit_code,
                        "lines_added": _safe_int(er["lines_added"]),
                        "lines_deleted": _safe_int(er["lines_deleted"]),
                        "summary": str(er["summary"] or ""),
                        "raw_ref": _redact_home(er["raw_ref"]),
                        "is_error": is_error,
                        "is_loop": is_loop,
                        "max_flag_severity": _max_severity([f["severity"] for f in unresolved]),
                        "flags": attached,
                        "artifacts": ev_artifacts,
                    })

            return {
                "db_exists": True,
                "schema_ready": True,
                "found": True,
                "notice": "",
                "session_id": session_id,
                "session": session_obj,
                "events": events_list,
                "flags": flags_list,
                "artifacts": session_artifacts,
                "total_events": total_events,
                "limit": limit,
                "offset": offset,
            }
        except JobError:
            raise
        except sqlite3.Error as exc:
            return {
                **empty,
                "db_exists": True,
                "schema_ready": False,
                "notice": f"SQLite read error: {exc}",
            }


def hotspots(query: dict[str, list[str]]) -> dict[str, Any]:
    """``GET /api/telemetry/agent-traces/hotspots``."""
    agent = _first(query, "agent")
    worktree = _first(query, "worktree")
    branch = _first(query, "branch")
    since = _first(query, "since")
    limit = _parse_int(query, "limit", default=50, lo=1, hi=250)

    empty = {
        "db_exists": False,
        "schema_ready": False,
        "notice": _EMPTY_DB_NOTICE,
        "hotspots": [],
        "total": 0,
        "limit": limit,
    }
    with _connect_ro() as (conn, exists, notice):
        if conn is None:
            return {**empty, "db_exists": exists, "notice": notice or _EMPTY_DB_NOTICE}
        try:
            tables = _existing_tables(conn)
            if "sessions" not in tables or "events" not in tables:
                return {
                    **empty,
                    "db_exists": True,
                    "schema_ready": False,
                    "notice": "agent_traces.db is missing 'sessions' or 'events' tables.",
                }
            scols = _table_columns(conn, "sessions")
            ecols = _table_columns(conn, "events")
            if "target_path" not in ecols or "session_id" not in ecols:
                return {**empty, "db_exists": True, "schema_ready": True, "notice": ""}

            where_sql, params = _session_where(
                scols, agent=agent, worktree=worktree, branch=branch, since=since
            )
            path_clause = "COALESCE(e.target_path, '') != ''"
            if where_sql:
                where_sql = f"{where_sql} AND {path_clause}"
            else:
                where_sql = f" WHERE {path_clause}"

            eselect = ", ".join([
                _col_expr(ecols, "e", "event_id"),
                _col_expr(ecols, "e", "session_id"),
                _col_expr(ecols, "e", "kind"),
                _col_expr(ecols, "e", "target_path"),
                _col_expr(ecols, "e", "exit_code", "NULL"),
                _col_expr(ecols, "e", "lines_added", "0"),
                _col_expr(ecols, "e", "lines_deleted", "0"),
                _col_expr(scols, "s", "agent"),
            ])
            rows = conn.execute(
                f"SELECT {eselect} FROM events e "
                f"INNER JOIN sessions s ON s.session_id = e.session_id{where_sql}",
                params,
            ).fetchall()

            flags_by_event: dict[str, list[tuple[str, str]]] = defaultdict(list)
            if "flags" in tables and rows:
                fcols = _table_columns(conn, "flags")
                if "event_id" in fcols:
                    res_filter = "WHERE COALESCE(resolved, 0) = 0" if "resolved" in fcols else ""
                    sev_col = "severity" if "severity" in fcols else "'LOW' AS severity"
                    rule_col = "rule_id" if "rule_id" in fcols else "'' AS rule_id"
                    for fr in conn.execute(
                        f"SELECT event_id, {sev_col}, {rule_col} FROM flags {res_filter}"
                    ).fetchall():
                        eid = str(fr["event_id"] or "")
                        if eid:
                            flags_by_event[eid].append(
                                (_norm_severity(fr["severity"]), str(fr["rule_id"] or ""))
                            )

            agg: dict[str, dict[str, Any]] = {}
            for r in rows:
                tpath = _redact_home(r["target_path"])
                if not tpath:
                    continue
                item = agg.setdefault(
                    tpath,
                    {
                        "target_path": tpath,
                        "touch_count": 0,
                        "sessions": set(),
                        "agents": set(),
                        "lines_added": 0,
                        "lines_deleted": 0,
                        "error_count": 0,
                        "retry_flag_count": 0,
                        "flag_count": 0,
                        "severities": set(),
                    },
                )
                item["touch_count"] += 1
                item["sessions"].add(str(r["session_id"] or ""))
                if r["agent"]:
                    item["agents"].add(str(r["agent"]))
                item["lines_added"] += _safe_int(r["lines_added"])
                item["lines_deleted"] += _safe_int(r["lines_deleted"])
                raw_exit = r["exit_code"]
                if str(r["kind"] or "").lower() == "error" or (
                    raw_exit is not None and _safe_int(raw_exit) != 0
                ):
                    item["error_count"] += 1
                for sev, rule_id in flags_by_event.get(str(r["event_id"] or ""), ()):
                    item["flag_count"] += 1
                    item["severities"].add(sev)
                    if rule_id == "RETRY_LOOP":
                        item["retry_flag_count"] += 1

            result_rows = []
            for item in agg.values():
                added = item["lines_added"]
                deleted = item["lines_deleted"]
                result_rows.append({
                    "target_path": item["target_path"],
                    "touch_count": item["touch_count"],
                    "session_count": len(item["sessions"]),
                    "agents": sorted(item["agents"]),
                    "lines_added": added,
                    "lines_deleted": deleted,
                    "churn": added + deleted,
                    "error_count": item["error_count"],
                    "retry_flag_count": item["retry_flag_count"],
                    "flag_count": item["flag_count"],
                    "max_severity": _max_severity(item["severities"]),
                })

            result_rows.sort(
                key=lambda x: (
                    -x["flag_count"],
                    -x["error_count"],
                    -x["touch_count"],
                    -x["churn"],
                    x["target_path"],
                )
            )
            return {
                "db_exists": True,
                "schema_ready": True,
                "notice": "",
                "hotspots": result_rows[:limit],
                "total": len(result_rows),
                "limit": limit,
            }
        except sqlite3.Error as exc:
            return {
                **empty,
                "db_exists": True,
                "schema_ready": False,
                "notice": f"SQLite read error: {exc}",
            }


def _compute_bucket(
    key: str,
    label: str,
    session_rows: list[sqlite3.Row],
    ev_actions: dict[str, tuple[int, int, int]],
    flag_details: dict[str, list[tuple[str, str]]],
) -> dict[str, Any]:
    s_count = len(session_rows)
    inp = sum(_safe_int(r["input_tokens"]) for r in session_rows)
    out = sum(_safe_int(r["output_tokens"]) for r in session_rows)
    cache = sum(_safe_int(r["cache_tokens"]) for r in session_rows)
    total_tokens = inp + out + cache

    total_events = 0
    action_events = 0
    failed_actions = 0
    failed_sessions = 0
    loop_sessions = 0
    flagged_sessions = 0
    flag_counts = {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0}
    rule_counts = {rule: 0 for rule in _KNOWN_RULES}

    for r in session_rows:
        sid = str(r["session_id"])
        ecnt, acnt, fcnt = ev_actions.get(sid, (0, 0, 0))
        total_events += ecnt
        action_events += acnt
        failed_actions += fcnt
        status = str(r["status"] or "").lower()
        if status in ("failed", "error") or fcnt > 0:
            failed_sessions += 1

        sflags = flag_details.get(sid, [])
        if sflags:
            flagged_sessions += 1
        has_loop = False
        for sev, rule_id in sflags:
            flag_counts[sev] += 1
            flag_counts["total"] += 1
            if rule_id in rule_counts:
                rule_counts[rule_id] += 1
            if rule_id == "RETRY_LOOP":
                has_loop = True
        if has_loop:
            loop_sessions += 1

    return {
        "key": key,
        "label": label,
        "session_count": s_count,
        "event_count": total_events,
        "input_tokens": inp,
        "output_tokens": out,
        "cache_tokens": cache,
        "total_tokens": total_tokens,
        "avg_tokens_per_session": round(total_tokens / s_count, 1) if s_count else 0.0,
        "action_count": action_events,
        "failed_action_count": failed_actions,
        "failure_rate": round(failed_actions / action_events, 4) if action_events else 0.0,
        "session_failure_rate": round(failed_sessions / s_count, 4) if s_count else 0.0,
        "loop_session_count": loop_sessions,
        "loop_rate": round(loop_sessions / s_count, 4) if s_count else 0.0,
        "flagged_session_count": flagged_sessions,
        "flagged_session_rate": round(flagged_sessions / s_count, 4) if s_count else 0.0,
        "flag_counts": flag_counts,
        "rule_counts": rule_counts,
    }


def _bucket_delta(a: dict[str, Any], b: dict[str, Any]) -> dict[str, Any]:
    return {
        "from": a["key"],
        "to": b["key"],
        "session_count": b["session_count"] - a["session_count"],
        "total_tokens": b["total_tokens"] - a["total_tokens"],
        "avg_tokens_per_session": round(b["avg_tokens_per_session"] - a["avg_tokens_per_session"], 1),
        "failure_rate": round(b["failure_rate"] - a["failure_rate"], 4),
        "loop_rate": round(b["loop_rate"] - a["loop_rate"], 4),
        "high_flags": b["flag_counts"]["HIGH"] - a["flag_counts"]["HIGH"],
        "total_flags": b["flag_counts"]["total"] - a["flag_counts"]["total"],
    }


def compare(query: dict[str, list[str]]) -> dict[str, Any]:
    """``GET /api/telemetry/agent-traces/compare`` (agent-vs-agent or before/after cutoff)."""
    cutoff = _first(query, "cutoff")
    agent_a = _first(query, "agent_a")
    agent_b = _first(query, "agent_b")
    agent = _first(query, "agent")
    worktree = _first(query, "worktree")
    branch = _first(query, "branch")
    since = _first(query, "since")

    mode = "before_after" if cutoff else "agents"
    empty = {
        "db_exists": False,
        "schema_ready": False,
        "notice": _EMPTY_DB_NOTICE,
        "mode": mode,
        "cutoff": cutoff,
        "agent_a": agent_a,
        "agent_b": agent_b,
        "buckets": [],
        "delta": None,
    }
    with _connect_ro() as (conn, exists, notice):
        if conn is None:
            return {**empty, "db_exists": exists, "notice": notice or _EMPTY_DB_NOTICE}
        try:
            tables = _existing_tables(conn)
            if "sessions" not in tables:
                return {
                    **empty,
                    "db_exists": True,
                    "schema_ready": False,
                    "notice": "agent_traces.db exists but has no 'sessions' table yet.",
                }
            scols = _table_columns(conn, "sessions")
            select_cols = ", ".join([
                _col_expr(scols, "s", "session_id"),
                _col_expr(scols, "s", "agent"),
                _col_expr(scols, "s", "started_at"),
                _col_expr(scols, "s", "status"),
                _col_expr(scols, "s", "input_tokens", "0"),
                _col_expr(scols, "s", "output_tokens", "0"),
                _col_expr(scols, "s", "cache_tokens", "0"),
            ])
            where_sql, params = _session_where(
                scols,
                agent=agent if mode == "before_after" else "",
                worktree=worktree,
                branch=branch,
                since=since,
            )
            rows = conn.execute(f"SELECT {select_cols} FROM sessions s{where_sql}", params).fetchall()
            sids = [str(r["session_id"]) for r in rows]

            ev_actions: dict[str, tuple[int, int, int]] = {}
            if "events" in tables and sids:
                ecols = _table_columns(conn, "events")
                if "session_id" in ecols:
                    placeholders = ",".join("?" for _ in sids)
                    kind_expr = "LOWER(COALESCE(kind, ''))" if "kind" in ecols else "''"
                    exit_expr = (
                        "(exit_code IS NOT NULL AND exit_code != 0)"
                        if "exit_code" in ecols
                        else "0"
                    )
                    sql = (
                        f"SELECT session_id, COUNT(*) AS total_ev, "
                        f"SUM(CASE WHEN {kind_expr} IN ('shell', 'tool_result', 'error') THEN 1 ELSE 0 END) AS actions, "
                        f"SUM(CASE WHEN {kind_expr} = 'error' OR {exit_expr} THEN 1 ELSE 0 END) AS failed "
                        f"FROM events WHERE session_id IN ({placeholders}) GROUP BY session_id"
                    )
                    for er in conn.execute(sql, sids).fetchall():
                        ev_actions[str(er["session_id"])] = (
                            _safe_int(er["total_ev"]),
                            _safe_int(er["actions"]),
                            _safe_int(er["failed"]),
                        )

            flag_details: dict[str, list[tuple[str, str]]] = defaultdict(list)
            if "flags" in tables and sids:
                fcols = _table_columns(conn, "flags")
                if "session_id" in fcols:
                    placeholders = ",".join("?" for _ in sids)
                    res_filter = "AND COALESCE(resolved, 0) = 0" if "resolved" in fcols else ""
                    sev_col = "severity" if "severity" in fcols else "'LOW' AS severity"
                    rule_col = "rule_id" if "rule_id" in fcols else "'' AS rule_id"
                    sql = (
                        f"SELECT session_id, {sev_col}, {rule_col} FROM flags "
                        f"WHERE session_id IN ({placeholders}) {res_filter}"
                    )
                    for fr in conn.execute(sql, sids).fetchall():
                        flag_details[str(fr["session_id"])].append(
                            (_norm_severity(fr["severity"]), str(fr["rule_id"] or ""))
                        )

            buckets: list[dict[str, Any]] = []
            delta: dict[str, Any] | None = None
            if mode == "before_after":
                before_rows = [r for r in rows if str(r["started_at"] or "") < cutoff]
                after_rows = [r for r in rows if str(r["started_at"] or "") >= cutoff]
                b_before = _compute_bucket("before", f"Before {cutoff}", before_rows, ev_actions, flag_details)
                b_after = _compute_bucket("after", f"After {cutoff}", after_rows, ev_actions, flag_details)
                buckets = [b_before, b_after]
                delta = _bucket_delta(b_before, b_after)
            else:
                by_agent: dict[str, list[sqlite3.Row]] = defaultdict(list)
                for r in rows:
                    key = str(r["agent"] or "unknown").lower()
                    by_agent[key].append(r)
                if agent_a or agent_b:
                    selected = [a for a in (agent_a, agent_b) if a]
                    for name in selected:
                        buckets.append(
                            _compute_bucket(
                                name.lower(),
                                name,
                                by_agent.get(name.lower(), []),
                                ev_actions,
                                flag_details,
                            )
                        )
                    if len(buckets) == 2:
                        delta = _bucket_delta(buckets[0], buckets[1])
                else:
                    for name, arows in by_agent.items():
                        buckets.append(_compute_bucket(name, name, arows, ev_actions, flag_details))
                    buckets.sort(key=lambda b: (-b["session_count"], b["key"]))

            return {
                "db_exists": True,
                "schema_ready": True,
                "notice": "",
                "mode": mode,
                "cutoff": cutoff,
                "agent_a": agent_a,
                "agent_b": agent_b,
                "buckets": buckets,
                "delta": delta,
            }
        except sqlite3.Error as exc:
            return {
                **empty,
                "db_exists": True,
                "schema_ready": False,
                "notice": f"SQLite read error: {exc}",
            }
