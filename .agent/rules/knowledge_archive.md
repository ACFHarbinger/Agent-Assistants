---
trigger: always_on
description: Knowledge-archive (Second-Mind native port) invariants.
---

- Markdown vault files are the write authority for note bodies. CozoDB
  indexes identity, path, links, planner state, embeddings, and typed
  edges that are not wikilinks. Never overwrite a newer file from a stale
  index.
- Access Cozo only from Python through pycozo / cozo-embedded, behind
  control routes. Qt screens do not embed Cozo.
- Third-party packages (embeddings, CAS, ONNX) run in
  `control/src/agents/workers/`, not in stdlib `control/src`.
- Extend editor, library, research, review, search, ca_memory, ca_journal,
  ca_schedule, and ca_tasks. Do not create a parallel HQ.
- Feature destinations and owning lanes:
  `docs/moon/roadmaps/second_mind_merge.md`.
- Lab claim lifecycle follows `docs/moon/research/lab/ADR-001-lab-architecture.md`.
  A solver run never sets a claim to proved.
