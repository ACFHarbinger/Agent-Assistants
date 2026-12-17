"""SQLite job persistence on the hot root, shared with the worker CLI."""

from __future__ import annotations

import hashlib
import hmac
import json
import os
import sqlite3
import uuid
from contextlib import contextmanager
from datetime import UTC, datetime
from pathlib import Path

from src.agents.store._sql import load_sql
from src.shared.errors import JobError
from src.shared.paths import data_root

_SQL = load_sql("store", Path(__file__).resolve().parent / "sql")

# #202: "extract" and "stitch" are the Round 10 dashboard job kinds; "frames" stays
# as a legacy alias for "extract" (normalized in Supervisor.enqueue).
KINDS = frozenset({"crawl", "frames", "extract", "stitch", "enrich", "embed", "train", "eval", "sweep", "asset", "retain"})
KIND_ALIASES = {"frames": "extract"}
# Overseer-only kinds. The first set also needs an explicit ``confirm: true`` on
# create; the dashboard kinds (extract/stitch, and the "frames" alias) are overseer-only
# but unconfirmed because the dashboard submits them directly.
CONFIRM_KINDS = frozenset({"train", "eval", "sweep", "asset", "retain"})
OVERSEER_KINDS = CONFIRM_KINDS | frozenset({"extract", "stitch"})
# Kinds whose payload gets dry_run=True unless the caller sends a boolean.
DRY_RUN_KINDS = frozenset({"crawl", "retain"})
TERMINAL = frozenset({"succeeded", "failed", "cancelled", "interrupted"})
# Result fields with one entry per extracted frame: megabytes each for a full video.
PER_FRAME_RESULT_KEYS = ("frames", "catalog_rows")


def summarise_result(result):
    """``result`` without its per-frame lists. ``count`` keeps the number of frames."""
    if not isinstance(result, dict):
        return result
    summary = {key: value for key, value in result.items() if key not in PER_FRAME_RESULT_KEYS}
    frames = result.get("frames")
    if isinstance(frames, list):
        summary["count"] = len(frames)
    return summary


def timestamp() -> str:
    return datetime.now(UTC).isoformat()


def hash_job_token(token: str) -> str:
    return hashlib.sha256(token.encode("ascii")).hexdigest()


def token_matches(token: str, token_hash: str | None) -> bool:
    if not token or not token_hash or not token.isascii():
        return False
    digest = hash_job_token(token)
    if len(digest) != len(token_hash):
        return False
    return hmac.compare_digest(digest, token_hash)


def database_path() -> Path:
    root = Path(os.environ.get("ROGUE_PLAY_HOT") or data_root() / "hot").expanduser().resolve()
    if root == root.parent:
        raise JobError("hot root must be a project directory")
    return root / "jobs.sqlite3"


class JobStore:
    def __init__(self, path: Path | None = None):
        self.path = (path or database_path()).resolve()
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self._summaries: dict[str, tuple[str, object]] = {}  # job id -> (finished, summary)
        with self.connect() as db:
            db.execute(_SQL["pragma_journal_mode"])
            db.executescript(_SQL["schema"])
            job_cols = {row["name"] for row in db.execute(_SQL["pragma_table_info_jobs"])}
            if "suspect" not in job_cols:
                db.execute(_SQL["alter_jobs_add_suspect"])
            for column, query_id in (
                ("result", "alter_jobs_add_result"),
                ("progress", "alter_jobs_add_progress"),
                ("status_text", "alter_jobs_add_status_text"),
            ):
                if column not in job_cols:
                    db.execute(_SQL[query_id])
            worker_cols = {row["name"] for row in db.execute(_SQL["pragma_table_info_worker_processes"])}
            if "token_hash" not in worker_cols:
                db.execute(_SQL["alter_worker_processes_add_token_hash"])

    @contextmanager
    def connect(self):
        db = sqlite3.connect(self.path, timeout=5)
        db.row_factory = sqlite3.Row
        try:
            with db:
                yield db
        finally:
            db.close()

    def create(self, kind: str, payload: dict, priority: int, gpu_request: dict | None) -> dict:
        job_id = uuid.uuid4().hex
        with self.connect() as db:
            db.execute(
                _SQL["insert_job"],
                (job_id, kind, json.dumps(payload), priority, timestamp(),
                 json.dumps(gpu_request) if gpu_request is not None else None),
            )
        return self.get(job_id)

    def get(self, job_id: str) -> dict:
        with self.connect() as db:
            row = db.execute(_SQL["get_job"], (job_id,)).fetchone()
        if row is None:
            raise JobError("pipeline job not found", 404)
        return self.decode(row)

    def list(self, state: str | None = None, *, limit: int | None = 200,
             newest_first: bool = False) -> list[dict]:
        query = _SQL["list_jobs_newest"] if newest_first else _SQL["list_jobs_priority"]
        with self.connect() as db:
            return [self.decode(row) for row in db.execute(query, (state, limit))]

    def list_summaries(self, *, limit: int | None = 200) -> list[dict]:
        """The newest jobs with summarised results, for screens that poll the list.

        A result is written in the same update that sets ``finished``, so each one is read
        and summarised once and then reused until that timestamp changes.
        """
        jobs, summaries = [], {}
        with self.connect() as db:
            for row in db.execute(_SQL["list_jobs_newest_without_result"], (limit,)).fetchall():
                job = self.decode(row)
                if job["finished"]:
                    cached = self._summaries.get(job["id"])
                    if cached is None or cached[0] != job["finished"]:
                        stored = db.execute(_SQL["get_job"], (job["id"],)).fetchone()
                        result = self.decode(stored)["result"] if stored is not None else None
                        cached = (job["finished"], summarise_result(result))
                    summaries[job["id"]] = cached
                    job["result"] = cached[1]
                jobs.append(job)
        self._summaries = summaries
        return jobs

    def update(self, job_id: str, **fields) -> None:
        allowed = {"state", "started", "finished", "error", "gpu_lease", "suspect",
                   "result", "progress", "status_text"}
        if not fields or not fields.keys() <= allowed:
            raise ValueError("invalid job update")
        if isinstance(fields.get("gpu_lease"), dict):
            fields["gpu_lease"] = json.dumps(fields["gpu_lease"])
        if fields.get("result") is not None:
            fields["result"] = json.dumps(fields["result"])
        if isinstance(fields.get("suspect"), bool):
            fields["suspect"] = int(fields["suspect"])
        assignments = ", ".join(f"{key}=?" for key in fields)
        with self.connect() as db:
            db.execute(_SQL["update_job_template"].format(assignments=assignments),
                       (*fields.values(), job_id))

    def worker_token_hash(self, job_id: str) -> str | None:
        with self.connect() as db:
            row = db.execute(_SQL["get_worker_token_hash"], (job_id,)).fetchone()
        return None if row is None else row["token_hash"]

    @staticmethod
    def decode(row) -> dict:
        result = dict(row)
        for key in ("payload", "gpu_request", "gpu_lease", "result"):
            if result.get(key) is not None:
                try:
                    result[key] = json.loads(result[key])
                except ValueError:
                    result[key] = None
        for key in ("result", "progress", "status_text"):
            result.setdefault(key, None)
        result["suspect"] = bool(result.get("suspect"))
        return result
