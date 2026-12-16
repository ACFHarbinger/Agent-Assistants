-- name: insert_item
INSERT INTO consolidation_queue
    (id, kind, status, payload, proposed_by, proposed_at, reviewed_by, reviewed_at, note)
VALUES (?, ?, ?, ?, ?, ?, NULL, NULL, ?)

-- name: list_items
SELECT id, kind, status, payload, proposed_by, proposed_at, reviewed_by, reviewed_at, note
FROM consolidation_queue ORDER BY proposed_at

-- name: list_items_by_status
SELECT id, kind, status, payload, proposed_by, proposed_at, reviewed_by, reviewed_at, note
FROM consolidation_queue WHERE status = ? ORDER BY proposed_at

-- name: get_item
SELECT id, kind, status, payload, proposed_by, proposed_at, reviewed_by, reviewed_at, note
FROM consolidation_queue WHERE id = ?

-- name: set_status
UPDATE consolidation_queue SET status = ?, reviewed_by = ?, reviewed_at = ?, note = ?
WHERE id = ?
