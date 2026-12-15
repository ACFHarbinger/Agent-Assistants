-- name: upsert_agent
INSERT INTO agents (id, display_name, created_at, custom_display_name)
VALUES (:id, :name, :now, 0)
ON CONFLICT(id) DO UPDATE SET
    display_name = CASE
        WHEN agents.custom_display_name = 1 THEN agents.display_name
        WHEN :name = agents.id THEN agents.display_name
        WHEN agents.display_name = agents.id THEN :name
        ELSE :name
    END

-- name: upsert_card
INSERT INTO agents (id, display_name, created_at, card_json, custom_display_name)
VALUES (:id, :name, :now, :card, 0)
ON CONFLICT(id) DO UPDATE SET
    display_name = CASE
        WHEN agents.custom_display_name = 1 THEN agents.display_name
        ELSE :name
    END,
    card_json = :card

-- name: list_agents
SELECT id, display_name, created_at, card_json, team_member, avatar_attachment_id, role,
       custom_display_name, animated_avatar, vtuber_character, oversight_role
FROM agents
ORDER BY id ASC

-- name: set_display_name
UPDATE agents SET display_name = ?, custom_display_name = 1 WHERE id = ?

-- name: set_role
UPDATE agents SET role = ? WHERE id = ?

-- name: register_agent
INSERT INTO agents (id, display_name, created_at, custom_display_name) VALUES (?, ?, ?, 1)
