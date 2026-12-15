-- name: list_agent_metrics
SELECT agent_id, lines_written, tokens_used, tokens_cached, provider_calls, output_chars, updated_at
FROM agent_metrics
ORDER BY agent_id

-- name: upsert_agent_metrics
INSERT INTO agent_metrics(
    agent_id, lines_written, tokens_used, tokens_cached, provider_calls, output_chars, updated_at
) VALUES (?, ?, ?, ?, 1, ?, ?)
ON CONFLICT(agent_id) DO UPDATE SET
    lines_written = lines_written + excluded.lines_written,
    tokens_used = tokens_used + excluded.tokens_used,
    tokens_cached = tokens_cached + excluded.tokens_cached,
    provider_calls = provider_calls + 1,
    output_chars = output_chars + excluded.output_chars,
    updated_at = excluded.updated_at
