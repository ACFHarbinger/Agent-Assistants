"""Research-gap queries over a typed graph."""

from __future__ import annotations

from dataclasses import dataclass
from typing import TYPE_CHECKING

from .schema import EdgeType, NodeType

if TYPE_CHECKING:
    from .graph import ResearchGraph

_CLAIM_TYPES = {NodeType.IDEA, NodeType.DECISION, NodeType.METHOD}
_EVIDENCE_TYPES = {NodeType.RESULT, NodeType.EXPERIMENT, NodeType.PAPER}


@dataclass(frozen=True)
class GapHit:
    kind: str
    node_id: str
    title: str
    detail: str
    peer_id: str | None = None
    peer_title: str | None = None


def _method_evaluates_dataset(graph: ResearchGraph, method_id: str, dataset_id: str) -> bool:
    for e in graph.store.edges_of(method_id):
        if e.type is EdgeType.EVALUATES_ON and e.source == method_id and e.target == dataset_id:
            return True
    for e in graph.edges():
        if e.type is not EdgeType.IMPLEMENTS or e.target != method_id:
            continue
        for e2 in graph.store.edges_of(e.source):
            if (
                e2.type is EdgeType.EVALUATES_ON
                and e2.source == e.source
                and e2.target == dataset_id
            ):
                return True
    return False


def methods_never_on_dataset(graph: ResearchGraph) -> list[GapHit]:
    methods = graph.nodes(NodeType.METHOD)
    datasets = graph.nodes(NodeType.DATASET)
    out: list[GapHit] = []
    for m in methods:
        for d in datasets:
            if _method_evaluates_dataset(graph, m.id, d.id):
                continue
            out.append(
                GapHit(
                    kind="method_dataset",
                    node_id=m.id,
                    title=m.title,
                    detail="method has no evaluates_on edge (direct or via experiment/run) to this dataset",
                    peer_id=d.id,
                    peer_title=d.title,
                )
            )
    return sorted(out, key=lambda g: (g.node_id, g.peer_id or ""))


def claims_without_evidence(graph: ResearchGraph) -> list[GapHit]:
    out: list[GapHit] = []
    for n in graph.nodes():
        if n.type not in _CLAIM_TYPES:
            continue
        has = False
        for e in graph.store.edges_of(n.id):
            if e.target != n.id:
                continue
            if e.type not in (EdgeType.SUPPORTS, EdgeType.REFUTES):
                continue
            src = graph.get_node(e.source)
            if src.type in _EVIDENCE_TYPES:
                has = True
                break
        if not has:
            out.append(
                GapHit(
                    kind="claim_no_evidence",
                    node_id=n.id,
                    title=n.title,
                    detail=f"{n.type.value} has no incoming supports/refutes from Paper, Experiment, or Result",
                )
            )
    return sorted(out, key=lambda g: g.node_id)


def papers_without_followups(graph: ResearchGraph) -> list[GapHit]:
    out: list[GapHit] = []
    for paper in graph.nodes(NodeType.PAPER):
        cited_by = [
            e
            for e in graph.edges()
            if e.type is EdgeType.CITES and e.target == paper.id and e.source != paper.id
        ]
        inspired = [
            e
            for e in graph.edges()
            if e.type is EdgeType.INSPIRED_BY and e.target == paper.id
        ]
        builds = [
            e
            for e in graph.edges()
            if e.type is EdgeType.BUILDS_ON and e.target == paper.id
        ]
        if cited_by or inspired or builds:
            continue
        out.append(
            GapHit(
                kind="paper_no_followup",
                node_id=paper.id,
                title=paper.title,
                detail="no other paper cites it and nothing builds_on or inspired_by it in the graph",
            )
        )
    return sorted(out, key=lambda g: g.node_id)


def all_gaps(graph: ResearchGraph, *, kind: str | None = None) -> list[GapHit]:
    buckets = {
        "method_dataset": methods_never_on_dataset,
        "claim_no_evidence": claims_without_evidence,
        "paper_no_followup": papers_without_followups,
    }
    if kind:
        return buckets[kind](graph)
    return (
        methods_never_on_dataset(graph)
        + claims_without_evidence(graph)
        + papers_without_followups(graph)
    )
