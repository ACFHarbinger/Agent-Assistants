"""SQLite storage and a git-friendly JSON export."""

from __future__ import annotations

import json
import sqlite3
from collections.abc import Sequence
from pathlib import Path

from src.agents.store._sql import load_sql

from .embeddings import cosine, embed_text, node_document, pack_vector, unpack_vector
from .schema import Edge, GraphError, Node, NodeType, check_edge_rule

_SQL = load_sql("storage", Path(__file__).resolve().parent / "sql")


class SQLiteStore:
    def __init__(self, path: str | Path = ":memory:") -> None:
        self.path = str(path)
        if self.path != ":memory:":
            Path(self.path).parent.mkdir(parents=True, exist_ok=True)
        self.conn = sqlite3.connect(self.path)
        self.conn.execute(_SQL["pragma_foreign_keys"])
        self.conn.executescript(_SQL["schema"])
        self.conn.executescript(_SQL["search_schema"])
        self._embed_dims = 64

    def close(self) -> None:
        self.conn.close()

    # --- nodes ---
    def put_node(self, node: Node) -> None:
        with self.conn:
            self._write_node(node)

    def _write_node(self, node: Node) -> None:
        cursor = self.conn.execute(
            _SQL["upsert_node"],
            (
                node.id,
                node.type.value,
                node.title,
                node.summary,
                node.status.value,
                json.dumps(sorted(node.tags)),
                node.model_dump_json(),
            ),
        )

        if cursor.rowcount == 0:
            raise GraphError(f"node type changed for {node.id}")
        self._index_node(node)

    # --- search index ---
    def _index_node(self, node: Node) -> None:
        doc = node_document(node.title, node.summary, node.tags, node.attrs)
        self.conn.execute(_SQL["delete_node_fts"], (node.id,))
        self.conn.execute(_SQL["insert_node_fts"], (node.id, doc))
        vec = embed_text(doc, dims=self._embed_dims)
        self.conn.execute(
            _SQL["upsert_node_vector"], (node.id, self._embed_dims, pack_vector(vec))
        )

    def reindex_all(self) -> int:
        """Rebuild FTS and embedding rows from nodes (after bulk import)."""
        self.conn.execute(_SQL["clear_nodes_fts"])
        self.conn.execute(_SQL["clear_node_vectors"])
        nodes = self.all_nodes()
        for node in nodes:
            self._index_node(node)
        self.conn.commit()
        return len(nodes)

    def fts_search(self, query: str, *, limit: int = 20) -> list[tuple[str, float]]:
        # Each word becomes a quoted phrase, so MATCH reads no operators or column filters in it.
        needle = " ".join('"' + word.replace('"', '""') + '"' for word in query.split())
        if not needle:
            return []
        rows = self.conn.execute(_SQL["fts_search"], (needle, limit)).fetchall()
        # bm25 rank is negative (smaller is better); flip to a positive score
        return [(r[0], float(-r[1])) for r in rows]

    def embedding_search(self, query: str, *, limit: int = 20) -> list[tuple[str, float]]:
        q = embed_text(query, dims=self._embed_dims)
        scored: list[tuple[float, str]] = []
        for node_id, _dims, blob in self.conn.execute(_SQL["all_node_vectors"]).fetchall():
            sim = cosine(q, unpack_vector(blob))
            if sim > 0:
                scored.append((sim, node_id))
        scored.sort(key=lambda s: (-s[0], s[1]))
        return [(nid, score) for score, nid in scored[:limit]]

    def get_node(self, node_id: str) -> Node | None:
        row = self.conn.execute(_SQL["get_node"], (node_id,)).fetchone()
        return Node.model_validate_json(row[0]) if row else None

    def all_nodes(self, node_type: NodeType | None = None) -> list[Node]:
        if node_type is None:
            rows = self.conn.execute(_SQL["all_nodes"]).fetchall()
        else:
            rows = self.conn.execute(_SQL["all_nodes_by_type"], (node_type.value,)).fetchall()
        return [Node.model_validate_json(r[0]) for r in rows]

    def delete_node(self, node_id: str) -> None:
        self.conn.execute(_SQL["delete_node_edges"], (node_id, node_id))
        self.conn.execute(_SQL["delete_node_fts"], (node_id,))
        self.conn.execute(_SQL["delete_node_vector"], (node_id,))
        self.conn.execute(_SQL["delete_node"], (node_id,))
        self.conn.commit()

    # --- edges ---
    def put_edge(self, edge: Edge) -> None:
        with self.conn:
            self._write_edge(edge)

    def _write_edge(self, edge: Edge) -> None:
        self.conn.execute(
            _SQL["upsert_edge"],
            (edge.id, edge.type.value, edge.source, edge.target, edge.model_dump_json()),
        )

    def get_edge(self, edge_id: str) -> Edge | None:
        row = self.conn.execute(_SQL["get_edge"], (edge_id,)).fetchone()
        return Edge.model_validate_json(row[0]) if row else None

    def all_edges(self) -> list[Edge]:
        rows = self.conn.execute(_SQL["all_edges"]).fetchall()
        return [Edge.model_validate_json(r[0]) for r in rows]

    def edges_of(self, node_id: str) -> list[Edge]:
        rows = self.conn.execute(_SQL["edges_of"], (node_id, node_id)).fetchall()
        return [Edge.model_validate_json(r[0]) for r in rows]

    def delete_edge(self, edge_id: str) -> None:
        self.conn.execute(_SQL["delete_edge"], (edge_id,))
        self.conn.commit()


# --- JSON export (one file, sorted keys, one record per line-block; diffs cleanly) ---


def export_json(store: SQLiteStore, path: str | Path) -> None:
    write_graph(path, store.all_nodes(), store.all_edges(), format="json")


def write_graph(
    path: str | Path, nodes: Sequence[Node], edges: Sequence[Edge], *, format: str
) -> None:
    records = {
        "nodes": [n.model_dump(mode="json") for n in nodes],
        "edges": [e.model_dump(mode="json") for e in edges],
    }
    if format == "jsonl":
        text = "".join(
            json.dumps({kind: row}, sort_keys=True, ensure_ascii=False) + "\n"
            for kind, rows in (("node", records["nodes"]), ("edge", records["edges"]))
            for row in rows
        )
    elif format == "json":
        text = _dumps_record_lines(records)
    else:
        raise ValueError(f"unknown graph format: {format}")
    Path(path).write_text(text, encoding="utf-8")


def _read_graph(path: Path, format: str) -> tuple[list[Node], list[Edge]]:
    if format == "jsonl":
        rows = {"node": [], "edge": []}
        with path.open(encoding="utf-8") as source:
            for lineno, line in enumerate(source, 1):
                if not line.strip():
                    continue
                record = json.loads(line)
                if (
                    not isinstance(record, dict)
                    or len(record) != 1
                    or not record.keys() <= rows.keys()
                ):
                    raise ValueError(f"expected a node or edge record at line {lineno}")
                kind, value = next(iter(record.items()))
                rows[kind].append(value)
        nodes, edges = rows["node"], rows["edge"]
    elif format == "json":
        record = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(record, dict) or not {"nodes", "edges"} <= record.keys():
            raise ValueError("expected graph JSON containing nodes and edges")
        nodes, edges = record["nodes"], record["edges"]
        if not isinstance(nodes, list) or not isinstance(edges, list):
            raise ValueError("nodes and edges must be arrays")
    else:
        raise ValueError(f"unknown graph format: {format}")
    return [Node.model_validate(n) for n in nodes], [Edge.model_validate(e) for e in edges]


def import_json(
    store: SQLiteStore, path: str | Path, replace: bool = False, *, format: str | None = None
) -> None:
    source = Path(path)
    nodes, edges = _read_graph(source, format or ("jsonl" if source.suffix == ".jsonl" else "json"))
    with store.conn:
        if replace:
            store.conn.execute(_SQL["clear_edges"])
            store.conn.execute(_SQL["clear_nodes"])
            store.conn.execute(_SQL["clear_nodes_fts"])
            store.conn.execute(_SQL["clear_node_vectors"])
        for node in nodes:
            store._write_node(node)
        for edge in edges:
            src, dst = store.get_node(edge.source), store.get_node(edge.target)
            if src is None or dst is None:
                raise ValueError(f"missing endpoint for edge {edge.id}")
            check_edge_rule(edge.type, src.type, dst.type)
            store._write_edge(edge)


def _dumps_record_lines(payload: dict) -> str:
    """Pretty JSON with each node/edge record on its own line, so git diffs are per-record."""

    def records(items: list[dict]) -> str:
        return ",\n".join("    " + json.dumps(i, sort_keys=True, ensure_ascii=False) for i in items)

    nodes = records(payload["nodes"])
    edges = records(payload["edges"])
    out = "{\n"
    out += '  "nodes": [\n' + nodes + ("\n" if nodes else "") + "  ],\n"
    out += '  "edges": [\n' + edges + ("\n" if edges else "") + "  ]\n"
    out += "}\n"
    return out
