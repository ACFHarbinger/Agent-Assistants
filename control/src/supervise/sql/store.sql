-- name: pragma_journal_mode
PRAGMA journal_mode=WAL

-- name: schema
CREATE TABLE IF NOT EXISTS jobs (
    id TEXT PRIMARY KEY, kind TEXT NOT NULL, payload TEXT NOT NULL,
    state TEXT NOT NULL, priority INTEGER NOT NULL, created TEXT NOT NULL,
    started TEXT, finished TEXT, error TEXT, gpu_request TEXT, gpu_lease TEXT,
    suspect INTEGER NOT NULL DEFAULT 0,
    result TEXT, progress REAL, status_text TEXT
);
CREATE INDEX IF NOT EXISTS jobs_queue ON jobs(state, priority DESC, created);
CREATE TABLE IF NOT EXISTS worker_processes (
    job_id TEXT PRIMARY KEY, pid INTEGER NOT NULL, identity TEXT,
    token_hash TEXT
);

-- name: pragma_table_info_jobs
PRAGMA table_info(jobs)

-- name: alter_jobs_add_suspect
ALTER TABLE jobs ADD COLUMN suspect INTEGER NOT NULL DEFAULT 0

-- name: alter_jobs_add_result
ALTER TABLE jobs ADD COLUMN result TEXT

-- name: alter_jobs_add_progress
ALTER TABLE jobs ADD COLUMN progress REAL

-- name: alter_jobs_add_status_text
ALTER TABLE jobs ADD COLUMN status_text TEXT

-- name: pragma_table_info_worker_processes
PRAGMA table_info(worker_processes)

-- name: alter_worker_processes_add_token_hash
ALTER TABLE worker_processes ADD COLUMN token_hash TEXT

-- name: insert_job
INSERT INTO jobs (id, kind, payload, state, priority, created, gpu_request)
VALUES (?, ?, ?, 'queued', ?, ?, ?)

-- name: get_job
SELECT * FROM jobs WHERE id=?

-- name: list_jobs_newest
SELECT * FROM jobs
WHERE (?1 IS NULL OR state = ?1)
ORDER BY created DESC, rowid DESC
LIMIT COALESCE(?2, -1)

-- name: list_jobs_newest_without_result
SELECT id, kind, payload, state, priority, created, started, finished, error,
       gpu_request, gpu_lease, suspect, progress, status_text
FROM jobs
ORDER BY created DESC, rowid DESC
LIMIT COALESCE(?1, -1)

-- name: list_jobs_priority
SELECT * FROM jobs
WHERE (?1 IS NULL OR state = ?1)
ORDER BY priority DESC, created, rowid
LIMIT COALESCE(?2, -1)

-- name: update_job_template
UPDATE jobs SET {assignments} WHERE id=?

-- name: get_worker_token_hash
SELECT token_hash FROM worker_processes WHERE job_id=?
