-- name: get_wake_policy
SELECT value FROM meta WHERE key = 'wake_policy'

-- name: set_wake_policy
INSERT INTO meta(key, value) VALUES ('wake_policy', ?)
ON CONFLICT(key) DO UPDATE SET value = excluded.value

-- name: find_matching_pending_wake
SELECT id, target_agent, message_id, reason, status, requires_human_gate, created_at
FROM wake_requests
WHERE target_agent = ? AND status = 'pending' AND message_id IS ? AND reason IS ?
ORDER BY created_at DESC
LIMIT 1

-- name: insert_wake
INSERT INTO wake_requests(id, target_agent, message_id, reason, status, requires_human_gate, created_at)
VALUES (?, ?, ?, ?, ?, ?, ?)

-- name: list_wakes
SELECT id, target_agent, message_id, reason, status, requires_human_gate, created_at
FROM wake_requests
WHERE (?1 IS NULL OR target_agent = ?1)
  AND (?2 = 0 OR status = 'pending')
ORDER BY created_at DESC
LIMIT 100

-- name: get_wake_for_status
SELECT status, requires_human_gate, message_id FROM wake_requests WHERE id = ?

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: update_wake_status
UPDATE wake_requests SET status = ? WHERE id = ?

-- name: has_wake_resolved_audit
SELECT EXISTS(
    SELECT 1 FROM audit_events
    WHERE operation = 'wake.resolved'
      AND process_json LIKE '%"wake_id":"' || ? || '"%'
)

-- name: get_wake_target
SELECT target_agent FROM wake_requests WHERE id = ?

-- name: get_message_task_id
SELECT task_id FROM messages WHERE id = ?
