-- name: find_agent_id
SELECT id FROM agents WHERE id = ?

-- name: list_review_finding_events
SELECT id, process_json
FROM audit_events
WHERE operation = ?
ORDER BY rowid DESC
