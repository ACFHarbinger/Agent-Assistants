-- name: pragma_busy_timeout
PRAGMA busy_timeout = {timeout_ms}

-- name: pragma_foreign_keys
PRAGMA foreign_keys = ON

-- name: pragma_journal_mode
PRAGMA journal_mode = WAL

-- name: has_meta_table
SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'meta'

-- name: get_schema_version
SELECT value FROM meta WHERE key = 'schema_version'

-- name: insert_schema_version
INSERT INTO meta(key, value) VALUES ('schema_version', ?)

-- name: update_schema_version
UPDATE meta SET value = ? WHERE key = 'schema_version'
