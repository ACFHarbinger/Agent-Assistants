-- name: get_budget
SELECT agent_id, limit_units, spent_units, paused, updated_at
FROM agent_budgets
WHERE agent_id = ?

-- name: upsert_budget
INSERT INTO agent_budgets(agent_id, limit_units, spent_units, paused, updated_at)
VALUES (?, ?, 0, 0, ?)
ON CONFLICT(agent_id) DO UPDATE SET
    limit_units = excluded.limit_units,
    spent_units = 0,
    paused = 0,
    updated_at = excluded.updated_at

-- name: update_spend
UPDATE agent_budgets SET spent_units = ?, paused = ?, updated_at = ? WHERE agent_id = ?

-- name: consume_spend
UPDATE agent_budgets
SET spent_units = spent_units + ?,
    paused = CASE WHEN spent_units + ? >= limit_units THEN 1 ELSE 0 END,
    updated_at = ?
WHERE agent_id = ? AND paused = 0 AND spent_units + ? <= limit_units

-- name: add_spend
UPDATE agent_budgets
SET spent_units = spent_units + ?,
    paused = CASE WHEN paused != 0 OR spent_units + ? >= limit_units THEN 1 ELSE 0 END,
    updated_at = ?
WHERE agent_id = ?

-- name: pause_budget
UPDATE agent_budgets SET paused = 1, updated_at = ? WHERE agent_id = ?

-- name: resume_budget
UPDATE agent_budgets SET paused = 0, updated_at = ? WHERE agent_id = ?

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: rollback
ROLLBACK

-- name: commit
COMMIT
