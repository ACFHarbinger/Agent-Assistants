-- name: get_task
SELECT id, title, workspace_path, status, step_index, steps_json, created_at, updated_at, last_message_id,
       attempts_json, open_agents_json, pending_agents_json, max_parallel, require_human_approval,
       output_watermark_id
FROM tasks
WHERE id = ?

-- name: list_tasks
SELECT id, title, workspace_path, status, step_index, steps_json, created_at, updated_at, last_message_id,
       attempts_json, open_agents_json, pending_agents_json, max_parallel, require_human_approval,
       output_watermark_id
FROM tasks
WHERE 1=1
ORDER BY updated_at DESC
LIMIT 100

-- name: list_tasks_by_status
SELECT id, title, workspace_path, status, step_index, steps_json, created_at, updated_at, last_message_id,
       attempts_json, open_agents_json, pending_agents_json, max_parallel, require_human_approval,
       output_watermark_id
FROM tasks
WHERE 1=1 AND status = ?
ORDER BY updated_at DESC
LIMIT 100

-- name: insert_task
INSERT INTO tasks(
    id, title, workspace_path, status, step_index, steps_json, created_at, updated_at,
    last_message_id, output_watermark_id, attempts_json, open_agents_json, pending_agents_json,
    max_parallel, require_human_approval
) VALUES (?, ?, ?, 'pending', 0, ?, ?, ?, NULL, NULL, '{}', '[]', '[]', ?, ?)

-- name: persist_task_runtime
UPDATE tasks
SET status = ?, step_index = ?, updated_at = ?, last_message_id = ?,
    output_watermark_id = ?, attempts_json = ?, open_agents_json = ?, pending_agents_json = ?
WHERE id = ?

-- name: persist_task_runtime_cas
UPDATE tasks
SET status = ?, step_index = ?, updated_at = ?, last_message_id = ?,
    output_watermark_id = ?, attempts_json = ?, open_agents_json = ?, pending_agents_json = ?
WHERE id = ? AND status = ? AND attempts_json = ? AND open_agents_json = ? AND pending_agents_json = ?

-- name: get_task_runtime
SELECT status, attempts_json, open_agents_json, pending_agents_json
FROM tasks
WHERE id = ?

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: list_attempt_handoff_ids
SELECT id FROM messages
WHERE task_id = ? AND kind = 'handoff' AND subject LIKE ?

-- name: latest_wake_for_message
SELECT status, requires_human_gate
FROM wake_requests
WHERE message_id = ?
ORDER BY created_at DESC
LIMIT 1

-- name: get_message_task_id
SELECT task_id FROM messages WHERE id = ?

-- name: fail_task_if_status
UPDATE tasks
SET status = ?, updated_at = ?, open_agents_json = '[]', pending_agents_json = '[]'
WHERE id = ? AND status = ?

-- name: update_task_status_if_status
UPDATE tasks
SET status = ?, updated_at = ?
WHERE id = ? AND status = ?

-- name: cancel_task
UPDATE tasks
SET status = 'cancelled', updated_at = ?, open_agents_json = '[]', pending_agents_json = '[]'
WHERE id = ?
