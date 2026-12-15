-- name: insert_bus_entry
INSERT INTO bus_entries(id, agent, topic, body, created_at, issue_ref, task_id)
VALUES (?, ?, ?, ?, ?, ?, ?)

-- name: list_bus_entries
SELECT id, agent, topic, body, created_at, issue_ref, task_id
FROM bus_entries
WHERE (?1 IS NULL OR agent = ?1)
  AND (?2 IS NULL OR topic = ?2)
  AND (?3 IS NULL OR issue_ref = ?3)
  AND (?4 IS NULL OR task_id = ?4)
  AND (?5 IS NULL OR created_at >= ?5)
ORDER BY created_at DESC, rowid DESC
LIMIT ?6
