"""FTS5 hybrid search, gap queries, and consolidation approval queue."""

from control.src.graph.cli import main
from control.src.graph.retrieval import HybridGraphRetriever
from control.src.graph.schema import Edge, EdgeType, Node, NodeType, Provenance, Status


def _node(node_id: str, ntype: NodeType, title: str, summary: str = "", prov: Provenance | None = None):
    return Node(
        id=node_id,
        type=ntype,
        title=title,
        summary=summary,
        status=Status.ACTIVE,
        attrs={"authors": ["Synthetic Author"]} if ntype is NodeType.PAPER else {},
        provenance=prov or Provenance(added_by="tester", source="test://unit"),
    )


def test_hybrid_search_prefers_relevant_title(graph, prov):
    graph.add_node(_node("method:fts-baseline", NodeType.METHOD, "FTS baseline indexer", prov=prov))
    graph.add_node(
        _node(
            "method:unrelated-widget",
            NodeType.METHOD,
            "Widget polishing",
            summary="nothing about search",
            prov=prov,
        )
    )
    hits = HybridGraphRetriever(graph).search("fts indexer search", limit=3)
    assert hits[0].node_id == "method:fts-baseline"


def test_fts_search_treats_fts5_syntax_as_plain_text(graph, prov):
    graph.add_node(_node("method:plug", NodeType.METHOD, "Plug-and-play adapter", prov=prov))
    assert [nid for nid, _ in graph.store.fts_search("plug-and-play")] == ["method:plug"]
    for query in ('say "hi', "NOT", "-", "a:b", "(x", "NEAR(", "*"):
        assert graph.store.fts_search(query) == [], query


def test_gaps_method_dataset_and_claims(graph, prov):
    graph.add_node(_node("method:alpha", NodeType.METHOD, "Alpha method", prov=prov))
    graph.add_node(_node("dataset:synth-a", NodeType.DATASET, "Synth bench A", prov=prov))
    graph.add_node(
        _node("idea:no-proof", NodeType.IDEA, "Unproven claim", summary="needs evidence", prov=prov)
    )
    kinds = {h.kind for h in graph.gaps()}
    assert "method_dataset" in kinds
    assert "claim_no_evidence" in kinds
    method_gaps = graph.gaps("method_dataset")
    assert any(h.peer_id == "dataset:synth-a" for h in method_gaps)


def test_consolidation_queue_merge_and_edge(graph, prov):
    graph.add_node(_node("method:keep", NodeType.METHOD, "Canonical method", prov=prov))
    graph.add_node(_node("method:drop", NodeType.METHOD, "Duplicate method", prov=prov))
    graph.add_node(_node("dataset:missing", NodeType.DATASET, "Missing ds", prov=prov))
    graph.link(EdgeType.EVALUATES_ON, "method:drop", "dataset:missing", prov)

    merge_id = graph.consolidation.propose_merge(
        canonical_id="method:keep", duplicate_id="method:drop", proposed_by="tester"
    ).id
    assert graph.has_node("method:drop")
    graph.consolidation.approve(merge_id, "overseer", graph)
    assert graph.has_node("method:keep")
    assert not graph.has_node("method:drop")
    assert any(e.source == "method:keep" for e in graph.edges())

    graph.add_node(_node("method:other", NodeType.METHOD, "Other", prov=prov))
    edge = Edge(
        type=EdgeType.CONTRADICTS,
        source="method:keep",
        target="method:other",
        provenance=prov,
    )
    pending = graph.consolidation.propose_edge(edge, "tester").id
    pending_items = graph.consolidation.list_items("pending")
    assert any(i.id == pending for i in pending_items)
    graph.consolidation.approve(pending, "overseer", graph)
    assert graph.store.get_edge(edge.id)


def test_cli_search_gaps_propose(tmp_path, capsys):
    db = str(tmp_path / "g.sqlite")
    assert main(["--db", db, "seed", "--offline"]) == 0
    capsys.readouterr()
    assert main(["--db", db, "search", "lookahead prefetch", "--limit", "3"]) == 0
    out = capsys.readouterr().out
    assert "lookahead" in out.lower() or "prefetch" in out.lower()
    assert main(["--db", db, "gaps", "--kind", "claim_no_evidence"]) == 0
    capsys.readouterr()
    assert main(["--db", db, "reindex"]) == 0
    assert int(capsys.readouterr().out.strip()) >= 9
