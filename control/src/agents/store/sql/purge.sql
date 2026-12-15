-- name: purge_stale_memories
DELETE FROM memories WHERE stale = 1

-- name: mark_short_term_stale_older_than
UPDATE memories
SET stale = 1, updated_at = ?
WHERE tier = 'short_term' AND stale = 0 AND created_at < ?

-- name: delete_messages_in_workspace
DELETE FROM messages WHERE workspace_path = ?

-- name: delete_memories_in_workspace
DELETE FROM memories WHERE workspace_path = ?

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: approve_audit_event
UPDATE audit_events SET status = 'approved' WHERE id = ?
