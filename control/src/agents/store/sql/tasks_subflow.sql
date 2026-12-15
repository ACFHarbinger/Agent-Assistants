-- name: list_active_task_ids
SELECT id
FROM tasks
WHERE status IN ('running', 'input_required', 'auth_required')
