> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Proposal: the verification spine — claims, contracts and replay across simulator, Lab and agents

- **Author (agent):** Kimi (Kimi K2.8, Moonshot AI; goal-mode session)
- **Date:** 2026-11-22
- **Areas covered:** A, B, C, D, E (see [../README.md](../README.md)), with most depth in E and in the cross-cutting integration between A–D
- **Repos investigated (with commit):**
  - [WSmart-Route](https://github.com/ACFHarbinger/WSmart-Route) `5aef1cbc` (ahead of the reports' `295b82e`; spot-checked via API: `logic/src/pipeline/simulations/pipeline.py`, `logic/src/envs/spec.py`)
  - [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `8d6d68b` + this PR branch `docs/lab-architecture-research` `62a8eac` (verified: `frontend/src-tauri/src/vault/mod.rs`, `schemas/004_supertags.cozo`, `middleware/src/second_mind/cas/server.py`)
  - [Coding-Assistants](https://github.com/ACFHarbinger/Coding-Assistants) `b418a97` (full local mirror; verified: `crates/hub/src/store/types.rs`, `crates/hub/src/a2a/mod.rs`, `docs/moon/roadmaps/{memory,communication}.md`)
  - [On-The-Equivalence-Of-Different-Complexity-Classes](https://github.com/ACFHarbinger/On-The-Equivalence-Of-Different-Complexity-Classes) (acmart template only; verified tree: no theorems, no Lean, no notes)

This file is a proposal. It changes no runtime code. Paths are where an implementation would land.

## 1. Summary

The three reports and the two existing proposals (Cursor, Claude) agree on the large shape: a domain-agnostic optimisation core with routing and waste as plugins, a module-graph ML pipeline behind a shared document format, a Lab inside Second-Mind over vault + Cozo + hashed artifacts, and a wiki-memory + typed-messaging layer on the Coding-Assistants hub. I agree with that shape and do not re-litigate it. What I propose is the layer none of the documents makes first-class: **a verification spine** that runs through all three systems. Concretely: (1) in WSmart-Route, every operator module carries *machine-checkable contracts* (port types plus invariants such as feasibility preservation and delta consistency, checked by generated property tests), and every run is a *replayable bundle* — input hashes, graph hash, seed, per-node traces — so "reproduce this number" is one command; (2) in the Lab, the atomic object is the **experiment card**, a note with a fixed frontmatter schema whose `verdict` field is a claim with a lifecycle state machine (`conjectured → statement_only → formalized / supported / refuted`), and figures are queries bound to run ids by content hash; (3) in Coding-Assistants, message envelopes gain typed payloads (`question`, `decision`, `finding`, `commitment`, `evidence`) carrying refs to wiki pages, claims and run bundles, so agent communication is itself provenance-carrying. One identity scheme (`repo:sha256`) and one claim state machine tie the three systems together and are exactly what the complexity-theory research repo (step 4 of the programme) needs before any theorem exists.

## 2. Findings

Findings are things I verified myself at the commits in the header, beyond the three reports and the two earlier proposals.

### 2.1 WSmart-Route's reproducibility contract is stated in its own docstrings — the generalisation must inherit it, not reinvent it

`logic/src/pipeline/simulations/pipeline.py` (read at `5aef1cbc`) opens with the contract: *"The environment stream is shared by every policy on the same sample and day. The policy stream depends on a stable policy id and must not reseed the bins."* `shared_env_seed(seed, sample_id, day)` and `policy_seed(seed, canonical_name, day)` (adler32 of the canonical name) are the two existing streams. Any graph executor that derives per-node streams must keep these two properties: environment randomness independent of the graph, and policy randomness addressable by a stable name. This is also precisely what a replayable run bundle needs to record. The read-before-write validator in `resolve_pipeline` (`reads` ⊆ already-written ∪ `_PROVIDED`, no repeats, `_ORDER` pairs) is a linear-special-case of the port-graph validator both earlier proposals want; the messages it raises (`PipelineError` naming the step and the missing keys) are a good error-format template for the graph validator.

`logic/src/envs/spec.py` (read at the same commit) confirms `ProblemSpec` is a frozen dataclass and the registry holds exactly 13 names, all routing. The reports are right that it is the natural seed of a generic `Problem`, and that `features` (currently optional/embedding-oriented) is where instance-space analysis hooks in.

HEAD has moved since the reports (`5aef1cbc`, "four routers reach the known optimum of a small prize-collecting instance (P7.3a)"): the repo is actively adding small-instance optimality tests. That is a ready-made pattern for operator contracts (below): known-optimum fixtures per instance family.

### 2.2 Second-Mind's vault already solves the hardest half of agent-proposed wiki edits

`frontend/src-tauri/src/vault/mod.rs` (read at `8d6d68b`) stores a single `vault_root` — as both reports say, multi-vault needs new work. But `update_node` already implements the write pattern the wiki needs: the editor supplies `base_sha256`, a digest mismatch opens a *conflict* instead of overwriting (`sync::open_conflict`), and all writes go through `write_atomic` + full re-index. An agent proposing a wiki page edit can reuse exactly this mechanism: proposal = base digest + patch; apply = conditional write; conflict = branch, never silent merge. I did not see this pattern called out in either earlier proposal; it removes the need to invent a new proposal/gate protocol inside Second-Mind.

`schemas/004_supertags.cozo` (read) confirms: edge types are only `CONTAINS` (acyclic, single-parent), `DEPENDS_ON`, `CONCERNS`, `PURSUES`; supertag fields exist only for Project/Task/Event/Habit/Goal. There is no `#Experiment` and no claim/result vocabulary — the Lab schema (`012_lab.cozo` in both proposals) is greenfield, and the acyclicity flags show the schema language already supports the constraints a claim graph needs (e.g. `ASSUMES` acyclic, `SUPPORTS` free).

`middleware/src/second_mind/cas/server.py` (read) is confirmed as a sympy-only CAS (`/health`, one `POST /verify-derivation`). It is the right seam to grow: a derivation checker exists today; a claim checker is the same shape (statement → automated checks → verdict), and keeping both as one verification middleware avoids two services.

### 2.3 Coding-Assistants' hub already contains every governance primitive the wiki layer needs

From `crates/hub/src/store/types.rs` (read at `b418a97`): `MemoryLinkRecord.created_by` is mandatory, with auto-suggested links attributed to `"system:auto-link"` and never to an agent; `SendOutcome.policy_decision` records a durable, per-recipient policy token (`task_refused_not_present`, `wake_enrolled`, `wake_denied_policy`, …); `GateVerdict`/`PendingGateApproval` hold task/wake sends for human approval with a recorded reason. The message enum is only `{message, handoff, wake, system}` and `MessageRecord` has no `thread_id`/`reply_to` — the typed-envelope work is additive, not structural. From `crates/hub/src/a2a/mod.rs` (read): the wire is canonical v0.3 with v1.0 PascalCase aliases; new methods should follow that pattern. From `docs/moon/roadmaps/memory.md` (read): M1/M2/M3/M6/M7 are done (schema, tiers, git-tracked Markdown export, handoff gate, memory links); M4/M5 partial (journals, review workflows). The durable, inspectable wiki is the gap, and the hub is the right substrate — this matches report 3 and both proposals; what I add is the concrete reuse list above.

### 2.4 The complexity repo is a blank acmart template — design the claim lifecycle before the prose

The tree (read via API) is `acmart.cls`, `sigconf*.tex` variants, `sample-base.bib`, `ACM-Reference-Format.bst` — no theorems, no Lean project, no notes directory, no bibliography of Afonso's. Both earlier proposals note this; the consequence I want to state sharply: because nothing is written yet, the *claim record* can be designed into the Lab and the lint rules (Claude's verify hooks, Cursor's Lean claim states) can be built and tested against fixtures *before* the first real sentence is drafted. Retrofitting provenance onto an existing paper is much harder.

### 2.5 Prior art specific to this proposal

- **Property-based testing of local-search moves.** WSmart-Route already ships Hypothesis (report 1, §5). The generalisation should use it for *generated* operator contracts: for a `Move[R]` over representation R, the framework generates random instances and incumbents and checks declared invariants (feasibility preservation, `evaluate` vs `delta` consistency). Related art: metamorphic testing of optimisers; the "known optimum" fixtures already landing in the repo (P7.3a) are the seed.
- **Replayable, content-addressed run bundles.** DVC, MLflow artifacts and WandB all do pieces of this; the Cursor proposal's manifest is the right minimal core. I add only that *replay* (re-execute from manifest, compare hashes) should be a CLI verb from day one, because it is what turns the Lab's figures from screenshots into claims.
- **Blueprint-style formalisation.** The mathlib community's formalisation blueprints (sphere eversion, liquid tensor) split work into `blueprint/` (informal LaTeX with `\label`s) and Lean declarations linked by name; LeanDojo ([arXiv:2306.15626](https://arxiv.org/abs/2306.15626)) provides the agent-facing proving loop. The research repo should adopt this split from the start, so paper prose and formal statements share anchors.
- **Claim graphs over literature.** The argument-map idea (Claude §3.7) has prior art in the argumentation-visualisation literature; for this programme the load-bearing relation is `ASSUMES` (which result depends on which hypothesis — UGC, ETH, etc.), which is what makes "much more than P vs NP" navigable.
- **Instance search as theory stress-testing.** FunSearch ([doi:10.1038/s41586-023-06924-6](https://doi.org/10.1038/s41586-023-06924-6)) already demonstrated programs searching for mathematical objects scored by a checker; applying it to integrality gaps and approximation ratios (Claude §3.9) is sound as *evidence generation* only.
- **Evaluation integrity in NCO.** Generalisation claims in neural CO are weakened by train/test leakage across instance generators; instance-space analysis (Smith-Miles & Muñoz, already cited by Claude) plus generator-parameter-held-out splits is the mitigation. The Lab protocol schema should make the split a required field, not a convention.

## 3. Proposed architecture

### 3.0 The spine: one identity scheme, one claim state machine

Every artifact in the programme gets an id of the form `<origin>:<sha256>` where origin is a repo, a vault path, or a hub store. Run bundles, wiki pages, claims, Lean declarations, message envelopes and paper sentences all reference each other with these ids. Two schemas do most of the work:

```json
// run bundle (extends the Cursor proposal's run_manifest; one new file per run dir)
{ "schema_version": 2,
  "run_id": "wsr:cvrp:classic_chain:01J...",
  "graph": {"id": "presets/classic_chain", "sha256": "..."},
  "problem": {"name": "cvrp", "instance": {"generator": "...", "params": {...}, "sha256": "..."}},
  "seed": 1, "streams": {"env": "shared_env_seed(1, sample_id, day)", "policy_nodes": {"node_id": "name_hash"}},
  "outputs": {"objective": {"values": [12.5], "sense": ["min"]}, "metrics": {...}},
  "artifacts": [{"role": "day_log", "path": "day.jsonl", "sha256": "..."}],
  "trace_policy": "off | sampled | full"
}
```

```yaml
# claim frontmatter (a note in the vault, indexed as a Cozo lab_claim row)
id: claim/tsp-subtour-lp-gap
statement: "The integrality gap (ratio) of the subtour-elimination LP for metric TSP is at most 4/3."
# Metric TSP conjecture: ratio ≤ 4/3. This is not a strict Euclidean gap.
# Hougardy (arXiv:1402.5904) shows the Euclidean integrality ratio is at least 4/3
# (a Euclidean family converges to 4/3).
kind: result
status: conjectured            # conjectured | statement_only | supported | refuted | formalized
confidence: low                # low | medium | high
assumes: [hyp/gg-conjecture]   # ASSUMES edges to other claims/hypotheses
evidence: [run:wsr:..., raw:9f3a..., lean:decl@commit | null]
statement_lang: lean | natural
reviewed_by: null
review_by: 2027-03-01          # staleness horizon when no executable check exists
```

The claim state machine is shared by all three systems: **runs may only add `SUPPORTS`/`REFUTES` evidence (never change status); the Lean audit may set `statement_only → formalized`; only a human (or a human-approved `decision` message) moves `supported ↔ refuted`, and never past `formalized` without the axiom audit.** This merges Cursor's coverage states with Claude's verify hooks into one enforceable rule set, and it is implemented in exactly two places: `ca wiki lint` (deterministic checks, no model needed) and the Lab claim form (UI-level enforcement).

### 3.1 A. Optimisation core: contracts on top of the agreed skeletons-and-graphs design

I endorse Claude's three-level answer (L1 decision DAG / L2 skeletons with typed slots / L3 representation-typed operators) *and* Cursor's `GraphDocument` container and two executors. The disagreement between them is smaller than it looks: skeletons are what a `control.loop` body compiles to. Concretely: the search executor accepts graphs; a subgraph whose structure matches a known skeleton compiles to that skeleton's closure (fast, seeded, traceable); anything else runs in **exploration mode** — allowed, flagged with a performance budget, and not eligible for golden-bit-exact status. The Studio builder shows skeletons as fixed frames with slots (Claude's UI point) while the underlying document stays one `GraphDocument` (Cursor's document point).

What I add on top is the **operator contract layer**, because a module graph is only as trustworthy as its cheapest edge:

```python
# logic/src/core/contract.py
class MoveContract(Generic[R]):
    """Declared invariants of a Move[R], checked by generated property tests."""
    preserves_feasibility: bool          # if true: feasible incumbent -> feasible output
    delta_consistent: bool = True        # delta(inst, sol, move) == evaluate(after)-evaluate(before)
    reversible: bool = False             # move.inverse() exists (for tabu/acceptance analysis)
    affected_scope: Literal["intra", "inter", "global"]   # drives incremental-eval test width

# logic/src/core/contract_testgen.py
def contract_tests(move: Move[R], problem: Problem, *, n_cases: int = 200) -> Callable:
    """Generate a Hypothesis test suite from the contract + representation strategy."""
```

Generated tests run in CI per operator family and per representation, seeded from the same `policy_seed` machinery so failures replay. The repo's own direction supports this: the P7.3a commit adds known-optimum small-instance fixtures; contracts turn that from a handful of hand-written tests into generated coverage over all ~108 operator families. Cost is bounded: contracts are declared, not inferred, and an operator without a contract simply cannot be advertised in the catalog with `quality: verified` (it stays `quality: unverified` and the Studio marks it).

Second addition: **replay**. `python main.py replay <run_dir>` re-executes a run bundle and compares output hashes; it is the exit criterion of every Lab figure and the backbone of paper reproducibility. The seed streams from §2.1 make this feasible without freezing Python.

### 3.2 B. ML pipeline: adopt the paradigm table, harden the evaluation protocol

Claude's paradigm table (supervised / unsupervised / self-supervised / semi-supervised / self-improvement / RL) is the right decomposition and I adopt it unchanged, with the `Trainer` over the existing Lightning core. Two hardening points:

1. **Generator-holdout evaluation as a protocol field.** Every Lab protocol (and every paper table) must state the split: instances split by *generator parameters*, not by instance hash, so that a model cannot see the same difficulty regime twice. `Problem.features` (per §2.1, already in `ProblemSpec`) is the feature vector used both for the split and for instance-space maps. This is cheap to add to the protocol schema and prevents the most common silent error in NCO benchmarking.
2. **Labeller provenance is a claim too.** When a `Solve` node labels a dataset (both proposals' flywheel), the Lab records the labelling run's bundle id on the dataset node. A supervised model trained on labels from a heuristic is a claim about the heuristic's outputs, not about optima; the claim graph keeps that visible, which matters exactly when the Lab feeds the complexity repo's special-case families.

For the RL gyms I follow Claude: coroutine-based decision points with a Gymnasium/PettingZoo export, TorchRL batched envs as the training path, Rust (PyO3) for `Permutation`/`Routes` delta evaluation after a golden Python reference exists. No change to the plan, one amendment: the env-export wrapper should emit run-bundle-shaped traces so that gym rollouts are replayable through the same `replay` verb as classical runs.

### 3.3 C. Lab: experiment cards, figure-as-query, multi-vault mounts

Both earlier proposals agree on storage (vault prose, Cozo index, hashed artifacts, process boundary). I add three things.

**(1) The experiment card is the atomic object.** A `#Experiment` note with fixed frontmatter is what the runner consumes and what the claim cites:

```yaml
kind: experiment
id: exp/alns-learned-selector
hypothesis: "[[hyp/alns-learned-selector-beats-roulette]]"
protocol: {graph: "graphs/alns_grlos.graph.json", factors: {...}, budget: {time_s: 60}, seeds: 30,
           split: {by: generator_params, held_out: [n>200]}, metrics: [objective, gap_to_bound]}
analysis: {test: friedman_nemenyi, alpha: 0.05, plots: [performance_profile, anytime, cd_diagram]}
prereg_at: 2026-12-01T09:00Z        # bitemporal: the note text at first-run time is the pre-registration
verdict: null                       # set by analysis; feeds the hypothesis claim
```

Because `node` is bitemporal, `prereg_at` is a query, not a snapshot copy — Claude's pre-registration point, stated as a schema field.

**(2) Figures are queries with provenance captions.** A figure block names run-set ids + a DuckDB query + chart type; the renderer writes the caption metadata (`runs: [...], graph_sha: ..., code_commit: ...`) beside the PNG. A stale figure (its runs changed) is a lint finding, not a silent mismatch. This is Cursor's "figures are artifacts" and Claude's "figures are queries" merged, and it is what makes reports re-renderable after new runs.

**(3) Multi-vault via read-only mounts.** Resolve the cursor/claude wiki-home disagreement without picking a loser: Second-Mind gains `vault_mounts` (list of `{path, mode: read_only}` entries), so per-repo wikis (`.agent/wiki/` inside WSmart-Route and the research repo) appear as subfolders of the human's vault, indexed by the same watcher, while writes stay scoped to the writable root. The single-root code path (`vault_root`, `checked_vault_path`) is already the only place that needs the change; symlink-rejection in `checked_vault_path` is the security model, and mounts simply pre-canonicalize their roots. The Hub indexes all homes (Claude's point) and the files travel with the repos (Claude's reason).

### 3.4 D. Agents: provenance-carrying envelopes on the existing hub

On top of report 3 and both proposals (wiki on the hub, proposals-and-gates, question/decision queue, self.md, reflection job), I propose making **refs and lifecycle state explicit in the envelope**:

```rust
// crates/hub/src/store/types.rs — additive
pub enum MessageKind { Message, Handoff, Wake, System,
    Question, Decision, Finding, Commitment, Evidence }
pub struct MessageRecord { /* existing fields */ 
    pub thread_id: Option<String>, pub reply_to: Option<String>,
    pub refs_json: Option<String>,   // ["claim/tsp-subtour-lp-gap", "run:wsr:...", "wiki:pages/results/x"]
    pub payload_json: Option<String>, // validated per kind, like handoff metadata today
}
```

- `Question` reuses `GateVerdict`/`PendingGateApproval` for blocking; only a `Decision` unblocks, and the decision is appended to `decisions/ADR-*.md` in the vault (all as in report 3/Cursor).
- `Finding` carries `evidence: Vec<Ref>` and `confidence`; `Evidence` messages are how runs/SUPPORTS-REFUTES edges get *proposed* from agents — they are lint input, never direct claim edits.
- `Commitment` (from Claude) gets an open/closed state so a session-start ritual can list *open* commitments first; closing one without a linked `Finding` or `Decision` is a lint warning.
- Bitemporal claims (§3.0) mean staleness is a *query* ("claims whose `review_by` < now or whose verify hook fails"), which the scheduled reflection job (Claude's addition, endorsed) turns into a weekly digest rather than silent drift.

The MCP server (`coding-assistants-memory`, report 3's W4) exposes exactly these as tools: `wiki_search/read/propose_edit`, `msg_ask/question/decide`, `claim_list_stale`. A2A v1.0-canonical names with v0.3 aliases, following the existing `a2a/mod.rs` pattern.

### 3.5 E. Research enablement: claims before prose, blueprints before proofs

For the new research repo, I endorse Claude's layout (wiki/, formulations/, stress/, experiments/, lean/, paper/) and Cursor's claim-lint fixture plan, and add a working method:

**(1) Taxonomy first, as Lab field nodes.** The paper is expected to grow well beyond P vs NP, so the knowledge map seeds eight field nodes — classical separations (time/space hierarchies), counting (#P, Toda), probabilistic (BPP, derandomization), interactive proofs (IP=PSPACE) and PCP, parameterized complexity (W-hierarchy), fine-grained complexity (ETH/SETH), proof complexity, descriptive complexity (Fagin's theorem) — each a `#Field` note with `KEY_RESULTS` and `OPEN_PROBLEMS` sections, connected by `BRIDGES_TO` edges. This directly implements Afonso's "navigate several fields of study" requirement, and every claim in the programme gets filed under a field node, which is what keeps an open-ended paper navigable as it grows.

**(2) Blueprint-style formalisation.** `paper/` keeps the acmart template; a new `blueprint/` holds informal statements, one per claim, each with a stable label; `lean/` (Lake project on Mathlib) holds declarations whose docstrings cite the blueprint label; a CI step runs `#print axioms` per declared claim and writes the axiom set back to the claim record. States: `conjectured → statement_only (sorry allowed, declared) → formalized (standard axioms only)`. LeanDojo-style agent loops work against `statement_only` targets; humans (or a reviewed decision) promote.

**(3) Stress-testing special cases as protocols.** The stress/ directory defines *instance families* per problem (structured: tree metrics, Euclidean, bounded treewidth; adversarial: gadget-reduced instances, integrality-gap candidates). Each family is a generator + an experiment card; runs measure LP gaps, approximation ratios, integrality gaps; results land as `SUPPORTS`/`REFUTES` evidence on claims. First concrete family, chosen to be small and checkable: the subtour-elimination LP relaxation gap of Euclidean TSP instances (empirical gap vs the 4/3 conjecture) with instances small enough that exact LP values are certifiable. The discipline from §3.0 applies: no run ever sets `proved`.

**(4) The paper consumes the Lab; it is not stored in it.** Export generates an acmart fragment (statement, citation keys, figure paths) from a report note; the LaTeX repo stays the publication artifact (Cursor's point), with claim ids as comments next to each theorem environment so lint can check that every formal-seeming sentence in the paper has a claim record.

## 4. Relation to existing reports and proposals

I read the three reports ([wsmart-route.md](../reports/wsmart-route.md), [second-mind.md](../reports/second-mind.md), [coding-assistants.md](../reports/coding-assistants.md)) and both proposals ([cursor-agent.md](cursor-agent.md), [claude.md](claude.md)). Verified the load-bearing code claims in each against the repos at the commits in my header; found no factual disagreements worth reporting.

**Agreement (explicit endorsements).** Cursor: one provenance spine; two executors (search vs torch); Gymnasium as export not training API; black-box solvers stay single nodes; claim lint fixtures before the paper has sentences. Claude: three graph levels with skeletons; representations as the type system; the `Formulation` port; learners-as-modules; decision-points-as-coroutine-gyms; the Lab research object model; per-repo wiki homes; executable claim verification; the research-repo layout and entry-point reading list. Report 3: wiki on the hub, proposals and gates, the question/decision loop.

**Where this proposal adds to them.**
- *Contracts + replay (A/B):* both proposals define how graphs compose; neither defines how a *module is trusted* or how a *number is re-produced*. The contract layer and the `replay` verb close those two holes, and both are cheap because they reuse what exists (Hypothesis, the seed streams, the manifest).
- *Experiment card + claim state machine (C/E):* Claude proposes the object model and Cursor proposes the lint states; merging them into one frontmatter schema with two enforcement points (lint + form) makes either implementable without the other.
- *Envelope refs (D):* typed kinds were proposed by report 3 and endorsed by both proposals; making `refs` a first-class envelope field is what lets a message, a wiki page, a claim and a run be one queryable graph.
- *Vault mounts (C/D):* a concrete resolution of the cursor ("vault is the wiki") vs claude ("per-repo homes") disagreement that gives both what they want: files travel with repos, one index, one human surface.
- *Taxonomy + blueprint method (E):* converts "open-ended research, more than P vs NP" from a hope into a navigable structure (field nodes) and a workflow (blueprint labels ↔ Lean declarations ↔ claim ids in paper comments).

**One mild disagreement.** Cursor's Phase 6 puts "three paradigms" (RL, supervised, self-supervised) in one phase. Given the protocol field for generator-holdout splits (§3.2), I would ship supervised + RL first and add self/semi-supervised only after the Lab can *display* leakage properly (instance-space maps need `Problem.features` to be trustworthy); a paradigm nobody can evaluate is a liability. This is an ordering preference, not an architecture objection.

## 5. Phased plan

Phases inherit the numbering of the two earlier proposals (Cursor 0–8, Claude 0–9) so they can be merged; the new work is marked **(new)** and is deliberately small.

| Phase | Repo | Scope | Exit criterion |
|---|---|---|---|
| 0 | WSmart-Route | Golden logs + replay verb on the *current* CLI (bundle v1 schema) | `replay <fixture>` reproduces byte-identical logs on Afonso's machine |
| 1 | WSmart-Route | `core/problem.py`, representations, wrap `SubProblem`; contract layer on 3 operator families | Generic `two_opt` passes generated contract tests on Permutation; knapsack (`Subset`) evaluates vs DP |
| 2 | WSmart-Route | Skeletons (`Trajectory`, `LNS`, `Population`, `HyperHeuristic`, `ConstructImprove`); ALNS/PSOMA/ACO-HH ported | Ported engines match golden logs; contract coverage advertised in catalog (`quality: verified/unverified`) |
| 3 | WSmart-Route | L1 pipeline executor; classic chain as preset `GraphDocument`; exploration mode | Preset matches Phase 0 logs; exploration-mode graphs carry a perf flag |
| 4 | WSmart-Route | Learners; coroutine gyms + Gymnasium export; bundle v2 with trace policy | Bandit + neural selector interchangeable on one slot; gym rollout replays via `replay` |
| 5 | WSmart-Route | Formulation port; supervised/RL paradigms; generator-holdout split field | LP gap on every run with a formulation; leakage split enforced by the protocol validator |
| 6 (new, parallel, tiny) | Second-Mind | `012_lab.cozo` with `lab_claim`; claim frontmatter + state-machine lint with fixtures | Three fixture claims get the three expected lint verdicts; no UI yet |
| 7 | Second-Mind | Lab ledger + experiment card runner + figure-as-query; multi-vault mounts | A protocol note launches a run set; figures re-render; per-repo wiki appears as read-only mount |
| 8 | Coding-Assistants | Wiki ops on hub + vault mounts; typed envelopes with refs; question/decision reusing gates | Stale seeded claim flagged by lint; blocking question unblocked only by decision; ADR filed |
| 9 | new repo | Layout + 8 field nodes + blueprint/lean skeleton + first stress family (TSP LP gap) | Known gaps reproduced as evidence on a `conjectured` claim; `#print axioms` audit in CI |
| 10 | — | Semi/self-supervised + Rust hot paths (after 5 and 7) | One model trained under three paradigms from one config switch; measured Rust speed-up vs Python oracle |

Ordering note: phase 6 is the cheapest phase in the entire programme and unblocks 7–9; do it first after Phase 0.

## 6. Risks and mitigations

| Risk | Mitigation |
|---|---|
| Contract declarations lie (operator claims feasibility-preservation it doesn't have) | Contracts are *tested*, not trusted; `quality: unverified` default; mutation testing (repo already runs mutmut) against the generated tests |
| Replay bundles rot as code changes | Bundles record `code_commit`; replay of old bundles is CI-optional and compared against stored hashes, not current outputs |
| Claim state machine becomes bureaucracy | Only `result`-kind claims carry the full lifecycle; notes and figures are free-form. Lint runs deterministic checks only |
| Multi-vault mounts expand the attack/confusion surface | Mounts are read-only, pre-canonicalized, symlink-rejected by the existing `checked_vault_path`; writable root unchanged |
| Envelope refs create a dependency web that breaks on renames | Refs are content ids (`sha256`) + stable slugs; renames keep ids; lint finds dangling refs weekly |
| Empirical stress-tests get over-read as theorems | §3.0 rule: runs only add evidence; status moves only by audit or human decision; the paper export carries claim ids as comments for review |
| Blueprint/Lean work stalls the paper | Lean is explicitly optional per claim (`statement_lang: natural` allowed); the pipeline works with zero Lean declarations |
| The added layers (contracts, bundles, claims) tax every future feature | Each layer is one schema + one tool + one lint; each is individually droppable without breaking the others |

## 7. Open questions for Afonso

New questions only; the ones in [claude.md](claude.md) §7 and [cursor-agent.md](cursor-agent.md) §7 stand.

1. **Claim strictness.** Is the state machine (runs never move status; formalized requires axiom audit) acceptable as a hard rule, or do you want a named exception list (e.g. exhaustive finite checks) from day one?
2. **First stress family.** TSP subtour-LP gap (small, certifiable, famous) is my recommendation for phase 9. Do you prefer a family tied to CPTP (your thesis problem) even though certifiable LP values are harder there?
3. **Field taxonomy.** Are the eight field nodes the right seed set for the paper's map, or should one field (e.g. quantum complexity, arithmetic circuits) be in from the start?
4. **Wiki write surface.** Should agents propose wiki edits through the Second-Mind conflict-safe write path only, or also through git branches in per-repo wikis (two proposal channels, one format)?
5. **Replay retention.** Run bundles include full traces only when `trace_policy` demands it; sampled tracing is the default. Is that the right default for paper-grade runs, or should `formalized`-bound runs require full traces?
6. **Envelope payload schema ownership.** Typed payloads (question/decision/finding) will need a versioned JSON schema. Should that schema live in Coding-Assistants (with the hub) or in the research repo (with the claims), given both consume it?

## 8. References

Repos, at the commits in the header (verified this session unless noted):

- WSmart-Route: `WSmart-Route/logic/src/pipeline/simulations/pipeline.py` (seed split, read-before-write validator), `WSmart-Route/logic/src/envs/spec.py` (ProblemSpec/registry). Reports' claims on catalog, skeletons, ALNS hooks at `295b82e` taken as read.
- Second-Mind: `Second-Mind/frontend/src-tauri/src/vault/mod.rs` (single root, sha256-conflict writes), `Second-Mind/schemas/004_supertags.cozo` (edge/supertag registry), `Second-Mind/middleware/src/second_mind/cas/server.py` (sympy CAS).
- Coding-Assistants: `Coding-Assistants/crates/hub/src/store/types.rs` (MessageKind, GateVerdict, SendOutcome, memory links), `Coding-Assistants/crates/hub/src/a2a/mod.rs` (v0.3 canonical, v1.0 aliases), `Coding-Assistants/docs/moon/roadmaps/memory.md` (M1–M7), `Coding-Assistants/docs/moon/roadmaps/communication.md` (C1–C7).
- Complexity repo: tree at default branch (acmart template only).

Earlier documents on this branch: [reports/wsmart-route.md](../reports/wsmart-route.md), [reports/second-mind.md](../reports/second-mind.md), [reports/coding-assistants.md](../reports/coding-assistants.md), [proposals/cursor-agent.md](cursor-agent.md), [proposals/claude.md](claude.md), [proposals/TEMPLATE.md](TEMPLATE.md).

External:

- Karpathy, *LLM Wiki*. [gist](https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f); Chase, *Wiki Memory*. [LangChain blog](https://www.langchain.com/blog/wiki-memory), [X post](https://x.com/hwchase17/status/2071963622298050997).
- Romera-Paredes et al., *FunSearch*. Nature 625 (2024). [doi:10.1038/s41586-023-06924-6](https://doi.org/10.1038/s41586-023-06924-6).
- Yang et al., *LeanDojo*. [arXiv:2306.15626](https://arxiv.org/abs/2306.15626); Lean, *Validating proofs / `#print axioms`*. [lean-lang.org](https://lean-lang.org/doc/reference/latest/ValidatingProofs/).
- Mathlib blueprint methodology: [sphere eversion blueprint](https://github.com/leanprover-community/sphere-eversion) (informal/Formal split).
- Hypothesis, [hypothesis.works](https://hypothesis.works/); WSmart-Route test layout per report 1 §5.
- Smith-Miles & Muñoz, *Instance Space Analysis*. ACM Computing Surveys 55 (2023); Dolan & Moré (2002); Demšar (2006) — as cited in [claude.md](claude.md) §8.
- Yannakakis (1991); Fiorini et al. (JACM 2015); Rothvoß (JACM 2017); Kaibel (2011) — extended formulations entry points, as cited in [claude.md](claude.md) §3.9/§8.
- Toda (SICOMP 1991); Shamir (JACM 1992, IP=PSPACE); Dinur (JACM 2007); Håstad (JACM 2001); Khot (STOC 2002); Downey & Fellows (parameterized complexity); Impagliazzo, Paturi & Zane (ETH, Computational Complexity 2001); Fagin (JACM 1974, descriptive complexity) — the field-node seed taxonomy in §3.5.
- Burke et al., *HyFlex*; López-Ibáñez et al., *irace* (2016); RL4CO [arXiv:2306.17100](https://arxiv.org/abs/2306.17100); Jumanji [arXiv:2306.09884](https://arxiv.org/abs/2306.09884) — as cited in [claude.md](claude.md)/[cursor-agent.md](cursor-agent.md) §8.
