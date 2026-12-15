-- name: list_prior_messages
SELECT from_agent, to_agent, kind, body, context_body
FROM messages
WHERE task_id = ? AND kind != 'system'
ORDER BY created_at ASC, rowid ASC
