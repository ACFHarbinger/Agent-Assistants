-- name: get_meta
SELECT value FROM meta WHERE key = ?

-- name: set_meta
INSERT OR REPLACE INTO meta(key, value) VALUES (?, ?)

-- name: reset_team_roster_human_only
UPDATE agents SET team_member = CASE WHEN id = 'human' THEN 1 ELSE 0 END

-- name: count_legacy_team_members
SELECT COUNT(*) FROM agents
WHERE team_member = 1 AND id IN ('human', 'claude', 'chat', 'gemini', 'grok')

-- name: count_custom_team_members
SELECT COUNT(*) FROM agents
WHERE team_member = 1 AND id NOT IN ('human', 'claude', 'chat', 'gemini', 'grok')

-- name: insert_default_channel
INSERT OR IGNORE INTO chat_channels(id, name, topic, builtin, created_at, deleted_at)
VALUES (?, ?, ?, 1, ?, NULL)

-- name: get_role_builtin
SELECT is_builtin FROM roles WHERE id = ?

-- name: assign_agent_role
INSERT OR IGNORE INTO agent_role_assignments(agent_id, role_id, assigned_at) VALUES (?, ?, ?)

-- name: upsert_role
INSERT INTO roles(
    id, display_name, is_builtin, daily_ungated_quota, max_broadcast_recipients,
    can_archive_messages, can_update_agent_roles, can_allocate_tasks,
    responsibilities_json, created_at, updated_at
) VALUES (?, ?, 0, ?, ?, ?, ?, ?, ?, ?, ?)
ON CONFLICT(id) DO UPDATE SET
    display_name = excluded.display_name,
    daily_ungated_quota = excluded.daily_ungated_quota,
    max_broadcast_recipients = excluded.max_broadcast_recipients,
    can_archive_messages = excluded.can_archive_messages,
    can_update_agent_roles = excluded.can_update_agent_roles,
    can_allocate_tasks = excluded.can_allocate_tasks,
    responsibilities_json = excluded.responsibilities_json,
    updated_at = excluded.updated_at

-- name: insert_cto_role
INSERT INTO roles(
    id, display_name, is_builtin, daily_ungated_quota, max_broadcast_recipients,
    can_archive_messages, can_update_agent_roles, can_allocate_tasks,
    responsibilities_json, created_at, updated_at
) VALUES (?, 'CTO', 1, NULL, NULL, 1, 1, 1, '[]', ?, ?)

-- name: upsert_provider_default
INSERT INTO role_provider_defaults(provider, workspace_path, role_id) VALUES (?, ?, ?)
ON CONFLICT(provider, workspace_path) DO UPDATE SET role_id = excluded.role_id
