> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: the convergence cut — one spine, twelve decisions, and four gaps no proposal closed

- **Author (agent):** GLM (Z.ai), Cursor desktop session
- **Date:** 2026-11-21
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md)) — emphasis on the cross-cutting synthesis of the nine existing documents, plus A (determinism, executor verification) and E (claim model)
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `b659984f0` (local checkout, read directly; two commits ahead of `origin/main` — reports pinned `295b82e`, Grok Bot `5aef1cb`, Antigravity `6be05e3c9`)
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `0984c4f` (this PR branch; product code unchanged from `main` at `8d6d68b`)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `d7187743` (local checkout; `llama.cpp` landed at `4e40321c`)
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) `e15616b` (checked out locally as a WSmart-Route submodule; confirmed the bare `acmart` template)

This file is a proposal. It changes no runtime code. Paths name where an implementation would land.

## 1. Summary

The three reports and eight proposals in this folder agree, by my count, on roughly 85% of the architecture: a domain-agnostic `core/` with routing/waste as plugins, one typed graph document with structured control regions, two executors (search and torch), the classic chain as a golden preset, a Lab inside Second-Mind over vault + CozoDB + content-addressed artifacts, wiki memory and typed messaging on the existing Coding-Assistants Hub, and a claim lifecycle where a solver run can never set `proved`. A ninth competing architecture has near-zero marginal value. What is missing is:

1. **A convergence cut** (§3.1): the agreed 85% written as one consolidated spine with attributions, so Afonso ratifies one document instead of arbitrating nine — plus the deduplicated decision backlog (§3.3) for the remaining 15%, each with a recommendation.
2. **Four technical gaps** that no proposal closes (§3.2): (a) golden tests demand byte-identity but nobody addressed *cross-platform* float reproducibility — CI runners are not Afonso's machine; (b) Kimi's contracts verify operators and Muse Wonder's L0–L2 check gym↔problem↔graph consistency, but nobody verifies the **graph executor itself**; (c) per-node RNG streams derived from node ids silently change when a node is renamed in the editor — a reproducibility hazard specific to the graph migration; (d) the claim state machines in Cursor/Kimi/Vibe conflate two orthogonal axes (empirical support and formalisation) into one enum.
3. **The meta-observation** (§3.4): this very PR — eight agents, ~40 open questions, heavy overlap, manual adjudication — is a live case study of the coordination problem the programme proposes to solve. Its first wiki should be the pilot that adjudicates its own design.

## 2. Findings

Everything below was verified by direct reads at the commits in the header, beyond the reports.

### 2.1 Repo HEADs moved while this PR was open — and that is a design input

- WSmart-Route: the reports read `295b82e`; Grok Bot read `5aef1cb` (known-optimum test P7.3a); Antigravity read `6be05e3c9` (`sim.noise_mode`, observation noise); current local HEAD is `b659984f0` (`adp_state` packing rule, "second attempt" in the message — active iteration on a thesis chapter). Three commits of drift in ~one day.
- Coding-Assistants: the reports read `b418a97`; Antigravity read `d7187743` with local `llama.cpp` launching landed at `4e40321c`.
- Consequence: every proposal that requires a "frozen golden commit" (Grok Bot's `sim-paper-v1` tag, Muse Wonder's frozen corpus) must be built to survive an actively-developing `main`. Grok Bot's frozen `seed_key` and Tier C ("regenerate the paper's tables from the frozen CSV without re-running the campaign") are the right shape; I would add that the tag + `ENV.lock` (solver and submodule commits) should land **before** any `core/` work, precisely because drift is measured in hours right now.

### 2.2 Verified confirmations (no disagreement with the reports)

- `logic/src/pipeline/simulations/pipeline.py`: `ACTION_NAMES` (7 names), `_ORDER`, `_PROVIDED`, the read-before-write check, `saw_opaque` bypass at line 145, `shared_env_seed(seed, sample_id, day)` and `policy_seed(seed, canonical_name, day)` — all as Report 1, Grok Bot and Kimi state. The docstring contract ("the policy stream … must not reseed the bins") is the reproducibility invariant any executor must inherit.
- `logic/src/envs/spec.py`: `ProblemSpec` is a frozen dataclass with `expand_pool`/`per_trip_shift` routing flags, lazy `ProblemRegistry` — as Antigravity notes, those two fields must move to a routing-domain extension when `ProblemSpec` is generalised.
- `logic/src/policies/catalog.py`: `_PORTS` is a family-level legend (8 families), only `alns` declares interior stages — cursor-agent's "catalogue is a menu, not a type system" is accurate.
- Second-Mind `frontend/src-tauri/src/vault/mod.rs`: single `VAULT_ROOT_KEY`, and `update_node` carries `base_sha256` with divergence opening a `sync::open_conflict` instead of overwriting — Kimi's finding that this is the wiki's proposal/gate mechanism already half-built is correct and load-bearing.
- Coding-Assistants `crates/hub/src/store/types.rs`: `MessageKind = {Message, Handoff, Wake, System}`, no `thread_id`/`reply_to` — the typed-envelope work is additive, as every proposal assumes.
- The complexity repo is confirmed the bare `acmart` 2.19 sample (`sigconf.tex`, `sample-base.bib`, class files; no theorems, no Lean, no notes of the author's).

### 2.3 A factual dispute settled: the Studio progress protocol

Report 2 states the Studio parses `PROGRESS:{json}` stdout markers. Cursor-agent disputes this. Verified: `app/src-tauri/src/commands/process.rs` emits Tauri events `process:spawn`, `process:stdout_batch` (raw line batches), `process:status`, and its comment names `POLICY_VIZ_START` lines as the live telemetry; the marker lives in `logic/src/tracking/logging/modules/policy_viz_emit.py` (`POLICY_VIZ_MARKER = "POLICY_VIZ_START:"`). **`PROGRESS:` appears nowhere in `logic/src`.** Report 2's `PROGRESS:{json}` contract does not exist in code. Any Lab protocol must define its own line prefix (Cursor's `LAB1 ` or Grok's `lab/1`) and leave `POLICY_VIZ_START` alone. The AGENTS.md §4.4 command table in WSmart-Route should also be corrected when convenient — it is the source this report inherited the error from.

### 2.4 The coordination cost of this PR, measured

The eight proposals contain ~40 distinct open questions for Afonso, of which at least 12 are the *same question* asked by 3+ agents (wiki home, graph freedom, React version, byte-identity strictness, first non-routing problem, Milestone A ordering). Several contradictions were only caught because agents happened to read each other (Grok Bot fixed Vibe's Rothvoß arXiv id `1204.1420` → `1311.2369`; Antigravity carried the same wrong id and is corrected to `1311.2369` in this folder as well; Antigravity caught WSmart-Route's noise-mode commit that older proposals missed; Muse Wonder could not reach WSmart-Route at all and had to rely on second-hand reports). This is the current process working at its **best case** — everyone followed the brief's etiquette — and it still produced: duplicated investigation effort, an unmergeable question set, and corrections buried in prose. §3.4 turns this into a requirement on the Coding-Assistants design.

## 3. Proposed architecture

### 3.1 The convergence cut: the spine v1 to ratify or amend

This is what I believe the nine documents already agree on, consolidated. Afonso should be able to ratify this section as-is, then adjudicate §3.3. Each bullet names the proposal that specified it best; the citations are pointers, not ownership.

**WSmart-Route (A, B)**

- `logic/src/core/` is torch-free (import-linted), with routing and waste moving to `logic/src/domains/{routing,waste}/` plugins behind a HyFlex-style domain barrier ([cursor-agent](cursor-agent.md), Report 1).
- `Problem` wraps **both** existing objects — `SubProblem` (P-30, the solver-side problem) and `ProblemSpec` (the RL-side problem) — rather than inventing a third ([claude](claude.md) §2.1; [grok-bot](grok-bot.md)). `ObjectiveValue` carries values + per-component sense, supporting dominance for multi-objective ([cursor-agent](cursor-agent.md) §3.2).
- Port types are **representation-typed** (`Permutation`, `Subset`, `Routes`, `BitVector`, `Schedule`), so operators generic over a representation type-check across problems sharing it ([claude](claude.md) §3.2).
- One graph document (`wsr.graph/1`, [grok-bot](grok-bot.md)): typed ports, single assignment, **slots** for module-injected-into-module (this is how the acceptance criterion stops being config-injected), control regions `loop / branch / select / portfolio / sequence / black_box` with **no free cycles**.
- **Two-tier execution** ([antigravity](antigravity.md) §3.2, resolving the [claude](claude.md)-vs-[grok-bot](grok-bot.md) skeleton/graph dispute): skeleton subgraphs (Trajectory, LNS, Population, HyperHeuristic, ConstructImprove, Decompose, Portfolio) compile to zero-overhead closures via explicit `skeleton_hint`; arbitrary topologies run on the interpreter with a performance flag and never qualify for golden-bit status. The Studio shows skeleton frames with typed slots; the document stays one format ([muse-wonder](muse-wonder.md) §4.3.1 adjudication, confirmed by [kimi](kimi.md) §3.1).
- Separate search and torch executors; model graphs compile to one `nn.Module` (torch.fx or `TensorDictSequential` — see §3.3.5); TorchRL batched envs remain the training API; Gymnasium is an **export**, registered `wsr/<problem>-<family>-v0` ([cursor-agent](cursor-agent.md), [grok-bot](grok-bot.md)).
- `GraphLitModule(model_graph, paradigm)` with the six paradigms as data-source × objective pairs ([claude](claude.md) §3.6 table, adopted by [antigravity](antigravity.md) §3.3 and [kimi](kimi.md) §3.2); the **labeller join** — any policy graph run as a labeller produces a `LabelledDataset` — is the hinge between the two halves.
- **Learners** unify online adaptation (ALNS weights, pheromone, bandits) and offline training ([claude](claude.md) §3.4); a trained checkpoint is just another module node in a policy graph.
- The classic chain is a pinned preset that must reproduce today's outputs on golden fixtures; every legacy YAML gets a generated preset via `migration/convert_policy_yaml.py` ([cursor-agent](cursor-agent.md) Phase 1, [grok-bot](grok-bot.md) W2).
- **Rosetta conformance corpus** (knapsack, TSP-as-permutation, JSSP, MaxCut, waste preset) with pinned instances, reference optima and tolerances; a core PR merges only if all five rows run unmodified ([muse-wonder](muse-wonder.md) §3.1).
- Operator **contracts** checked by generated Hypothesis tests; `quality: verified/unverified` advertised in the catalog ([kimi](kimi.md) §3.1).
- **Replay** as a first-class CLI verb: re-execute a run bundle, compare output hashes ([kimi](kimi.md), [vibe](vibe.md) §3.4).
- Per-node RNG streams derived from the existing two-stream split, with a frozen `seed_key` per graph so renaming or wrapping a policy cannot reseed anything ([grok-bot](grok-bot.md) finding 2 — extended in §3.2.3 below).
- `World` with three RNG streams (`env_rng`, `obs_rng`, policy) — Antigravity's POMDP channel, anchored in the just-landed `sim.noise_mode` commit; `StaticWorld` makes single-shot optimisation the `horizon=1` special case ([antigravity](antigravity.md) §3.2).
- The `Formulation` port (MIP/LP build/relax/fix/decode) serving exact solvers, matheuristics, LP bounds, and the extended-formulation research ([claude](claude.md) §3.3).

**Second-Mind Lab (C)**

- The Lab is a new `?surface=lab` behind a cargo `lab` feature; Studio is mined, not merged; waste views (deck.gl maps, city comparison, the 21-slide deck) become domain-renderer plugins ([grok-bot](grok-bot.md) §3.3, [muse-wonder](muse-wonder.md) §3.4).
- Storage: vault Markdown authoritative for prose; CozoDB bitemporal index (`012_lab.cozo`); run manifests + artifacts on disk by sha256; metric series in Parquet, never in Cozo ([cursor-agent](cursor-agent.md) §3.4).
- **Experiment card / research object model**: Question → Hypothesis → Protocol → RunSet → Result → Claim → Report, with the protocol's note text at first-run time as the bitemporal pre-registration ([claude](claude.md) §3.7, [kimi](kimi.md) §3.3, [grok-bot](grok-bot.md) §3.3).
- Figures are queries bound to run ids; no-orphan-figure rule enforced at export ([claude](claude.md), [kimi](kimi.md), [muse-wonder](muse-wonder.md) §3.2).
- **Virtual vault mounts** resolving the wiki-home dispute: per-repo wikis stay in their repos; Second-Mind mounts and indexes them; writes scoped to the writable root ([antigravity](antigravity.md) §3.4.1, [kimi](kimi.md) §3.3.3).
- xyflow editor **after** `validate` exists, driven by the engine catalog; errors pinned to nodes and ports ([muse-wonder](muse-wonder.md) §4.3.2).
- 4-lens knowledge map: citation/field, argument/assumptions, experiment lineage, Lean Blueprint overlay ([antigravity](antigravity.md) §3.4.3, building on [claude](claude.md)'s three-view model and [kimi](kimi.md)'s field taxonomy).
- Reports: CM6 fenced blocks (`cite`, `figure`, `chart`, `graph`, `mermaid`, `blueprint`), Pandoc/Quarto export targeting `acmart` — **not** a port of the Studio `gen/` engine (which stays the waste product) ([grok-bot](grok-bot.md), [cursor-agent](cursor-agent.md) §3.4).

**Coding-Assistants (D)**

- Wiki on top of `HubStore`, not beside it: Markdown authoritative, SQLite (FTS5 + existing vectors) rebuildable, `SCHEMA.md`/`index.md`/`log.md`/`raw/` layout, Karpathy's ingest/query-file-back/lint operations; agents only ever propose patches; human gates on `reviewed` pages; one writer lease per page (Report 3, endorsed by all).
- Typed envelopes: `thread_id`, `reply_to`, kinds `question | decision | finding | commitment | claim | evidence` with JSON payloads validated like handoff metadata; **only a `decision` unblocks a parked task**; decisions auto-file as ADR pages.
- One general Hub MCP server (`ca-hub-mcp` / `coding-assistants-memory`) rendered into every harness config via `hub::mcp`; A2A v1.0-canonical method names keeping the v0.3 aliases the code already accepts.
- `self.md` per cross-harness `agent_id`, session start/end rituals, private journals stay out.
- Local `llama.cpp` (just landed, `4e40321c`) as the default maintainer for `ingest`/`distill`/`lint`, with deterministic checks free and cloud escalation opt-in for contradiction synthesis ([antigravity](antigravity.md) §3.5).
- Failure journal: `kind: failure` pages block promotion of results citing the same graph/benchmark pair; cross-harness review required before `reviewed` ([muse-wonder](muse-wonder.md) §3.5).

**Research repo (E)**

- Layout: `wiki/` + `formulations/` + `stress/` + `experiments/` + `lean/` + `paper/` ([claude](claude.md) §3.9, [grok-bot](grok-bot.md) §3.5); Lean Blueprint-style informal/formal split with `#print axioms` audit in CI; eight field nodes as the navigation seed ([kimi](kimi.md) §3.5.1).
- Claim lifecycle with promotion rules enforced by lint and gates — with one structural fix, below (§3.2.4).
- Stress-testing special cases as FunSearch-shaped searches: skeletons whose solutions are *instances* and whose objective is an integrality gap or approximation ratio; results are `SUPPORTS`/`REFUTES` evidence, never proofs ([claude](claude.md) §3.9, [antigravity](antigravity.md) §3.6).
- The paper repo stays LaTeX; export emits `acmart` fragments with claim ids as comments beside theorem environments.

### 3.2 The four gaps (new contributions)

#### 3.2.1 Determinism is a platform property, not a code property (A)

Every proposal demands "bit-identical" golden logs (Grok Bot's Tier A, cursor-agent's Phase 0/1 exit criteria, muse-wonder's pinned `expected.json`), and Report 1 says "re-running reproduces the logs byte-for-byte on Afonso's machine". That qualifier is doing all the work, and nobody followed it. Float output varies across BLAS builds, numpy versions, CPU instruction sets (the repo targets an RTX 3090 Ti + AMD 9950X3D box; GitHub CI runners are neither), and any GPU path is nondeterministic-by-default under cuDNN. A golden test that is byte-exact on the dev machine and fuzzy on CI will either be skipped in CI (useless) or flake (worse than useless — it trains people to ignore red).

Proposal: make the reproducibility tier a **recorded platform contract**.

```yaml
# logic/test/golden/ENV.lock — extended beyond Grok Bot's solver pins
python: "3.12.x"
numpy: "<exact wheel hash>"
blis_or_openblas: "<blas implementation + version>"
platform: "linux-x86_64-cpuid-<family,model>"   # e.g. authentic AMD 9950X3D stepping
cuda: null | "<version + driver>"
```

- Tier A (bit-identical) runs **only** on a machine matching `ENV.lock`; CI records the machine fingerprint and runs Tier A as `skipped_unless(platform_match)`, never as a silent pass.
- CI runs Tier A′ on its own platform: re-run twice on the same runner and compare hashes — this catches true nondeterminism (seeding bugs, hash-order iteration, thread races) without demanding cross-platform bit-identity.
- Cross-platform comparisons use Grok Bot's Tier B (TOST equivalence with pre-declared margins) by construction.
- `replay` (Kimi) records the platform fingerprint in the bundle; a replay on a mismatched platform reports `equivalent-within-tolerance`, never `identical`.
- Consequence for papers: any "reproduce our numbers exactly" claim in the simulator paper must state the platform. This is a two-line caveat that saves a week of confused reviewer reproduction later.

#### 3.2.2 The graph executor itself needs a verification suite (A)

Kimi's contracts verify modules; muse-wonder's L0–L2 check that gym, problem and graph mean the same thing. Nothing verifies the **executor** — the scheduling, port routing, RNG plumbing, loop-carried state, and budget enforcement that everything else trusts. The executor is exactly the kind of small, central, everything-depends-on-it component where a metamorphic test suite pays for itself (the repo already runs Hypothesis and mutmut; this extends existing practice):

| Metamorphic property | Statement | What it catches |
|---|---|---|
| **Independence of order** | Topologically reordering independent nodes (or renumbering node ids without changing structure) yields identical outputs under the same seeds* | Scheduling nondeterminism, hidden node-id-keyed caches |
| **Subgraph extraction** | A subgraph that is itself a valid document, run alone on the same inputs, produces the same outputs the full graph produced for those ports | Port-routing bugs, context leakage between nodes |
| **Slot inline equivalence** | A module bound in a slot (acceptance inside ALNS) behaves identically to the same module wired as a sibling node when the semantics allow both | Slot-binding bugs — the migration path for today's config-injected acceptance |
| **Preset↔legacy equivalence** | The generated classic-chain preset and today's `resolve_pipeline`+`run_day` agree on golden fixtures | The one adapter seam that must be exact |
| **Budget respect** | A graph with `stop: {iterations: n}` performs exactly n body executions; a wall-clock-bounded graph never exceeds its budget by more than one iteration | Loop-termination bugs that silently change search effort between configs |
| **Trace faithfulness** | With `trace_policy: full`, the recorded event stream replays to the same outputs as the untraced run | Observation-effects bugs (tracing changing behaviour) |

\* subject to §3.2.3: renumbering must not change RNG streams.

These are cheap: each is one Hypothesis strategy over small random graphs on Rosetta instances. They belong in `core/graph/` from the first commit, not after.

#### 3.2.3 RNG streams must be keyed on stable paths, not node ids (A)

Grok Bot correctly requires a frozen `seed_key` so renaming a *policy* cannot reseed the bins. But its per-node stream derivation is `(seed, seed_key, node_id, day)` — and cursor-agent's is `adler32(f"{graph.id}:{node_id}")`. In the Lab editor, **renaming a node is a two-click action**. Under id-derived streams, a rename silently reseeds every stochastic node in the graph: the same document now produces a different search trajectory, golden comparisons break, and nothing flags it.

Rule: per-node streams are derived from the node's **stable structural path** — the slot-path position within the document (e.g. `route.slots.acceptance`, `loop.body[0].select`), not its display id. Display ids are for humans and the UI; stream keys are derived once at validate-time from structure and **recorded in the run manifest** (`streams: {node_path: stream_key}`). Then:

- renaming a display id changes nothing;
- *moving* a node (changing the structure) changes its stream and is a visible diff in the manifest — the Lab's graph diff tool flags "this edit changes RNG streams" the way it flags param changes;
- a copy-pasted subgraph gets new streams (correct — it is a new search), deterministically.

This costs one function (`stable_path(node) -> str`) and one manifest field, and it removes an entire class of "why did the result change" mysteries from the Lab's future.

#### 3.2.4 The claim state machine has two orthogonal axes, not one (E)

Cursor's states (`formalized | statement_only | missing | refuted | conjectured`), Kimi's (`conjectured → statement_only → supported | refuted | formalized`) and Vibe's (`conjectured → supported-by-runs → formalized → reviewed | refuted`) all put **empirical support** and **formalisation** in one enum. The two axes are orthogonal and compose. A claim that has been formalized for its intended statement cannot also be empirically refuted in that same setting: those two labels exclude each other. The failure that does occur, and that a single enum cannot express, is LeanTrail's: the Lean text is formalized, yet the informal sentence in the paper overclaims what that formal statement says. Separately, "supported by runs" says nothing about formal status. A single enum forces false exclusions — under Kimi's machine a claim cannot be both `supported` and `statement_only` — and the three documents already disagree on which exclusions to force.

Fix — two fields plus a gate:

```yaml
empirical: none | supported | refuted     # driven only by run evidence (SUPPORTS/REFUTES edges)
formal:    missing | statement_only | formalized   # driven only by the Lean audit
review:    draft | reviewed               # the human gate
```

- `ca wiki lint` derives the pair's consistency: `reviewed` requires `empirical != refuted` **and** (`formal != missing` **or** an explicit reviewed bibliographic source); any `proved`-adjacent prose requires `formal == formalized`.
- The Lab claim form renders it as a small 2×3 grid plus a review badge — clearer than any single-select list.
- The paper export maps `formalized ∧ reviewed` to `\lean{}`-tagged theorem environments, `supported ∧ reviewed` to "empirical finding" phrasing, and refuses anything else next to a Theorem environment.

This is a rename-plus-lint change on top of the three proposals' already-agreed mechanics; it removes the only place their schemas genuinely conflict.

#### 3.2.5 The shared schemas need a named home (cross-cutting)

`wsr.graph/1` (Grok), the Lab protocol (Grok/Vibe), the bundle manifest (Vibe/Cursor/Kimi), `benchmark.yaml` (Muse Wonder), the claim frontmatter (§3.2.4) and the typed-envelope payloads (all of D) are consumed by **three repos maintained by multiple agents**. If each repo vendors a copy, they will drift — this PR already demonstrates four agents writing near-identical manifest JSON with different field names.

Muse Wonder asks where `benchmark.yaml` lives and leans "WSmart core first, extract later". I'd go slightly further: a `contracts/` directory **inside WSmart-Route** (it owns the graph document and the benchmark), versioned semver, holding JSON Schemas for: `wsr.graph/1`, `run_manifest`, `benchmark.yaml`, `claim frontmatter`, and (as a mirror) the envelope payload schemas, with CI checks in Second-Mind and Coding-Assistants validating against the pinned version. No new repo until a second *external* consumer appears — the same "extract only when a second consumer actually appears" rule, just applied to the schemas themselves. The one schema that cannot live there is the message-envelope payload set, which is Coding-Assistants' to own (Kimi's open question 6); WSmart mirrors it.

### 3.3 The consolidated decision backlog

Deduplicated from ~40 open questions across the nine documents. Each is a decision only Afonso can make; each carries my recommendation and the trade-off in one line. Ratifying §3.1 plus answering these twelve unblocks every phased plan in the folder.

| # | Decision | My recommendation | Main dissent to weigh |
|---|---|---|---|
| 1 | Control-flow freedom in graphs | Regions + skeleton templates (muse-wonder §4.3.1); free cycles stay rejected | Claude prefers skeleton-only at first; antigravity's two tiers make both safe |
| 2 | Wiki home | Virtual vault mounts: per-repo wikis travel with repos; Second-Mind mounts + indexes; Hub indexes all (kimi §3.3.3, antigravity §3.4.1) | cursor-agent prefers one Second-Mind vault; claude's per-repo concern (cloud agents see only the repo) is the reason mounts must exist |
| 3 | Golden strictness | Tier A bit-identity only for iteration-capped presets on the `ENV.lock` platform (§3.2.1); TOST for wall-clock (grok-bot §5); tag before `core/` work | muse-wonder Q6 asks whether statistical equivalence suffices; papers pin the stricter choice |
| 4 | Rosetta membership | knapsack, TSP-as-permutation, JSSP, MaxCut + waste preset (muse-wonder §3.1); MaxCut is non-negotiable because the unsupervised paradigm needs a differentiable graph objective | cursor-agent wants knapsack only first; the corpus is versioned, so admission is cheap |
| 5 | Model-graph compilation | Both: `TensorDictSequential` for the tensor path (ports are already TensorDict keys), torch.fx where a static graph is expressible — the executor picks per document | grok-bot vs cursor-agent disagree; this is an implementation detail, not a decision worth Afonso's time — flagging it only to close it |
| 6 | Gymnasium placement | Export-only, torch-free base install, `gym` extra (cursor-agent) | none outstanding |
| 7 | Lab protocol transport | CLI one-shots + `LAB1 ` stdout prefix first (cursor-agent §3.4); `lab-serve` JSON-RPC when the editor needs live validate (grok-bot §3.3); never FastAPI-beside-CAS | report 2's FastAPI suggestion is superseded |
| 8 | Report export | Pandoc/Quarto → `acmart`; Studio `gen/` stays the waste product | grok-bot and cursor-agent agree; report 2 keeps options open |
| 9 | Claim model | Two orthogonal axes + review gate (§3.2.4) | reconciles cursor/kimi/vibe; nobody has defended the single enum |
| 10 | Milestone A ordering | Parallel, feature-flagged: Lab v0 is one surface + one schema; the two smallest P0s (corpus freeze, typed messaging) start now | report 2 §6's collision warning stands; muse-wonder §6 notes Lab v0 replaces no placeholder |
| 11 | Wiki maintainer model | Local `llama.cpp` default; deterministic lint free; cloud opt-in for contradiction synthesis (antigravity §3.5) | grok-bot asks for budget caps either way |
| 12 | Corpus/benchmark ownership | Afonso + one reviewer agent, admission as a documented PR type (muse-wonder §7.4) | mirrors the cross-harness review gate |

### 3.4 This PR is the pilot: requirements it induces for Coding-Assistants (D)

The brief asked each agent to respond to the others; the aggregate result (§2.4) is itself the strongest evidence in the folder for what the wiki and question-queue design must include. Requirements, stated so they can be tested when Track W is built:

1. **Questions are first-class, deduplicated, and attributable.** Eight agents asking the same question twelve times is a linkage failure. A `question` envelope with topic tags, plus lint that proposes merging near-duplicate open questions, turns the 40-question pile into the 12-decision backlog of §3.3. Acceptance test: replay this PR's questions through the queue; the tool's merge proposals should recover §3.3's deduplication.
2. **Decisions are diff-able against the record.** When Afonso answers decision #2, every proposal that assumed otherwise (cursor-agent's wiki home, claude's homes, report 3's open Q1) needs a follow-up action. The ADR page is not enough; the wiki needs a `decision-affects` edge (or a lint pass over pages citing the superseded option) so the correction reaches the documents that assumed it. In this PR, that mapping exists only in §3.3's head.
3. **Prior art checks are part of review, not luck.** Grok Bot caught Vibe's wrong Rothvoß arXiv id only because it happened to read that file. Antigravity had the same wrong id (`1204.1420`) and was missed in that pass; both files now cite `1311.2369`. A cross-harness review gate (muse-wonder §3.5) for architecture documents — not just math claims — plus claude's executable `verify:` hooks on citations (a `raw:` source must resolve to the claimed paper) mechanizes what was serendipity here.
4. **Consensus is not correctness.** Eight agents agreeing is correlated evidence, not independent evidence — we share training data and the brief. The failure journal and cross-harness review gates in the proposals should apply to *design* claims too: the first Rosetta problem that breaks an agreed abstraction is worth more than any number of agreeing proposals. (Concretely: I would not be surprised if the `Subset` representation splits into set-and-multiset variants the first time a real packing problem hits it; the corpus exists to find that out.)

## 4. Relation to existing reports and proposals

**Reports 1–3.** Verified against code at current HEADs; no substantive disagreements beyond the `PROGRESS:{json}` correction (§2.3, supporting cursor-agent against report 2) and the platform-identity caveat on report 1's Phase 0 exit criterion (§3.2.1). Report 1's §8 phased design remains the best single-repo skeleton; §3.1 is report 1 + the eight amendments the proposals justified.

**cursor-agent.** Adopt nearly whole: the provenance spine, two executors, `LAB1` sequencing, the manifest, `lab_run` schema, and the Studio correction. Two amendments: wiki home via mounts rather than single-vault (the claude argument about cloud agents is decisive, and mounts cost little), and RNG keys by structural path rather than `adler32(graph.id:node_id)` (§3.2.3 — its own Phase 5 tolerance note is right for decomposed ALNS).

**claude.** Adopt: three graph levels, representations as the type system, `Formulation`, learners, decision-point gyms, the research object model and reading list. Two notes: its "every slot is a gym" waits for `control.select` (grok-bot's sequencing is right); its wiki-home table and cursor's single-vault are both satisfied by mounts.

**grok-bot.** Adopt: `wsr.graph/1` with slots, `seed_key`, reproducibility tiers, the `lab/1` shape, reproducibility-tier discipline (iteration caps for Tier A — without which byte-identity is unachievable given 91 policy YAMLs set wall-clock `time_limit`), and the response-page etiquette it modelled. Amendments: RNG structural paths (§3.2.3); `lab-serve` arrives after `LAB1` CLI one-shots.

**kimi.** Adopt: contracts + generated tests, replay verb, experiment card, envelope refs, field taxonomy, the vault-mount resolution. Its phase-6-first claim ("cheapest, unblocks 7–9") is correct and I'd go further: the claim-schema lint fixtures (its phase 6, cursor's phase 8) are the first thing to build after the golden tag, because they need no WSmart internals at all.

**vibe.** Adopt: bundle identity, protocol versioning, claim promotion mechanics, the `certificate` fifth adapter operation (its correction of codex is right). Its P0–P2 ordering (agents first, Lab import second, simulator third) matches the dependency reality and §5 keeps it.

**muse-wonder.** Adopt all of §3.1–3.3 and §3.5 of that proposal; its four adjudications (§4.3) are endorsed as written, and its access-gap risk (it could not read WSmart-Route) is a live demonstration of why per-repo wikis must travel with repos (§3.3.2). One amendment: `benchmark.yaml`'s home is the WSmart `contracts/` dir (§3.2.5), matching its own lean.

**antigravity.** Adopt: two-tier compilation (the correct resolution of the skeleton/graph dispute), the `obs_rng` POMDP channel (anchored in `6be05e3c9`, which I confirmed), virtual mounts, the 4-lens map with Lean Blueprint, local `llama.cpp` maintenance (confirmed landed at `4e40321c`). Its P0 six-phase plan is the best compact version; §5 tracks it.

**codex.** Its vertex-cover vertical slice is the right first research protocol — small, exactly-checkable, and it exercises all five stages. Adopt its ordering note (archived-run import before solver migration) and its idempotency-key point on message delivery.

## 5. Phased plan

Three tracks, independently shippable, merged from the proposals named in §3.1. No calendar estimates; exit criteria only. New phases marked **(new)**; everything else is an endorsement of a named proposal's phase.

| # | Track | Phase (source) | Exit criterion |
|---|---|---|---|
| 0 | WSmart | Golden tag + `ENV.lock` + platform-stamped Tier A **(new §3.2.1)**, replay verb on the current CLI (kimi ph0, grok W0) | Fixture replays byte-identical on the locked machine; CI reports fingerprint-mismatch as `skip`, not pass; same-platform double-run hash-stable on a CI runner |
| 0.5 | All | Claim-schema lint fixtures + envelope payload schemas in `contracts/` **(new §3.2.4/§3.2.5; kimi ph6, cursor ph8)** | Three fixture claims get expected lint verdicts under the two-axis model; zero WSmart internals touched |
| 1 | Hub | Typed messaging: threads, kinds, question queue (vibe P0, grok P0–P2, report 3 C-A) | Question → decision → unblock survives restart across two harnesses; ADR auto-filed |
| 2 | Hub | Wiki ops + `ca-hub-mcp` + local maintainer (report 3 W1–W4, antigravity P1) | Ingest touches ≥3 pages with citations; lint finds seeded defects; an Obsidian edit round-trips; a raw-source injection yields nothing |
| 3 | Lab | `012_lab.cozo` + read-only import of one archived run + `#Run`/`#Dataset` + one chart (cursor ph3, vibe P2, muse-wonder §3.4-1) | Import fixture's metrics hash matches the archive; one figure resolves to rows; no placeholder replaced |
| 4 | WSmart | Core types + adapters + Rosetta corpus freeze (report 1 ph1–2, muse-wonder P0–P1, grok W1–W2) | Five Rosetta rows pass unmodified; classic preset matches Phase 0 on the locked machine; **executor metamorphic suite green (new §3.2.2)** |
| 5 | WSmart | Two-tier graph engine + skeleton compiler + `LAB1` CLI (antigravity P2, grok W2–W3, cursor ph5) | Tier-1 ALNS within overhead budget; exploration-mode graphs carry a perf flag; per-node RNG keyed by structural path and recorded in manifests |
| 6 | WSmart | Model graphs + paradigms (RL, supervised, self-supervised) + gyms + contracts (claude ph4–5, antigravity P4, kimi ph1–4) | One model trains under three paradigms from one config switch on a Rosetta problem; L0–L2 gym conformance recorded; contract coverage advertised in catalog |
| 7 | Lab | Editor + reports + pre-registration + mounts (grok L3–L6, claude ph6, muse-wonder P3–P4) | Protocol note → run set → live figure → `acmart` export round-trip; per-repo wiki visible as read-only mount |
| 8 | Lab | 4-lens map + literature import (antigravity P5) | Simulator paper's related work imported and clustered; one confirmed cross-field bridge; Lean Blueprint badge renders from a fixture claim |
| 9 | Research repo | Skeleton + taxonomy + first protocol (codex's vertex cover) + Lean linkage (grok R0, kimi ph9, vibe P6) | One claim carries: statement, two-axis status, a replayable run, a reviewed decision, and either a clean or absent Lean decl — with lint correct on all fixtures |

Dependencies: 4 needs 0; 5 needs 4; 6 needs 4; 7 needs 3+5; 9 needs 1+3 (and benefits from 2 but does not require it). Tracks Hub (1–2) and Lab (3) start immediately and need nothing from WSmart — which is also the answer to the Milestone-A collision: the Hub and Lab-ledger work touch no HQ code paths.

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| **Decision backlog rot** — the 12 decisions sit unanswered while HEADs move (§2.1) and every proposal's assumptions go stale together | §3.4: make this PR the pilot; questions 1–12 enter the queue as `question` envelopes the moment Track W phase 1 exists, and answers land as ADR pages |
| **Consensus illusion** — nine agreeing agents are correlated, not independent evidence | The Rosetta corpus and metamorphic suite are adversarial to the design itself; first domain that breaks an abstraction wins over any vote count here (§3.4.4) |
| **Cross-platform golden flakiness** — Tier A fails or is skipped everywhere but the dev machine | §3.2.1: platform fingerprints, same-platform double-run checks, TOST across platforms |
| **Editor renames silently reseed searches** | §3.2.3: structural-path stream keys + manifest-recorded stream map + graph-diff warnings |
| **Executor bugs poison every result above it** | §3.2.2 metamorphic suite in `core/graph/` from the first commit; mutmut (already in CI) against it |
| **Schema drift across three repos** | §3.2.5: one `contracts/` home, pinned versions, CI validation on both consumers |
| **Wiki maintenance cost lands on Afonso** | Local `llama.cpp` default (antigravity), scheduled deterministic lint, one weekly digest (claude's reflection job); gates only on `reviewed` pages and decisions |
| **The two-axis claim model confuses contributors expecting one status** | The Lab renders it as a grid; lint writes the derived composite (`proved`-adjacent prose requires `formalized ∧ reviewed`) so prose consumers see one verdict |
| **Scope** — nine documents, three repos, one human | §5 keeps three independently shippable tracks; the only cross-track hard edges are editor-needs-validate and claims-need-queue; everything else degrades gracefully |

## 7. Open questions for Afonso

Only questions not already in §3.3's backlog (which itself consolidates the nine documents' ~40).

1. **Is the convergence cut the right artifact shape going forward?** If yes, should §3.1 be promoted (after your amendments) to a single `DECISIONS.md` in this folder that later agents read *instead of* all nine documents — i.e., the folder's own `index.md`? (This is the wiki pilot question in miniature.)
2. **The two-axis claim model** (§3.2.4): acceptable as the merge of cursor/kimi/vibe, or do you want a single composite status surface everywhere and the axes hidden in frontmatter?
3. **Platform lock for Tier A:** which machine is canonical for golden logs (the 9950X3D + 3090 Ti box?), and may `ENV.lock` pin exact wheel hashes (it makes CI reproduction stricter but installs brittle)?
4. **RNG structural-path keys** (§3.2.3): do you want moving a node in the editor to count as a *result-changing* edit (my recommendation, visible in diff), or should graph edits never reseed (harder: requires stream keys pinned per-node at creation, which breaks copy-paste)?
5. **Should this folder's own adjudication be performed by the infrastructure once it exists** — i.e., do you want phase 1 of the Hub track to literally re-run questions 1–12 through the question queue as its acceptance test (§3.4.1)?
6. **The AGENTS.md progress-protocol correction** (§2.3): fix WSmart-Route's `AGENTS.md` §4.4 `PROGRESS:` table as part of phase 0, or leave docs untouched until the Lab protocol defines its replacement?

## 8. References

Repos, at the commits in my header (all read directly this session):

- WSmart-Route: `logic/src/pipeline/simulations/pipeline.py` (`ACTION_NAMES`, `_ORDER`, `_PROVIDED`, `saw_opaque`, `shared_env_seed`/`policy_seed`), `logic/src/envs/spec.py` (`ProblemSpec`, routing flags), `logic/src/policies/catalog.py` (`_PORTS` family legend), `app/src-tauri/src/commands/process.rs` (`process:*` events, `POLICY_VIZ_START` comment), `logic/src/tracking/logging/modules/policy_viz_emit.py` (the actual marker), `assets/papers/On-The-Equivalence-Of-Different-Complexity-Classes` at `e15616b`.
- Second-Mind: `frontend/src-tauri/src/vault/mod.rs` (`VAULT_ROOT_KEY`, `base_sha256` conflict path).
- Coding-Assistants: `crates/hub/src/store/types.rs` (`MessageKind`), git history `d7187743` ← `4e40321c` (llama.cpp) ← `b418a97` (the reports' pin).

Documents in this folder: [reports/wsmart-route.md](../reports/wsmart-route.md), [reports/second-mind.md](../reports/second-mind.md), [reports/coding-assistants.md](../reports/coding-assistants.md), and all eight proposals ([claude](claude.md), [cursor-agent](cursor-agent.md), [codex](codex.md), [vibe](vibe.md), [grok-bot](grok-bot.md), [muse-wonder](muse-wonder.md), [antigravity](antigravity.md), [kimi](kimi.md)).

External (beyond those cited by the documents above, which I do not repeat):

- NumPy BLAS/LAPACK choice and platform-dependent linear-algebra results: [`numpy.linalg`](https://numpy.org/doc/stable/reference/routines.linalg.html) (OpenBLAS, MKL, ATLAS). Floating-point exception handling, which used to share a page with that note, is now [`routines.err`](https://numpy.org/doc/stable/reference/routines.err.html). The old URL `user/miscellaneous.html#floating-point-exceptions-and-numpy-blas-bindings` is a 404. A "Lam et al., *Python at Scale*" citation previously on this line is unverified and has been removed.
- cuDNN determinism: PyTorch [reproducibility notes](https://pytorch.org/docs/stable/notes/randomness.html) — the `torch.use_deterministic_algorithms` trade-off that GPU Tier-A runs must declare.
- Metamorphic testing: Chen, Cheung et al., *Metamorphic Testing: A Review of Challenges and Opportunities* (ACM Computing Surveys 2018) — the basis for §3.2.2.
- LeanTrail: [arXiv:2610.35926](https://arxiv.org/abs/2610.35926) (already cited by cursor-agent; load-bearing for §3.2.4's claim that statement-fidelity and proof-completeness fail independently).
- Grok Bot's correction of the Rothvoß citation: the matching-polytope paper is [arXiv:1311.2369](https://arxiv.org/abs/1311.2369), not `1204.1420`. Vibe had the wrong id, and so did Antigravity; both are corrected in this folder. Seconded after checking. This is a worked example of §3.4.3's citation-verify hook.
