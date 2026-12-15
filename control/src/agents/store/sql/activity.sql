-- name: list_task_messages_brief
SELECT from_agent, to_agent, body FROM messages WHERE task_id = ?

-- name: list_task_wake_targets
SELECT target_agent FROM wake_requests WHERE reason LIKE ?

-- name: list_session_captures
SELECT id, harness, agent_id, body, created_at
FROM harness_captures
WHERE session_id = ?

-- name: list_session_messages
SELECT from_agent, to_agent, body, created_at
FROM messages
WHERE to_agent = ? OR subject LIKE ?

-- name: get_workspace_path
SELECT path FROM workspaces WHERE id = ?

-- name: list_task_timeline_messages
SELECT id, from_agent, to_agent, body, created_at, kind, status, subject
FROM messages
WHERE task_id = ?
ORDER BY created_at ASC

-- name: list_task_timeline_wakes
SELECT id, target_agent, reason, status, requires_human_gate, created_at
FROM wake_requests
WHERE reason LIKE ? OR message_id IN (SELECT id FROM messages WHERE task_id = ?)
ORDER BY created_at ASC
