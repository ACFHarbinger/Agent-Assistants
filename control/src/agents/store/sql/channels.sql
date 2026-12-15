-- name: list_channels
SELECT id, name, topic, builtin, created_at
FROM chat_channels
WHERE deleted_at IS NULL
ORDER BY builtin DESC, created_at ASC, id ASC

-- name: get_deleted_at
SELECT deleted_at FROM chat_channels WHERE id = ?

-- name: revive_channel
UPDATE chat_channels
SET name = ?, topic = ?, deleted_at = NULL, created_at = ?
WHERE id = ?

-- name: insert_channel
INSERT INTO chat_channels(id, name, topic, builtin, created_at, deleted_at)
VALUES (?, ?, ?, 0, ?, NULL)

-- name: delete_channel
UPDATE chat_channels
SET deleted_at = ?
WHERE id = ? AND builtin = 0 AND deleted_at IS NULL
