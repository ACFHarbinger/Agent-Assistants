-- name: get_memory
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE id = ?

-- name: insert_memory
INSERT INTO memories(
    id, scope, workspace_path, tier, agent_id, title, body,
    tags_json, created_at, updated_at, stale, source_event_id
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 0, ?)

-- name: update_memory_with_tags
UPDATE memories SET title = ?, body = ?, tags_json = ?, updated_at = ? WHERE id = ?

-- name: update_memory_without_tags
UPDATE memories SET title = ?, body = ?, updated_at = ? WHERE id = ?

-- name: list_memories
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE (?1 = 1 OR stale = 0)
  AND (?2 IS NULL OR scope = ?2)
  AND (?3 IS NULL OR tier = ?3)
  AND (?4 IS NULL OR workspace_path = ?4)
ORDER BY created_at DESC
LIMIT ?5

-- name: search_memories
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE stale = 0
  AND (body LIKE ?1 OR IFNULL(title, '') LIKE ?1 OR tags_json LIKE ?1)
ORDER BY created_at DESC
LIMIT ?2

-- name: search_memories_by_tool
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE stale = 0
  AND (body LIKE ?1 OR IFNULL(title, '') LIKE ?1 OR tags_json LIKE ?1)
  AND tool = ?2
ORDER BY created_at DESC
LIMIT ?3

-- name: mark_memory_stale
UPDATE memories SET stale = ?, updated_at = ? WHERE id = ?

-- name: delete_memory
DELETE FROM memories WHERE id = ?
