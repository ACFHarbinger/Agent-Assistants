---
description: How to add a new CozoDB schema migration in Agent-Assistants.
---

## Steps

1. **Create** `schemas/NNN_<description>.cozo` with the next version number.
   Never edit a script that has already shipped.
2. **Write Datalog** using `:create`, `:alter`, or rule definitions. Note
   bodies do not live in Cozo; store identity, path, parsed links, planner
   state, and typed edges only.
3. **Register** the file in the Python migration runner the graph/cozo lane
   owns (pycozo / cozo-embedded under `control/src`). Do not add a Rust
   `include_str!` list.
4. **Test** with a temporary store in `control/test` (temp `CA_HOME`, no
   network). Assert the new relation exists after applying migrations.
5. Update `docs/moon/roadmaps/graph_db.md` if this completes a roadmap item.
   Destinations: [`second_mind_merge.md`](../../docs/moon/roadmaps/second_mind_merge.md).

Tauri `frontend/src-tauri/src/db/migrations.rs` is historical Second-Mind.
It is not the runner in this repo.
