-- name: get_message
SELECT id, from_agent, to_agent, workspace_path, task_id, kind, status, subject, body, created_at, acked_at
FROM messages
WHERE id = ?

-- name: insert_message
INSERT INTO messages(
    id, from_agent, to_agent, workspace_path, task_id,
    kind, status, subject, body, created_at, acked_at, context_body
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, NULL, ?)

-- name: insert_recipient_set
INSERT INTO message_recipient_sets(subject, session_id, recipient_ids_json, created_at)
VALUES (?, ?, ?, ?)

-- name: list_messages
SELECT id, from_agent, to_agent, workspace_path, task_id, kind, status, subject, body, created_at, acked_at
FROM messages
WHERE (?1 IS NULL OR to_agent = ?1)
  AND (?2 IS NULL OR status = ?2)
ORDER BY created_at DESC
LIMIT ?3

-- name: list_channel_messages
SELECT id, from_agent, to_agent, workspace_path, task_id, kind, status, subject, body, created_at, acked_at
FROM messages
WHERE subject = ? OR subject LIKE ?
ORDER BY created_at DESC
LIMIT ?

-- name: ack_message
UPDATE messages SET status = ?, acked_at = ? WHERE id = ?

-- name: set_message_status
UPDATE messages SET status = ?, acked_at = COALESCE(?, acked_at) WHERE id = ?

-- name: update_message_body
UPDATE messages SET body = ? WHERE id = ?

-- name: cancel_message
UPDATE messages SET status = ? WHERE id = ?

-- name: broadcast_ids_by_subject
SELECT id FROM messages WHERE subject = ?

-- name: broadcast_ids_by_anchor
SELECT id FROM messages
WHERE from_agent = ? AND body = ?
  AND subject IS ?
  AND substr(created_at, 1, 19) = ?

-- name: upsert_read_marker
INSERT INTO read_markers(agent_id, scope, last_read_at)
VALUES (?, ?, ?)
ON CONFLICT(agent_id, scope) DO UPDATE SET
    last_read_at = excluded.last_read_at
WHERE excluded.last_read_at > read_markers.last_read_at

-- name: get_read_marker
SELECT agent_id, scope, last_read_at
FROM read_markers
WHERE agent_id = ? AND scope = ?

-- name: list_read_markers
SELECT agent_id, scope, last_read_at
FROM read_markers
WHERE scope = ?
ORDER BY agent_id

-- name: find_memories_by_prefix
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE id LIKE ?
ORDER BY id ASC
LIMIT 2
