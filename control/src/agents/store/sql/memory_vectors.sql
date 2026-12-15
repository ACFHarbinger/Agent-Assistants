-- name: get_memories_by_ids
SELECT id, scope, workspace_path, tier, agent_id, title, body,
       tags_json, created_at, updated_at, stale, source_event_id, tool
FROM memories
WHERE id IN ({marks})
