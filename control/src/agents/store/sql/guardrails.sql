-- name: list_guardrails
SELECT id, name, workspace_path, stage, mode, spec_json, enabled, created_at
FROM guardrail_rules
ORDER BY created_at ASC, id ASC

-- name: list_guardrails_for_workspace
SELECT id, name, workspace_path, stage, mode, spec_json, enabled, created_at
FROM guardrail_rules
WHERE workspace_path IS NULL OR workspace_path = ?
ORDER BY created_at ASC, id ASC

-- name: get_guardrail
SELECT id, name, workspace_path, stage, mode, spec_json, enabled, created_at
FROM guardrail_rules
WHERE id = ?

-- name: insert_guardrail
INSERT INTO guardrail_rules(id, name, workspace_path, stage, mode, spec_json, enabled, created_at)
VALUES (?, ?, ?, ?, ?, ?, 1, ?)

-- name: set_guardrail_enabled
UPDATE guardrail_rules SET enabled = ? WHERE id = ?

-- name: delete_guardrail
DELETE FROM guardrail_rules WHERE id = ?

-- name: list_task_messages
SELECT id, from_agent, to_agent, workspace_path, task_id, kind, status, subject, body, created_at, acked_at
FROM messages
WHERE task_id = ?
ORDER BY created_at ASC
