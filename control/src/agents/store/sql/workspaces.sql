-- name: get_linked_session
SELECT id, name
FROM work_sessions
WHERE workspace_id = ?
ORDER BY created_at DESC
LIMIT 1

-- name: get_workspace
SELECT id, name, path, created_at FROM workspaces WHERE id = ?

-- name: list_workspaces
SELECT id, name, path, created_at
FROM workspaces
ORDER BY name COLLATE NOCASE, created_at

-- name: update_workspace
UPDATE workspaces SET name = ?, path = ? WHERE id = ?

-- name: get_workspace_by_path
SELECT id, name, path, created_at FROM workspaces WHERE path = ?

-- name: insert_workspace
INSERT INTO workspaces(id, name, path, created_at) VALUES (?, ?, ?, ?)

-- name: unlink_workspace_sessions
UPDATE work_sessions SET workspace_id = NULL WHERE workspace_id = ?

-- name: delete_workspace
DELETE FROM workspaces WHERE id = ?

-- name: get_work_session
SELECT id, name, created_at, workspace_id FROM work_sessions WHERE id = ?

-- name: list_work_session_members
SELECT agent_id FROM work_session_members WHERE session_id = ? ORDER BY agent_id

-- name: set_session_workspace
UPDATE work_sessions SET workspace_id = ? WHERE id = ?

-- name: clear_session_workspace
UPDATE work_sessions SET workspace_id = NULL WHERE id = ?
