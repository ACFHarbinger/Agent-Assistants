-- name: list_quota_snapshots
SELECT id, observed_at, process_json
FROM audit_events
WHERE operation = 'quota.snapshot'
ORDER BY rowid ASC

-- name: list_provider_usage_events
SELECT id, observed_at, process_json
FROM audit_events
WHERE operation = 'provider.usage'
ORDER BY rowid ASC

-- name: list_task_handoff_evidence
SELECT to_agent, created_at
FROM messages
WHERE task_id = ? AND kind = 'handoff' AND to_agent IS NOT NULL AND to_agent != ''

-- name: list_task_wake_evidence
SELECT w.target_agent, w.created_at, m.created_at
FROM wake_requests w
JOIN messages m ON m.id = w.message_id
WHERE m.task_id = ? AND m.kind = 'handoff'
  AND m.to_agent = w.target_agent
  AND w.target_agent IS NOT NULL AND w.target_agent != ''

-- name: list_session_member_evidence
SELECT agent_id, MIN(created_at)
FROM work_session_members
WHERE session_id = ? AND agent_id != ''
GROUP BY agent_id

-- name: list_audit_events_for_claims
SELECT id, operation, observed_at, process_json
FROM audit_events
ORDER BY rowid ASC

-- name: begin_immediate
BEGIN IMMEDIATE

-- name: commit
COMMIT

-- name: rollback
ROLLBACK

-- name: list_unresolved_disagreements
SELECT process_json
FROM audit_events
WHERE operation = ? AND status != 'approved'

-- name: probe_oversight_column
SELECT oversight_role FROM agents LIMIT 1

-- name: list_reviewers
SELECT id, display_name
FROM agents
WHERE oversight_role = 'reviewer'
ORDER BY id

-- name: list_review_findings
SELECT id, process_json
FROM audit_events
WHERE operation = ?
ORDER BY rowid ASC

-- name: list_review_corrections
SELECT process_json
FROM audit_events
WHERE operation = ?
ORDER BY rowid ASC

-- name: list_work_sessions_brief
SELECT id, name, workspace_id FROM work_sessions

-- name: list_pending_gated_wakes
SELECT id, target_agent, reason, created_at
FROM wake_requests
WHERE status = 'pending' AND requires_human_gate = 1
ORDER BY created_at ASC

-- name: list_audit_events_full
SELECT id, operation, observed_at, process_json, status
FROM audit_events
ORDER BY rowid ASC

-- name: list_agents_with_oversight_role
SELECT id, display_name, oversight_role FROM agents ORDER BY id

-- name: list_agents_with_role
SELECT id, display_name, role FROM agents ORDER BY id

-- name: list_agent_budgets
SELECT agent_id, limit_units, spent_units, paused FROM agent_budgets

-- name: list_pending_gate_approvals_brief
SELECT from_agent, to_agents_json, created_at
FROM pending_gate_approvals
WHERE status = 'pending'
ORDER BY created_at ASC

-- name: list_harness_registrations
SELECT harness, workspace, disk_session_id, mode, state
FROM harness_session_registrations
ORDER BY harness, workspace
