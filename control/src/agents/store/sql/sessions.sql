-- name: workspace_exists
SELECT EXISTS(SELECT 1 FROM workspaces WHERE id = ?)

-- name: begin
BEGIN

-- name: rollback
ROLLBACK

-- name: commit
COMMIT

-- name: insert_work_session
INSERT INTO work_sessions(id, name, created_at, workspace_id) VALUES (?, ?, ?, ?)

-- name: agent_exists
SELECT EXISTS(SELECT 1 FROM agents WHERE id = ?)

-- name: insert_work_session_member
INSERT OR IGNORE INTO work_session_members(session_id, agent_id, created_at) VALUES (?, ?, ?)

-- name: copy_team_members_to_session
INSERT INTO work_session_members(session_id, agent_id, created_at)
SELECT ?, id, ? FROM agents WHERE team_member = 1

-- name: list_work_session_ids
SELECT id FROM work_sessions ORDER BY created_at DESC

-- name: is_session_member
SELECT 1 FROM work_session_members WHERE session_id = ? AND agent_id = ?
