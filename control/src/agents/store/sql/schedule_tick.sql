-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: claim_schedule_dispatch
UPDATE scheduled_tasks
SET attempts = attempts + 1,
    last_fired_at = ?1,
    next_fire_at = ?1,
    status = CASE WHEN status = 'scheduled' THEN 'active' ELSE status END,
    updated_at = ?1
WHERE id = ?2 AND status IN ('scheduled', 'active') AND attempts = ?3 AND attempts < max_attempts

-- name: insert_dispatch_outbox
INSERT INTO scheduled_dispatch_outbox(id, schedule_id, attempt, body, created_at, delivered_at)
VALUES (?, ?, ?, ?, ?, NULL)

-- name: list_pending_outbox
SELECT id, schedule_id, attempt, body, delivered_at
FROM scheduled_dispatch_outbox
WHERE delivered_at IS NULL
ORDER BY created_at ASC

-- name: get_outbox_by_schedule_attempt
SELECT id, schedule_id, attempt, body, delivered_at
FROM scheduled_dispatch_outbox
WHERE schedule_id = ? AND attempt = ?

-- name: mark_outbox_delivered
UPDATE scheduled_dispatch_outbox
SET delivered_at = ?
WHERE id = ? AND delivered_at IS NULL

-- name: touch_live_schedule
UPDATE scheduled_tasks
SET updated_at = updated_at
WHERE id = ? AND status IN ('scheduled', 'active')

-- name: wake_exists_for_message
SELECT EXISTS(SELECT 1 FROM wake_requests WHERE message_id = ?)

-- name: claim_dispatch_recipient
INSERT OR IGNORE INTO scheduled_dispatch_recipients(schedule_id, attempt, to_agent, claimed_at, message_id)
VALUES (?, ?, ?, ?, ?)

-- name: get_dispatch_recipient_message
SELECT message_id
FROM scheduled_dispatch_recipients
WHERE schedule_id = ? AND attempt = ? AND to_agent = ?

-- name: insert_schedule_message
INSERT INTO messages(
    id, from_agent, to_agent, workspace_path, task_id, kind, status, subject, body,
    created_at, acked_at, context_body
) VALUES (?, 'system', ?, ?, ?, 'handoff', 'pending', ?, ?, ?, NULL, ?)

-- name: is_outbox_attempt_delivered
SELECT EXISTS(
    SELECT 1 FROM scheduled_dispatch_outbox
    WHERE schedule_id = ? AND attempt = ? AND delivered_at IS NOT NULL
)

-- name: list_agent_task_reply_times
SELECT created_at FROM messages WHERE from_agent = ? AND task_id = ?
