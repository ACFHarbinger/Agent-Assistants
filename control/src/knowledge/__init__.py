"""Knowledge store: CozoDB notes, cards, typed links, hyperedges, semantic search.

Other lanes import from here. The Cozo engine and embeddings run in the
``knowledge`` worker; this package is standard-library only.

    from src.knowledge import store
    note = store.create_note("Lemma", "body")
    store.create_link(note["id"], other["id"], "related")
    hits = store.search_semantic("sparse gradients")
"""

from src.knowledge import embeddings, migrations, store

__all__ = ["embeddings", "migrations", "store"]
