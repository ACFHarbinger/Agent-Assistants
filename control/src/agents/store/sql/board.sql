-- name: list_internal_board_cards
SELECT id, title, status, assignees_json, labels_json, deadline
FROM board_internal_tasks
ORDER BY updated_at DESC

-- name: insert_internal_board_card
INSERT INTO board_internal_tasks (
    id, title, status, assignees_json, labels_json, deadline, created_at, updated_at
) VALUES (?, ?, ?, ?, '[]', ?, ?, ?)

-- name: set_internal_board_status
UPDATE board_internal_tasks SET status = ?, updated_at = ? WHERE id = ?

-- name: get_board_overlay
SELECT assignees_json, deadline FROM board_overlays WHERE issue_number = ?

-- name: upsert_board_overlay
INSERT INTO board_overlays(issue_number, assignees_json, deadline)
VALUES (?, ?, ?)
ON CONFLICT(issue_number) DO UPDATE SET
    assignees_json = excluded.assignees_json,
    deadline = excluded.deadline

-- name: list_board_overlays
SELECT issue_number, assignees_json, deadline FROM board_overlays

-- name: get_internal_board_meta
SELECT assignees_json, deadline FROM board_internal_tasks WHERE id = ?

-- name: update_internal_board_meta
UPDATE board_internal_tasks
SET assignees_json = ?, deadline = ?, updated_at = ?
WHERE id = ?

-- name: upsert_github_board_cache
INSERT INTO board_github_cache(id, fetched_at, payload_json)
VALUES (1, ?, ?)
ON CONFLICT(id) DO UPDATE SET
    fetched_at = excluded.fetched_at,
    payload_json = excluded.payload_json

-- name: load_github_board_cache
SELECT fetched_at, payload_json FROM board_github_cache WHERE id = 1
