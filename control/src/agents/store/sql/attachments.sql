-- name: get_attachment
SELECT id, filename, mime, byte_size, relative_path, created_at
FROM attachments
WHERE id = ?

-- name: insert_attachment
INSERT INTO attachments (id, filename, mime, byte_size, relative_path, created_at)
VALUES (?, ?, ?, ?, ?, ?)
