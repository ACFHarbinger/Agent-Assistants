-- name: get_link
SELECT id, from_memory_id, to_memory_id, relation, created_by, created_at
FROM memory_links
WHERE id = ?

-- name: insert_link
INSERT INTO memory_links(id, from_memory_id, to_memory_id, relation, created_by, created_at)
VALUES (?, ?, ?, ?, ?, ?)

-- name: delete_link
DELETE FROM memory_links WHERE id = ?

-- name: list_links
SELECT id, from_memory_id, to_memory_id, relation, created_by, created_at
FROM memory_links
WHERE from_memory_id = ?1 OR to_memory_id = ?1
ORDER BY created_at DESC

-- name: related_memories
WITH RECURSIVE walk(memory_id, hops) AS (
    SELECT ?1, 0
    UNION
    SELECT
        CASE WHEN l.from_memory_id = w.memory_id
             THEN l.to_memory_id ELSE l.from_memory_id END,
        w.hops + 1
    FROM memory_links l
    JOIN walk w
      ON l.from_memory_id = w.memory_id OR l.to_memory_id = w.memory_id
    WHERE w.hops < ?2
)
SELECT DISTINCT
    m.id, m.scope, m.workspace_path, m.tier, m.agent_id, m.title, m.body,
    m.tags_json, m.created_at, m.updated_at, m.stale, m.source_event_id, m.tool
FROM memories m
JOIN walk w ON w.memory_id = m.id
WHERE w.memory_id != ?1 AND m.stale = 0
ORDER BY m.created_at DESC
