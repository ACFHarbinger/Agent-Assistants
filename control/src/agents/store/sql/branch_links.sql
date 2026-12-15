-- name: list_branch_issue_links
SELECT branch, issue_number
FROM branch_issue_links
WHERE workspace = ?
ORDER BY branch

-- name: delete_branch_issue_link
DELETE FROM branch_issue_links WHERE workspace = ? AND branch = ?

-- name: upsert_branch_issue_link
INSERT INTO branch_issue_links(workspace, branch, issue_number, updated_at)
VALUES (?, ?, ?, ?)
ON CONFLICT(workspace, branch) DO UPDATE SET
    issue_number = excluded.issue_number,
    updated_at = excluded.updated_at
