-- name: get_session
SELECT harness, workspace, disk_session_id, leader_socket, registered_at, mode, state,
       managed_pid, writer_owner, writer_acquired_at
FROM harness_session_registrations
WHERE harness = ? AND workspace = ?

-- name: list_sessions
SELECT harness, workspace, disk_session_id, leader_socket, registered_at, mode, state,
       managed_pid, writer_owner, writer_acquired_at
FROM harness_session_registrations
ORDER BY registered_at DESC

-- name: register_session
INSERT INTO harness_session_registrations(
    harness, workspace, disk_session_id, leader_socket, registered_at
) VALUES (?, ?, ?, ?, ?)
ON CONFLICT(harness, workspace) DO UPDATE SET
    disk_session_id = excluded.disk_session_id,
    leader_socket = excluded.leader_socket,
    registered_at = excluded.registered_at,
    mode = 'observed',
    state = 'ready',
    managed_pid = NULL,
    writer_owner = NULL,
    writer_acquired_at = NULL

-- name: mark_managed_ready
UPDATE harness_session_registrations
SET mode = 'managed', state = 'ready', managed_pid = ?
WHERE harness = ? AND workspace = ?

-- name: mark_managed_with_state
UPDATE harness_session_registrations
SET mode = 'managed', state = ?, managed_pid = ?
WHERE harness = ? AND workspace = ?

-- name: mark_stopped
UPDATE harness_session_registrations
SET state = 'stopped', managed_pid = NULL, writer_owner = NULL, writer_acquired_at = NULL
WHERE harness = ? AND workspace = ?

-- name: finish_managed_process
UPDATE harness_session_registrations
SET state = ?, managed_pid = NULL, writer_owner = NULL, writer_acquired_at = NULL
WHERE harness = ? AND workspace = ? AND mode = 'managed' AND managed_pid = ?

-- name: update_managed_disk_session_id
UPDATE harness_session_registrations
SET disk_session_id = ?, managed_pid = NULL
WHERE harness = ? AND workspace = ? AND mode = 'managed'

-- name: acquire_writer
UPDATE harness_session_registrations
SET writer_owner = ?, writer_acquired_at = ?, state = 'busy'
WHERE harness = ? AND workspace = ? AND mode = 'managed' AND writer_owner IS NULL

-- name: release_writer
UPDATE harness_session_registrations
SET writer_owner = NULL, writer_acquired_at = NULL, state = ?
WHERE harness = ? AND workspace = ? AND writer_owner = ?
