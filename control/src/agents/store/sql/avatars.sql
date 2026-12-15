-- name: set_agent_avatar
UPDATE agents SET avatar_attachment_id = ? WHERE id = ?

-- name: clear_agent_avatar
UPDATE agents SET avatar_attachment_id = NULL WHERE id = ?
