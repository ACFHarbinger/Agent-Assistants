-- name: last_event_hash
SELECT event_hash FROM audit_events ORDER BY rowid DESC LIMIT 1

-- name: insert_audit_event
INSERT INTO audit_events(
    id, root_path, path, operation, observed_at, process_json,
    content_hash, previous_hash, event_hash, status
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 'pending')

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: set_audit_status
UPDATE audit_events SET status = ? WHERE id = ?

-- name: list_audit_events
SELECT id, root_path, path, operation, observed_at, process_json, content_hash,
       previous_hash, event_hash, status
FROM audit_events
ORDER BY rowid

-- name: list_pending_audit_events
SELECT id, root_path, path, operation, observed_at, process_json, content_hash,
       previous_hash, event_hash, status
FROM audit_events
WHERE status = 'pending'
ORDER BY rowid

-- name: get_audit_event
SELECT id, root_path, path, operation, observed_at, process_json, content_hash,
       previous_hash, event_hash, status
FROM audit_events
WHERE id = ?
