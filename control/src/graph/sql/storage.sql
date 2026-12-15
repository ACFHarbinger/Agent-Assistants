-- name: pragma_foreign_keys
PRAGMA foreign_keys = ON

-- name: schema
CREATE TABLE IF NOT EXISTS nodes (
    id TEXT PRIMARY KEY,
    type TEXT NOT NULL,
    title TEXT NOT NULL,
    summary TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL,
    tags TEXT NOT NULL DEFAULT '[]',
    data TEXT NOT NULL
);
CREATE TABLE IF NOT EXISTS edges (
    id TEXT PRIMARY KEY,
    type TEXT NOT NULL,
    source TEXT NOT NULL REFERENCES nodes(id),
    target TEXT NOT NULL REFERENCES nodes(id),
    data TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_edges_source ON edges(source);
CREATE INDEX IF NOT EXISTS idx_edges_target ON edges(target);
CREATE INDEX IF NOT EXISTS idx_nodes_type ON nodes(type);

-- name: upsert_node
INSERT INTO nodes (id, type, title, summary, status, tags, data)
VALUES (?, ?, ?, ?, ?, ?, ?)
ON CONFLICT(id) DO UPDATE SET
    title = excluded.title,
    summary = excluded.summary,
    status = excluded.status,
    tags = excluded.tags,
    data = excluded.data
WHERE nodes.type = excluded.type

-- name: get_node
SELECT data FROM nodes WHERE id = ?

-- name: all_nodes
SELECT data FROM nodes ORDER BY id

-- name: all_nodes_by_type
SELECT data FROM nodes WHERE type = ? ORDER BY id

-- name: delete_node_edges
DELETE FROM edges WHERE source = ? OR target = ?

-- name: delete_node
DELETE FROM nodes WHERE id = ?

-- name: upsert_edge
INSERT OR REPLACE INTO edges (id, type, source, target, data) VALUES (?, ?, ?, ?, ?)

-- name: get_edge
SELECT data FROM edges WHERE id = ?

-- name: all_edges
SELECT data FROM edges ORDER BY source, type, target

-- name: edges_of
SELECT data FROM edges WHERE source = ? OR target = ? ORDER BY type, source, target

-- name: delete_edge
DELETE FROM edges WHERE id = ?

-- name: clear_edges
DELETE FROM edges

-- name: clear_nodes
DELETE FROM nodes
