-- name: pending_wake_messages
SELECT id, from_agent, to_agent, subject,
       CASE WHEN id IN (SELECT message_id FROM wake_requests
                        WHERE status = 'pending' AND requires_human_gate != 0)
            THEN NULL ELSE body END
FROM messages WHERE id IN ({placeholders}) AND status = 'pending'
AND (kind IN ('wake', 'handoff') OR subject LIKE 'channel:%' OR subject LIKE 'team:%')
