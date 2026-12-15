-- name: set_team_member
UPDATE agents SET team_member = ? WHERE id = ?

-- name: is_team_member
SELECT team_member FROM agents WHERE id = ?
