-- name: insert_outcome
INSERT INTO tagged_send_outcomes(
    id, subject, from_agent, to_agent, is_task, is_wake,
    accepted, enrolled, wake_requested, reason, policy_decision,
    message_id, created_at
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)

-- name: list_outcomes
SELECT id, subject, from_agent, to_agent, is_task, is_wake,
       accepted, enrolled, wake_requested, reason,
       COALESCE(policy_decision, ''), message_id, created_at
FROM tagged_send_outcomes
WHERE subject = ?
ORDER BY created_at

-- name: tagged_send_counts
SELECT
    COALESCE(SUM(CASE WHEN accepted != 0 AND (is_task != 0 OR is_wake != 0) THEN 1 ELSE 0 END), 0),
    COALESCE(SUM(CASE WHEN accepted != 0 AND is_wake != 0 THEN 1 ELSE 0 END), 0),
    COALESCE(SUM(CASE WHEN accepted != 0 AND is_task != 0 THEN 1 ELSE 0 END), 0)
FROM tagged_send_outcomes
