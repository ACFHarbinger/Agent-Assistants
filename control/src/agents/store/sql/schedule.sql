-- name: quarantine_schedule
UPDATE scheduled_tasks
SET status = 'failed', next_fire_at = NULL, updated_at = ?
WHERE id = ? AND status IN ('scheduled', 'active')

-- name: get_scheduled_task
SELECT id, name, instruction, target_json, workspace, fire_at, repeat_interval_secs,
       response_timeout_secs, gate_criteria_json, gate_combinator, budget_json, max_attempts,
       deadline, status, created_by, created_at, updated_at, last_fired_at, next_fire_at,
       token_baseline_json, attempts, handoff_metadata_json, context_filter
FROM scheduled_tasks
WHERE id = ?

-- name: list_scheduled_tasks
SELECT id, name, instruction, target_json, workspace, fire_at, repeat_interval_secs,
       response_timeout_secs, gate_criteria_json, gate_combinator, budget_json, max_attempts,
       deadline, status, created_by, created_at, updated_at, last_fired_at, next_fire_at,
       token_baseline_json, attempts, handoff_metadata_json, context_filter
FROM scheduled_tasks
ORDER BY created_at DESC

-- name: list_live_scheduled_tasks
SELECT id, name, instruction, target_json, workspace, fire_at, repeat_interval_secs,
       response_timeout_secs, gate_criteria_json, gate_combinator, budget_json, max_attempts,
       deadline, status, created_by, created_at, updated_at, last_fired_at, next_fire_at,
       token_baseline_json, attempts, handoff_metadata_json, context_filter
FROM scheduled_tasks
WHERE status IN ('scheduled', 'active') AND next_fire_at IS NOT NULL

-- name: insert_scheduled_task
INSERT INTO scheduled_tasks(
    id, name, instruction, target_json, workspace, fire_at,
    repeat_interval_secs, response_timeout_secs, gate_criteria_json, gate_combinator, budget_json,
    max_attempts, deadline, status, created_by, created_at, updated_at, last_fired_at, next_fire_at,
    token_baseline_json, attempts, handoff_metadata_json, context_filter
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 'scheduled', ?, ?, ?, NULL, ?, ?, 0, ?, ?)

-- name: cancel_scheduled_task
UPDATE scheduled_tasks
SET status = 'cancelled', next_fire_at = NULL, updated_at = ?
WHERE id = ? AND status IN ('scheduled', 'active', 'paused')

-- name: transition_live_schedule
UPDATE scheduled_tasks
SET status = ?, next_fire_at = ?, updated_at = ?
WHERE id = ? AND status IN ('scheduled', 'active')

-- name: transition_live_schedule_with_attempts
UPDATE scheduled_tasks
SET status = ?, next_fire_at = ?, updated_at = ?
WHERE id = ? AND status IN ('scheduled', 'active') AND attempts = ?
