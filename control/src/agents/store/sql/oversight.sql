-- name: get_standing_oversight_role
SELECT oversight_role FROM agents WHERE id = ?

-- name: set_oversight_role
UPDATE agents SET oversight_role = ? WHERE id = ?

-- name: get_meta
SELECT value FROM meta WHERE key = ?

-- name: upsert_meta
INSERT INTO meta(key, value) VALUES (?, ?)
ON CONFLICT(key) DO UPDATE SET value = excluded.value
