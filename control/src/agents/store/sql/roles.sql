-- name: upsert_role
INSERT INTO roles(
    id, display_name, is_builtin, daily_ungated_quota, max_broadcast_recipients,
    can_archive_messages, can_update_agent_roles, can_allocate_tasks,
    responsibilities_json, created_at, updated_at
) VALUES (?1, ?2, 0, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?9)
ON CONFLICT(id) DO UPDATE SET
    display_name = excluded.display_name,
    daily_ungated_quota = excluded.daily_ungated_quota,
    max_broadcast_recipients = excluded.max_broadcast_recipients,
    can_archive_messages = excluded.can_archive_messages,
    can_update_agent_roles = excluded.can_update_agent_roles,
    can_allocate_tasks = excluded.can_allocate_tasks,
    responsibilities_json = excluded.responsibilities_json,
    updated_at = excluded.updated_at

-- name: get_role
SELECT id, display_name, is_builtin, daily_ungated_quota, max_broadcast_recipients,
       can_archive_messages, can_update_agent_roles, can_allocate_tasks, responsibilities_json,
       created_at, updated_at
FROM roles
WHERE id = ?

-- name: list_roles
SELECT id, display_name, is_builtin, daily_ungated_quota, max_broadcast_recipients,
       can_archive_messages, can_update_agent_roles, can_allocate_tasks, responsibilities_json,
       created_at, updated_at
FROM roles
ORDER BY display_name

-- name: count_role_assignees
SELECT COUNT(*) FROM agent_role_assignments WHERE role_id = ?

-- name: delete_role
DELETE FROM roles WHERE id = ?

-- name: delete_role_provider_defaults
DELETE FROM role_provider_defaults WHERE role_id = ?

-- name: assign_agent_role
INSERT OR IGNORE INTO agent_role_assignments(agent_id, role_id, assigned_at) VALUES (?, ?, ?)

-- name: unassign_agent_role
DELETE FROM agent_role_assignments WHERE agent_id = ? AND role_id = ?

-- name: list_agent_roles
SELECT r.id, r.display_name, r.is_builtin, r.daily_ungated_quota, r.max_broadcast_recipients,
       r.can_archive_messages, r.can_update_agent_roles, r.can_allocate_tasks, r.responsibilities_json,
       r.created_at, r.updated_at
FROM roles r
JOIN agent_role_assignments a ON a.role_id = r.id
WHERE a.agent_id = ?
ORDER BY r.display_name

-- name: get_provider_default
SELECT role_id FROM role_provider_defaults WHERE provider = ? AND workspace_path = ?

-- name: upsert_provider_default
INSERT INTO role_provider_defaults(provider, workspace_path, role_id) VALUES (?, ?, ?)
ON CONFLICT(provider, workspace_path) DO UPDATE SET role_id = excluded.role_id

-- name: list_provider_defaults
SELECT provider, workspace_path, role_id
FROM role_provider_defaults
ORDER BY provider, workspace_path

-- name: get_quota_used
SELECT ungated_sends_used
FROM gate_quota_usage
WHERE agent_id = ? AND usage_date = ?

-- name: record_quota_usage
INSERT INTO gate_quota_usage(agent_id, usage_date, ungated_sends_used) VALUES (?, ?, 1)
ON CONFLICT(agent_id, usage_date) DO UPDATE SET ungated_sends_used = ungated_sends_used + 1

-- name: insert_pending_approval
INSERT INTO pending_gate_approvals(
    id, subject, from_agent, to_agents_json, is_task, is_wake, body,
    workspace_path, task_id, session_id, reason, status, created_at, resolved_at
) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, 'pending', ?, NULL)

-- name: get_pending_approval
SELECT id, subject, from_agent, to_agents_json, is_task, is_wake, body,
       workspace_path, task_id, session_id, reason, status, created_at, resolved_at
FROM pending_gate_approvals
WHERE id = ?

-- name: list_pending_approvals
SELECT id, subject, from_agent, to_agents_json, is_task, is_wake, body,
       workspace_path, task_id, session_id, reason, status, created_at, resolved_at
FROM pending_gate_approvals
ORDER BY created_at DESC

-- name: list_pending_approvals_by_status
SELECT id, subject, from_agent, to_agents_json, is_task, is_wake, body,
       workspace_path, task_id, session_id, reason, status, created_at, resolved_at
FROM pending_gate_approvals
WHERE status = ?
ORDER BY created_at DESC

-- name: resolve_pending_approval
UPDATE pending_gate_approvals SET status = ?, resolved_at = ? WHERE id = ?
