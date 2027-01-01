# Pinned Lab contracts

Pinned copies of WSmart-Route / ADR-001 Lab contract schemas (LAB-02):

- `run_manifest.schema.json` — ADR-001 `schema_version: 1` run-bundle manifest (`run_id`, `problem`, `graph_id`, `seed`, `metrics`, `artifacts`, `streams`, `exploration_mode`)
- `reproduction_manifest.schema.json` — WSmart-Route `logic.gen.manifests.reproduction_manifest` shape
- `PIN.json` — pinned versions and SHA-256 digests verified by the Lab importer tests

The lab lane owns the pin and updates. See [`docs/moon/roadmaps/lab.md`](../../docs/moon/roadmaps/lab.md) and [ADR-001](../../docs/moon/research/lab/ADR-001-lab-architecture.md).
