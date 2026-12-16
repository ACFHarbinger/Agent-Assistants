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

-- name: search_schema
CREATE VIRTUAL TABLE IF NOT EXISTS nodes_fts USING fts5(
    node_id UNINDEXED,
    doc,
    tokenize='porter unicode61'
);
CREATE TABLE IF NOT EXISTS node_vectors (
    node_id TEXT PRIMARY KEY REFERENCES nodes(id) ON DELETE CASCADE,
    dims INTEGER NOT NULL,
    vec BLOB NOT NULL
);
CREATE TABLE IF NOT EXISTS consolidation_queue (
    id TEXT PRIMARY KEY,
    kind TEXT NOT NULL,
    status TEXT NOT NULL,
    payload TEXT NOT NULL,
    proposed_by TEXT NOT NULL,
    proposed_at TEXT NOT NULL,
    reviewed_by TEXT,
    reviewed_at TEXT,
    note TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS idx_consolidation_status ON consolidation_queue(status);

-- name: delete_node_fts
DELETE FROM nodes_fts WHERE node_id = ?

-- name: insert_node_fts
INSERT INTO nodes_fts (node_id, doc) VALUES (?, ?)

-- name: upsert_node_vector
INSERT INTO node_vectors (node_id, dims, vec) VALUES (?, ?, ?)
ON CONFLICT(node_id) DO UPDATE SET dims = excluded.dims, vec = excluded.vec

-- name: delete_node_vector
DELETE FROM node_vectors WHERE node_id = ?

-- name: fts_search
SELECT node_id, bm25(nodes_fts) AS rank FROM nodes_fts
WHERE doc MATCH ? ORDER BY rank LIMIT ?

-- name: all_node_vectors
SELECT node_id, dims, vec FROM node_vectors

-- name: clear_nodes_fts
DELETE FROM nodes_fts

-- name: clear_node_vectors
DELETE FROM node_vectors
