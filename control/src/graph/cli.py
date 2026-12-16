"""Command-line interface: rgraph <command>."""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

from common.paths import data_root

from .arxiv import fetch_arxiv_metadata, paper_node_from_metadata
from .graph import ResearchGraph
from .retrieval import HybridGraphRetriever, KeywordGraphRetriever
from .schema import Edge, EdgeType, GraphError, Node, NodeType, Provenance, Status
from .seed import seed
from .storage import write_graph
from .viz import to_dot, to_mermaid


def _prov(args: argparse.Namespace) -> Provenance:
    return Provenance(added_by=args.by, source=args.source_link)


def _print_node(n: Node, indent: str = "") -> None:
    print(f"{indent}{n.id}  [{n.type}]  {n.title}  ({n.status})")
    if n.summary:
        s = n.summary if len(n.summary) <= 240 else n.summary[:237] + "..."
        print(f"{indent}  {s}")


def cmd_add_node(g: ResearchGraph, a: argparse.Namespace) -> int:
    attrs = dict(kv.split("=", 1) for kv in a.attr)
    for k, v in list(attrs.items()):
        if v.startswith("["):
            attrs[k] = json.loads(v)
    node = Node(
        id=a.id or "",
        type=NodeType(a.type),
        title=a.title,
        summary=a.summary or "",
        status=Status(a.status),
        tags=a.tag or [],
        attrs=attrs,
        provenance=_prov(a),
    )
    g.add_node(node)
    print(node.id)
    return 0


def cmd_update_node(g: ResearchGraph, a: argparse.Namespace) -> int:
    attrs = dict(kv.split("=", 1) for kv in a.attr) if a.attr else None
    n = g.update_node(
        a.id,
        title=a.title,
        summary=a.summary,
        status=Status(a.status) if a.status else None,
        tags=a.tag,
        attrs=attrs,
    )
    _print_node(n)
    return 0


def cmd_add_edge(g: ResearchGraph, a: argparse.Namespace) -> int:
    e = g.link(EdgeType(a.type), a.source, a.target, _prov(a), note=a.note or "")
    print(e.id)
    return 0


def cmd_show(g: ResearchGraph, a: argparse.Namespace) -> int:
    nb = g.neighborhood(a.id, depth=a.depth)
    n = nb.center
    print(f"{n.id}  [{n.type}]  {n.title}  ({n.status})")
    if n.summary:
        print(f"  summary: {n.summary}")
    if n.tags:
        print(f"  tags: {', '.join(n.tags)}")
    if n.attrs:
        print(f"  attrs: {json.dumps(n.attrs, ensure_ascii=False)}")
    p = n.provenance
    print(f"  provenance: {p.added_by} @ {p.added_at.isoformat()}  {p.source}")
    print(f"  neighbourhood (depth {a.depth}):")
    for e in nb.edges:
        direction = "->" if e.source == a.id else ("<-" if e.target == a.id else "  ")
        other = e.target if e.source == a.id else e.source
        if a.id not in (e.source, e.target):
            print(f"    {e.source} -[{e.type}]-> {e.target}")
            continue
        print(f'    {direction} [{e.type}] {other}  "{g.get_node(other).title}"')
    return 0


def cmd_query(g: ResearchGraph, a: argparse.Namespace) -> int:
    for n in g.query(node_type=a.type, text=a.text, tag=a.tag, status=a.status):
        _print_node(n)
    return 0


def cmd_path(g: ResearchGraph, a: argparse.Namespace) -> int:
    p = g.path(a.source, a.target, directed=a.directed)
    if p is None:
        print("no path")
        return 1
    print(" -> ".join(p))
    return 0


def cmd_evidence(g: ResearchGraph, a: argparse.Namespace) -> int:
    ev = g.evidence(a.id)
    print(f'{ev.target.id}  "{ev.target.title}"')
    for label, items in (
        ("supports", ev.supports),
        ("refutes", ev.refutes),
        ("contradicts", ev.contradicts),
    ):
        print(f"  {label}: {len(items)}")
        for e, n in items:
            note = f"  ({e.note})" if e.note else ""
            print(f'    - {n.id}  "{n.title}"{note}')
    return 0


def cmd_export(g: ResearchGraph, a: argparse.Namespace) -> int:
    if a.node:
        nb = g.neighborhood(a.node, depth=a.depth)
        nodes, edges = nb.nodes, nb.edges
    else:
        nodes, edges = g.nodes(), g.edges()
    if a.format == "mermaid":
        out = to_mermaid(nodes, edges)
    elif a.format == "dot":
        out = to_dot(nodes, edges)
    else:
        if not a.output:
            print(f"--format {a.format} needs -o/--output", file=sys.stderr)
            return 2
        write_graph(a.output, nodes, edges, format=a.format)
        print(a.output)
        return 0
    if a.output:
        Path(a.output).write_text(out, encoding="utf-8")
        print(a.output)
    else:
        print(out, end="")
    return 0


def cmd_import(g: ResearchGraph, a: argparse.Namespace) -> int:
    g.import_json(a.input, replace=a.replace, format=a.format)
    print(f"imported {len(g.nodes())} nodes, {len(g.edges())} edges")
    return 0


def cmd_arxiv(g: ResearchGraph, a: argparse.Namespace) -> int:
    meta = fetch_arxiv_metadata(a.arxiv_id)
    node = paper_node_from_metadata(meta, a.by, tags=a.tag or [])
    g.upsert_node(node)
    _print_node(g.get_node(node.id))
    return 0


def cmd_seed(g: ResearchGraph, a: argparse.Namespace) -> int:
    ids = seed(g, added_by=a.by, online=not a.offline)
    for k, v in ids.items():
        print(f"{k:18s} {v}")
    return 0


def _print_hits(hits: list, *, as_json: bool) -> None:
    if as_json:
        print(json.dumps([h.__dict__ for h in hits], ensure_ascii=False, indent=2))
        return
    for h in hits:
        print(f"{h.score:7.4f}  {h.node_id}  [{h.node_type}]  {h.title}")


def cmd_search(g: ResearchGraph, a: argparse.Namespace) -> int:
    node_types = {NodeType(t) for t in a.type} if a.type else None
    if a.mode == "keyword":
        retriever = KeywordGraphRetriever(g)
    else:
        retriever = HybridGraphRetriever(g)
    hits = retriever.search(a.query, limit=a.limit, node_types=node_types)
    _print_hits(hits, as_json=a.json)
    return 0


def cmd_gaps(g: ResearchGraph, a: argparse.Namespace) -> int:
    hits = g.gaps(a.kind)
    if a.json:
        print(
            json.dumps(
                [h.__dict__ for h in hits],
                ensure_ascii=False,
                indent=2,
            )
        )
        return 0
    for h in hits:
        peer = f"  ↔  {h.peer_id}  {h.peer_title}" if h.peer_id else ""
        print(f"{h.kind:20s}  {h.node_id}  {h.title}{peer}")
        print(f"  {h.detail}")
    return 0


def cmd_reindex(g: ResearchGraph, a: argparse.Namespace) -> int:
    count = g.reindex()
    print(count)
    return 0


def _print_consolidation(item) -> None:
    print(f"{item.id}  {item.kind}  {item.status}  by {item.proposed_by}")
    print(json.dumps(item.payload, ensure_ascii=False, sort_keys=True))


def cmd_consolidation(g: ResearchGraph, a: argparse.Namespace) -> int:
    q = g.consolidation
    if a.action == "list":
        for item in q.list_items(status=a.status):
            _print_consolidation(item)
        return 0
    if a.action == "approve":
        if not a.id or not a.reviewer:
            raise ValueError("approve needs item id and --reviewer")
        item = q.approve(a.id, a.reviewer, g)
        _print_consolidation(item)
        return 0
    if a.action == "reject":
        if not a.id or not a.reviewer:
            raise ValueError("reject needs item id and --reviewer")
        item = q.reject(a.id, a.reviewer, a.note or "")
        _print_consolidation(item)
        return 0
    raise ValueError(f"unknown consolidation action {a.action!r}")


def cmd_propose_merge(g: ResearchGraph, a: argparse.Namespace) -> int:
    item = g.consolidation.propose_merge(
        canonical_id=a.canonical,
        duplicate_id=a.duplicate,
        proposed_by=a.by,
        note=a.note or "",
    )
    print(item.id)
    return 0


def cmd_propose_edge(g: ResearchGraph, a: argparse.Namespace) -> int:
    edge = Edge(
        type=EdgeType(a.type),
        source=a.source,
        target=a.target,
        note=a.note or "",
        provenance=Provenance(added_by=a.by, source=a.source_link),
    )
    item = g.consolidation.propose_edge(edge, a.by)
    print(item.id)
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="rgraph", description="Research graph (T2 semantic memory)")
    p.add_argument(
        "--db",
        default=os.environ.get("RGRAPH_DB") or str(data_root() / "research" / "graph.sqlite"),
        help="SQLite file (env RGRAPH_DB)",
    )
    sub = p.add_subparsers(dest="cmd", required=True)

    def prov(sp: argparse.ArgumentParser, source_flag: str = "--source-link") -> None:
        sp.add_argument("--by", required=True, help="who added it (agent name)")
        sp.add_argument(
            source_flag, dest="source_link", required=True, help="provenance source link"
        )

    types = [t.value for t in NodeType]
    etypes = [t.value for t in EdgeType]

    s = sub.add_parser("add-node")
    prov(s)
    s.add_argument("type", choices=types)
    s.add_argument("title")
    s.add_argument("--id")
    s.add_argument("--summary")
    s.add_argument("--status", default="active", choices=[x.value for x in Status])
    s.add_argument("--tag", action="append")
    s.add_argument(
        "--attr", action="append", default=[], help="key=value; value may be a JSON list"
    )
    s.set_defaults(fn=cmd_add_node)

    s = sub.add_parser("update-node")
    s.add_argument("id")
    s.add_argument("--title")
    s.add_argument("--summary")
    s.add_argument("--status", choices=[x.value for x in Status])
    s.add_argument("--tag", action="append")
    s.add_argument("--attr", action="append")
    s.set_defaults(fn=cmd_update_node)

    s = sub.add_parser("add-edge")
    prov(s, source_flag="--prov-source")
    s.add_argument("type", choices=etypes)
    s.add_argument("source")
    s.add_argument("target")
    s.add_argument("--note")
    s.set_defaults(fn=cmd_add_edge)

    s = sub.add_parser("show")
    s.add_argument("id")
    s.add_argument("--depth", type=int, default=1)
    s.set_defaults(fn=cmd_show)
    s = sub.add_parser("query")
    s.add_argument("--type", choices=types)
    s.add_argument("--text")
    s.add_argument("--tag")
    s.add_argument("--status")
    s.set_defaults(fn=cmd_query)
    s = sub.add_parser("path")
    s.add_argument("source")
    s.add_argument("target")
    s.add_argument("--directed", action="store_true")
    s.set_defaults(fn=cmd_path)
    s = sub.add_parser("evidence", help="what supports, refutes or contradicts a node")
    s.add_argument("id")
    s.set_defaults(fn=cmd_evidence)

    s = sub.add_parser("export")
    s.add_argument("--format", choices=["mermaid", "dot", "json", "jsonl"], default="mermaid")
    s.add_argument("--node", help="export the neighbourhood of this node only")
    s.add_argument("--depth", type=int, default=1)
    s.add_argument("-o", "--output")
    s.set_defaults(fn=cmd_export)

    s = sub.add_parser("import")
    s.add_argument("input")
    s.add_argument("--format", choices=["json", "jsonl"], help="default: infer from file extension")
    s.add_argument("--replace", action="store_true")
    s.set_defaults(fn=cmd_import)

    s = sub.add_parser("arxiv", help="add a Paper node from an arXiv id")
    s.add_argument("arxiv_id")
    s.add_argument("--by", required=True)
    s.add_argument("--tag", action="append")
    s.set_defaults(fn=cmd_arxiv)

    s = sub.add_parser("seed", help="seed with the two memory papers and the agent memory idea")
    s.add_argument("--by", default="rogue-play-cross")
    s.add_argument("--offline", action="store_true")
    s.set_defaults(fn=cmd_seed)

    s = sub.add_parser("search", help="hybrid FTS5 + embedding search (default) or keyword overlap")
    s.add_argument("query")
    s.add_argument("--limit", type=int, default=10)
    s.add_argument("--mode", choices=["hybrid", "keyword"], default="hybrid")
    s.add_argument("--type", action="append", choices=types, help="filter to node type (repeatable)")
    s.add_argument("--json", action="store_true")
    s.set_defaults(fn=cmd_search)

    s = sub.add_parser("gaps", help="research gap report")
    s.add_argument(
        "--kind",
        choices=["method_dataset", "claim_no_evidence", "paper_no_followup"],
    )
    s.add_argument("--json", action="store_true")
    s.set_defaults(fn=cmd_gaps)

    s = sub.add_parser("reindex", help="rebuild FTS5 and embedding index from nodes")
    s.set_defaults(fn=cmd_reindex)

    s = sub.add_parser("consolidation", help="list, approve, or reject pending merge/edge proposals")
    s.add_argument("action", choices=["list", "approve", "reject"])
    s.add_argument("id", nargs="?", help="queue item id (approve/reject)")
    s.add_argument("--status", choices=["pending", "approved", "rejected"], default="pending")
    s.add_argument("--reviewer", help="who approved or rejected (approve/reject)")
    s.add_argument("--note", default="")
    s.set_defaults(fn=cmd_consolidation)

    s = sub.add_parser("propose-merge", help="queue a node merge for human approval")
    s.add_argument("canonical")
    s.add_argument("duplicate")
    s.add_argument("--by", required=True)
    s.add_argument("--note", default="")
    s.set_defaults(fn=cmd_propose_merge)

    s = sub.add_parser("propose-edge", help="queue an edge for human approval")
    prov(s)
    s.add_argument("type", choices=etypes)
    s.add_argument("source")
    s.add_argument("target")
    s.add_argument("--note", default="")
    s.set_defaults(fn=cmd_propose_edge)
    return p


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    g = ResearchGraph(args.db)
    try:
        return args.fn(g, args)
    except (GraphError, KeyError, ValueError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    finally:
        g.store.close()


if __name__ == "__main__":
    sys.exit(main())
