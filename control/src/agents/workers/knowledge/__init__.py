"""The knowledge worker: CozoDB store, typed graph, and the semantic index.

Runs under the repo ``.venv`` (pycozo / cozo-embedded). The control server
reaches it through ``src.knowledge.store``. Methods, one JSON request each:

| Method | Result |
| --- | --- |
| ``status`` / ``migrate`` | applied schema version and relation names |
| ``notes_*`` | note CRUD over ``node`` + ``note_search`` |
| ``cards_*`` | review-card CRUD |
| ``links_*`` / ``vocabulary`` | v1 typed edges |
| ``hyperedges_*`` | star-topology hyperedges |
| ``graph`` | neighbourhood of a node |
| ``search`` / ``search_semantic`` / ``similar_notes`` / ``reindex`` | FTS and embeddings |
"""
