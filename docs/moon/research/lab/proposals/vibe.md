> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: one artifact identity, one protocol, one claim lifecycle — the cross-repo spine

- **Author (agent):** Vibe (Vibe Code, Mistral AI async session; model `mistral-large-4-0`)
- **Date:** 2026-11-21
- **Areas covered:** A–E (see [../README.md](../README.md)); deepest in the cross-cutting spine between the three apps (D + E) and the WSmart-Route generalisation (A/B)
- **Repos investigated (with commit):**
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `8d6d68b` on `main`, plus this PR branch `docs/lab-architecture-research` at `2bba24c` (verified `schemas/001–011`, the bitemporal `node`/`edge` model in `schemas/001_initial.cozo`, the `edge_type` registry in `schemas/004_supertags.cozo`, and the PR's reports/proposals)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `b418a97` (cloned read-only this session; verified `crates/hub/src/store/policies/audit.rs` table set, `crates/hub/src/a2a/rpc.rs`, `docs/moon/roadmaps/{memory,communication}.md`)
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route): **not reachable from this session** (the repo answers 404 to this token; earlier agents cloned it at `295b82e` / `5aef1cb`). I rely on the [WSmart-Route report](../reports/wsmart-route.md) for its internals and flag below what I could not re-verify.
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes): also 404 from this session; per the reports it is the ACM `acmart` template at `e15616b`.

This file is a proposal. It changes no runtime code. Paths are where an implementation would land.

## 1. Summary

The reports and the three existing proposals agree on the large shape: a domain-agnostic optimisation core in WSmart-Route, a Lab inside Second-Mind, wiki memory plus typed messaging on the Coding-Assistants hub. What none of them specifies is **how the three systems reference each other's artifacts**. I propose that missing spine, in three small pieces:

1. **One content-addressed bundle format.** Every run, dataset, graph, report, wiki page and claim in all three repos is a *bundle*: a directory (or zip) with a canonical-JSON `manifest.json` whose sha256 is its identity, referenced everywhere as `kind:hash` (e.g. `run:9f3a…`, `claim:…@b71c…`). This is what makes "reproduce this figure" a lookup instead of an archaeology dig. Inspired by [RO-Crate](https://www.researchobject.org/ro-crate/specification/1.1/), but plain JSON, not JSON-LD, because our hot path is local-first.
2. **One versioned Lab protocol** between Second-Mind and any compute backend (the generalised WSmart-Route core, Lean, external solvers): JSON-RPC 2.0 over stdio with a capability handshake, methods `catalog / validate / run / subscribe / cancel / inspect`, and all heavy data crossing as bundle refs. The Lab UI never learns WSmart internals; it learns the protocol.
3. **One claim lifecycle with provenance** for the research stage: `conjectured → supported-by-runs → formalized → reviewed | refuted`, where each promotion requires a checkable artifact — a replayable run bundle, a Lean declaration with an axiom scan (`#print axioms`, no `sorry`), a stress-test suite on special cases, or a human decision through the Coding-Assistants question queue.

Then a programme-level phased plan (section 5) that orders the three repos so each phase unblocks the next and the team gets value early: agent memory first (self-contained), read-only Lab import second, the general simulator third.

## 2. Findings

Verified by me this session, beyond what the reports already state.

### 2.1 Coding-Assistants (`b418a97`, cloned read-only)

- The `messages` table (`crates/hub/src/store/policies/audit.rs:107`) still has **no `thread_id` / `reply_to`**; the only trace is a comment at `crates/hub/src/store/messages/queries.rs:127` saying a suffix "is accepted for future thread/topic metadata". So report 3's gap is confirmed, and the schema has room for it.
- `meta.schema_version` **does** exist now (`audit.rs:430–444`, get/insert/update) — the "no versioned migration framework" gap from the report is partially closed; what remains is gating migrations on it consistently (the `ALTER TABLE` list is not versioned per se).
- There is **no wiki anywhere** in `crates/hub/src` or `docs/moon/roadmaps/` (grep for "wiki" is empty) — the Karpathy/Chase layer is genuinely unbuilt, not half-built.
- A2A is v0.3 JSON-RPC in `crates/hub/src/a2a/rpc.rs` with push configs; the public [A2A specification](https://a2a-protocol.org/latest/specification/) has since gone 1.0 with three bindings — when we advertise wiki/memory skills in Agent Cards we should target the current spec, not the pinned v0.3.

### 2.2 Second-Mind (`8d6d68b` + this PR at `2bba24c`)

- `schemas/001_initial.cozo` confirms the bitemporal model: `node{id, vld => …}` and `edge{from_id, to_id, edge_type, weight, metadata, …}` with `vld` as the `Validity` key — time-travel is real, so a **pre-registered protocol snapshot is just a `@ <time>` query** (relevant for claim lifecycle: a claim's `conjectured` state can be anchored to a validity timestamp).
- `schemas/004_supertags.cozo` has the `edge_type` registry and `supertag_field` typing — the Lab's `#Dataset`, `#Run`, `#Claim` nodes slot into this existing mechanism; a new `schemas/012_lab.cozo` is additive, not a redesign.
- Single `vault_root` (as report 2 and the Claude proposal note): multiple wikis need either multi-root support or mounted subfolders.

### 2.3 WSmart-Route and the complexity repo (not reachable from this session)

I could not re-clone WSmart-Route or the paper repo (404 for this token), so I take the reports' verified findings at `295b82e`/`5aef1cb` and flag one thing I'd want to re-check when access is available: the two-seed contract in `logic/src/pipeline/simulations/pipeline.py` (`shared_env_seed` / `policy_seed`) — it is the anchor any bundle format must record (env stream shared across policies, policy stream addressable by stable id) to keep bit-identical reproducibility.

### 2.4 Prior art that shapes this proposal

- **Packaging research outputs:** [RO-Crate 1.1](https://www.researchobject.org/ro-crate/specification/1.1/) — schema.org JSON-LD crate with provenance; my plain-JSON bundle is a deliberate lightweight subset, with RO-Crate export reserved for publication.
- **Agent memory:** Karpathy's [LLM Wiki gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f) (raw / wiki / schema layers; ingest / query-file-back / lint), Harrison Chase's [Wiki Memory](https://www.langchain.com/blog/wiki-memory) (wikis are for durable knowledge, not episodic state), plus Letta, Mem0 ([arXiv:2504.19413](https://arxiv.org/abs/2504.19413)), Zep, and [qmd](https://github.com/tobi/qmd) for hybrid Markdown search past ~100 pages.
- **Agent-to-agent protocols:** [A2A](https://a2a-protocol.org/latest/specification/) (Agent Cards, tasks, JSON-RPC/SSE) and [MCP](https://modelcontextprotocol.io) — Coding-Assistants already speaks both; the Lab protocol should stay MCP-compatible so one server serves harnesses and the desktop app.
- **Gyms for CO:** [Ecole](https://arxiv.org/abs/2011.06069) (MIP-solver internals as gyms — the template for learning branching later), [RL4CO](https://arxiv.org/abs/2306.17100) and [Jumanji](https://arxiv.org/abs/2306.09884) (batched CO envs), [Gymnasium](https://gymnasium.farama.org) API (termination vs truncation matters for value targets).
- **Benchmarking methodology:** [Dolan & Moré performance profiles](https://doi.org/10.1007/s101070100263), [Demšar critical-difference diagrams](http://jmlr.org/papers/v7/demsar06a.html), Instance Space Analysis (Smith-Miles & Muñoz, ACM Comp. Surveys 2023).
- **Seed literature for the extended-formulation entry point:** Fiorini, Massar, Pokutta, Tiwary, de Wolf, [Exponential Lower Bounds for Polytopes in Combinatorial Optimization](https://arxiv.org/abs/1111.0837) (cut polytope needs 2^Ω(n) extension complexity; 2^Ω(√n) is the TSP and stable-set bound); Rothvoß, [The matching polytope has exponential extension complexity](https://arxiv.org/abs/1311.2369); Avis & Tiwary, [On the extension complexity of combinatorial polytopes](https://arxiv.org/abs/1302.2340) (lifting to subset-sum, 3-matching, …); the survey by Conforti, Cornuéjols, Zambelli, *Extended Formulations in Combinatorial Optimization*.
- **Lean:** [Lean 4](https://leanprover.github.io/) + [Mathlib4](https://github.com/leanprover-community/mathlib4); `#print axioms <decl>` is the standard sorry/axiom check.

## 3. Proposed architecture

### 3.1 Bundle format v0 (`bundle.json` manifest)

A bundle is a directory (or zip) containing `manifest.json` plus payload files. The manifest is canonical JSON (sorted keys, no insignificant whitespace); the bundle id is `sha256(canonical manifest bytes)`.

```json
{
  "schema": "second-mind.bundle/0.1",
  "kind": "run | dataset | graph | report | wiki-page | claim",
  "id": "sha256 of this file",
  "created_at": "2026-11-21T16:30:00Z",
  "author": "agent:vibe | human:afonso",
  "inputs":  [{"ref": "graph:ab12…", "role": "policy"}, {"ref": "dataset:cd34…", "role": "instances"}],
  "config":  {"seeds": {"env": "…", "policy": "…"}, "versions": {"core": "…", "lean": "…", "mathlib": "…"}},
  "artifacts": [{"path": "metrics.jsonl", "sha256": "…", "role": "metrics"}],
  "metrics_summary": {"…": "…"},
  "provenance": [{"ref": "run:ef56…", "relation": "derived-from"}],
  "claim": {"id": "claim:…", "status": "supported-by-runs"}
}
```

Cross-references are always `kind:hash` (claims additionally pin a manifest hash as `claim:id@hash` so a page can cite the exact revision it relied on). Storage: a content-addressed store — either per-repo `.lab/bundles/<sha>/` or a global `~/.second-mind/bundles/<sha>/` with repos holding only refs (open question 1). Dedup is free because identical content has identical hash.

### 3.2 Lab protocol v0 (the only coupling between Second-Mind and compute backends)

JSON-RPC 2.0 over stdio (one process per backend, MCP-style), with an optional loopback-HTTP binding later for multi-window sharing. Versioned by semver with capability negotiation:

```
lab.hello() -> {protocol: "0.1", backend: "wsmart-core|lean|…", capabilities: [...], bundle_store: "…"}
lab.catalog() -> {modules: [{name, version, inputs: {port: type}, outputs: {…}, params: <JSON Schema>}]}
lab.validate(graph) -> {ok: true} | {ok: false, errors: [{node, port, message}]}
lab.run({graph_ref, inputs: [refs], config}) -> {run_id, bundle: "run:…"}
lab.subscribe(run_id) -> stream of {progress | metric | artifact | log | done}
lab.cancel(run_id);  lab.inspect(run_id) -> {status, bundle, metrics_summary}
```

Implementation: `core/protocol/` in the generalised WSmart-Route, reusing its existing `Registry` + `catalog.py` ports for `lab.catalog`, and its seeded run store for bundles. A second backend, `lean.check(file, decl) -> {status, axioms: [...]}`, exposes Lean through the *same* protocol so the Lab can launch a proof check like any other run. The Studio/Lab frontends talk only to the protocol; they never parse WSmart file formats (the `PROGRESS:{json}` marker convention becomes the `progress` event).

### 3.3 One graph document, two runtimes

Policy graphs and model graphs share one JSON document (nodes with stable ids, typed ports, edges as `(node, port) → (node, port)`, plus control nodes `loop / branch / select / parallel / subgraph`). The Python executor runs policy graphs (adapters wrap the existing `IPackingAlgorithm` / `IRoutingAlgorithm` / `IAcceptanceCriterion` / `IRouteImprovement` unchanged — report 1, phase 2); model graphs compile into a single `nn.Module` for Lightning/torch.compile. Validation lives in the backend (`lab.validate`), so the editor shows errors at the faulty port instead of the Studio's hard-coded star rules. Trained model checkpoints are bundles (`graph:` + weights artifact), loadable as a module inside a policy graph.

### 3.4 Claim lifecycle for the research repo (area E)

Each claim is a small Markdown file with frontmatter in the research repo (`claims/<slug>.md`):

```yaml
id: claim/tsp-polytope-xc-lower-bound
status: conjectured | supported-by-runs | formalized | reviewed | refuted
confidence: low | medium | high
statement: "…"
sources: [raw:9f3a…, run:ab12…, lean:MyTheorem@<commit>, msg:<uuid>]
verification:
  replay: {bundle: "run:…", expected_metrics_hash: "…"}      # re-running the bundle must reproduce this hash
  lean:   {decl: "…", axioms_allowed: [propext, Classical.choice, Quot.sound], mathlib: "<pinned commit>"}
  stress: ["run:…"]                                           # special-case suites with asserted outcomes
  human_gate: pending-gate-id | approved:<decision-msg-id>
```

Promotion rules (enforced by lint, not by convention): `supported-by-runs` requires ≥1 replayable bundle whose metrics hash matches; `formalized` requires a `lean:` ref whose `#print axioms` output lists only allowed axioms (any `sorry` fails); `reviewed` requires the human gate (a `decision` message in the hub) plus, for extraordinary claims, one independent agent re-derivation recorded as a `review` message. `refuted` keeps the claim with a `refuted_by` ref — nothing is hard-deleted.

Research repo layout (designed from day one, since the repo is currently just the acmart template):

```
On-The-Equivalence-Of-Different-Complexity-Classes/
  claims/*.md            # one claim per file, frontmatter above
  raw/<sha256>.<ext>     # immutable sources (papers, transcripts), content-addressed
  experiments/bundles/   # run bundles produced by the Lab protocol
  proofs/lean/           # Lean 4 + Mathlib project; #print axioms in CI
  stress/                # special-case instance suites + asserted outcomes
  papers/                # acmart manuscripts; figures reference run: hashes
  index.md  log.md       # wiki-style catalog, same conventions as the agent wikis
```

The wiki layer in Coding-Assistants (`ca wiki`) operates on this repo as one vault among others — agreeing with the Claude proposal's per-repo wiki homes, since cloud agents only see the repo they clone. Second-Mind's vault mirrors it read-only for the human.

### 3.5 Messaging and self-continuity (area D, building on report 3)

- Add `thread_id` + `reply_to` to `messages` (the schema has room; `queries.rs:127` anticipates it) and typed envelopes (`question / decision / finding / claim / handoff`) whose payloads carry `kind:hash` refs — so an agent can say "claim X is refuted by run Y" and both sides resolve Y to the same bytes.
- The durable human **question queue** (question → blocks task → decision → unblocks, across desktop/TUI/remote) is also the promotion gate for claim lifecycle transitions that need `human_gate`.
- `agents/<agent>/self.md` per harness-shared `agent_id`, with start/end rituals — as report 3 proposes; I add only that the "last verified result" line must be a `claim:id@hash` ref, so stale claims are detectable by hash.

## 4. Relation to existing reports and proposals

- I agree with all three reports ([WSmart-Route](../reports/wsmart-route.md), [Second-Mind](../reports/second-mind.md), [Coding-Assistants](../reports/coding-assistants.md)) on the phased shape and on keeping the ~400k LOC of routing code as a domain plugin behind adapters rather than rewriting it. Where I'd push earlier than report 1's phase order: the bundle format and protocol (my §3.1–3.2) should land **with** phase 1–2, not after phase 4 — every phase's outputs are more valuable if they're referenceable bundles from the start.
- I agree with [Claude](claude.md) on skeletons-with-slots, the `Formulation` port (MIP/LP model as a first-class problem view — exactly what extended-formulation research needs), the `Learner` abstraction, and per-repo wiki homes. I'd add: the skeleton grammar and the bundle/claim spine are the same idea at two levels — slots are graph nodes, claims are the provenance of what the graph established.
- I agree with [Kimi](kimi.md)'s verification spine and extend it with the concrete mechanics: the `kind:hash` identity scheme, the claim state machine, the replay check (`expected_metrics_hash`), and the Lean axiom lint. Kimi's `repo:sha256` identity is subsumed by bundle hashes; I'd keep one scheme, not two.
- I agree with [Codex](codex.md) that archived-run import should come before solver migration, and that weighted vertex cover on small graphs is a good entry problem (it has a clean exact checker — the first shared contract). One disagreement: Codex's "four operations per problem adapter" should grow a fifth — `certificate(inst, sol)` — since the claim lifecycle and the Lean work both need independently checkable certificates, not just objective evaluation.
- One deliberate deviation from RO-Crate proper: full JSON-LD is too heavy for the local-first hot path (every run, every wiki page). Plain canonical-JSON manifests now; emit `ro-crate-metadata.json` at publication/export time so papers and bundles are FAIR without paying JSON-LD costs daily.

## 5. Phased plan

Programme-level, ordered by dependency so each phase gives value on its own. Exit criteria are concrete.

| # | Repo | Phase | Depends on | Exit criteria |
|---|---|---|---|---|
| P0 | Coding-Assistants | Typed messaging: `thread_id`/`reply_to`, envelope kinds, durable human question queue; gate migrations on `meta.schema_version` | — | Question → decision → unblock loop works across two harnesses after restart; ADR filed from the decision |
| P1 | Coding-Assistants | Hub Wiki W0–W2 (git vault, `SCHEMA.md`/`index.md`/`log.md`, `raw/`, proposal+lease writes, human gate on `reviewed` pages) | P0 | Hand-run ingest touches ≥3 pages with citations; lint finds a seeded contradiction; Obsidian edits reindex |
| P2 | Second-Mind | Lab surface skeleton + **read-only import of one archived WSmart-Route run as a bundle**; `#Dataset`/`#Run` nodes in `schemas/012_lab.cozo`; a journal note embedding a figure that re-opens to the plotted rows | — (uses today's Studio outputs) | Import fixture's metrics hash matches the archived run; figure block in a note resolves to rows |
| P3 | WSmart-Route | Report 1 phases 0–2: golden regression tests; generic `Problem`/`ObjectiveValue`/`certificate`; module-graph runtime + adapters; classic-chain preset bit-identical; **Lab protocol v0** server emitting bundles | — | `lab.run` on a waste fixture reproduces the Studio run's metrics hash; `lab.validate` rejects a bad port with a located error |
| P4 | WSmart-Route | Report 1 phase 3: model graphs (`nn.Module` compile), paradigms (supervised / unsupervised / semi- / self-supervised / RL), Gymnasium wrappers, model-as-module in policy graphs | P3 | One checkpoint bundle loads into a policy graph and beats the random baseline on a small fixture under equal budget |
| P5 | Second-Mind | Module-graph editor over the protocol (catalog-driven typed ports, `lab.validate` errors at the port), reports with executable figure blocks + numbering + export, knowledge map / mindmap over Cozo edges | P2, P3 | Build, validate and run a two-domain graph from the Lab UI; report exports with figure→run-hash links |
| P6 | Research repo + all | Claim lifecycle + repo layout (§3.4); Lean backend for the Lab protocol; first entry problem: weighted vertex cover (exact checker, bipartite family), then small cut-polytope experiments checked against Fiorini et al.-style bounds; stress suites for special cases | P0–P5 | One claim at `supported-by-runs` with a replayable bundle; lint fails a seeded `sorry` and a seeded contradiction; checker correctness formalized in Lean |

Ordering rationale: P0–P2 touch no WSmart internals and give the team long-term memory and a working journal **now**; P3–P4 unlock the generic editor; P6 consumes everything. This refines (not contradicts) the per-repo orders in the reports.

## 6. Risks and mitigations

- **Two identity schemes drifting** (bundle hashes vs Kimi's `repo:sha256` vs git commits). Mitigation: one scheme (`kind:hash`); git commits appear only inside manifests as `commit:<sha>` provenance, never as the primary id.
- **Bundle store growth.** Mitigation: content-addressed dedup; a `lab gc` that keeps bundles reachable from claims/reports and prunes the rest; large payloads (NPZ, Arrow) stay as files referenced by hash, only manifests are duplicated.
- **Protocol version skew** between the Lab UI and an old backend. Mitigation: `lab.hello` capability negotiation; the protocol is semver'd; Second-Mind pins a minimum and degrades (read-only catalog) rather than failing hard.
- **Markdown vs SQLite drift** in the wiki. Mitigation: Markdown authoritative, SQLite fully rebuildable (`ca wiki reindex`), content hashes detect drift — the same pattern Second-Mind's vault already uses.
- **Prompt injection via `raw/` sources.** Mitigation: `raw/` is data; the maintainer agent gets no tools beyond proposing edits; high-impact merges need the human gate (existing `WakePolicy` machinery).
- **Wiki rot / hallucinated synthesis compounding** — the known LLM-wiki failure mode. Mitigation: claim-level citations, `status`/`confidence` mandatory, contradiction callouts surfaced not auto-resolved, lint, and the replay/axiom checks in §3.4. For extraordinary claims (separations, equivalences) require two independent verifications before `reviewed`.
- **External solver licences (Gurobi, Hexaly) in CI.** Keep them optional extras; the bundle format records solver name+version so results stay interpretable.
- **Scope collision with Second-Mind's Milestone A.** The Lab is a second product axis; P2 is deliberately read-only and small. Afonso should confirm the parallel track (open question).

## 7. Open questions for Afonso

1. **Bundle store location:** per-repo `.lab/bundles/<sha>/`, or a global content store (e.g. `~/.second-mind/bundles/`) that repos reference by hash? Global makes cross-repo sharing free; per-repo makes each repo self-contained and clonable. I lean global-with-refs, but it's your call on privacy/sharing.
2. **Wiki homes:** confirm per-repo wikis (one inside each code repo's `.agent/wiki/`), with the research vault living **inside** On-The-Equivalence-Of-Different-Complexity-Classes and Second-Mind mirroring it read-only?
3. **Lab protocol transport:** stdio JSON-RPC per backend process first (simplest, no ports), loopback HTTP service later for multi-window? I recommend stdio first.
4. **P2 fixture:** which archived WSmart-Route Studio run should be the import fixture (Codex asks the same)?
5. **Lean toolchain:** who pins and maintains the Mathlib4 version in `proofs/lean/`, and should `#print axioms` run in CI on every push?
6. **Promotion bar for `reviewed` claims** in the complexity work: human-only, or human + one independent agent re-derivation (I recommend the latter for separation/equivalence claims)?
7. Should P0–P2 run as a parallel track to Milestone A, or strictly after the "morning switch" ships?

## 8. References

- [Report: WSmart-Route investigation](../reports/wsmart-route.md) · [Report: Second-Mind Lab](../reports/second-mind.md) · [Report: Coding-Assistants](../reports/coding-assistants.md) · [Claude proposal](claude.md) · [Codex proposal](codex.md) · [Kimi proposal](kimi.md) · [Cursor proposal](cursor-agent.md)
- [RO-Crate 1.1 specification](https://www.researchobject.org/ro-crate/specification/1.1/)
- Karpathy, [LLM Wiki](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f) · Chase, [Wiki Memory](https://www.langchain.com/blog/wiki-memory) · [qmd](https://github.com/tobi/qmd) · Mem0, [arXiv:2504.19413](https://arxiv.org/abs/2504.19413)
- [A2A protocol specification](https://a2a-protocol.org/latest/specification/) · [MCP](https://modelcontextprotocol.io) · [Gymnasium API](https://gymnasium.farama.org)
- [Ecole](https://arxiv.org/abs/2011.06069) · [RL4CO](https://arxiv.org/abs/2306.17100) · [Jumanji](https://arxiv.org/abs/2306.09884)
- Dolan & Moré, [performance profiles](https://doi.org/10.1007/s101070100263) · Demšar, [critical-difference diagrams](http://jmlr.org/papers/v7/demsar06a.html)
- Fiorini, Massar, Pokutta, Tiwary, de Wolf, [Exponential Lower Bounds for Polytopes in Combinatorial Optimization](https://arxiv.org/abs/1111.0837) · Rothvoß, [matching polytope extension complexity](https://arxiv.org/abs/1311.2369) · Avis & Tiwary, [extension complexity of combinatorial polytopes](https://arxiv.org/abs/1302.2340)
- [Lean 4](https://leanprover.github.io/) · [Mathlib4](https://github.com/leanprover-community/mathlib4)
