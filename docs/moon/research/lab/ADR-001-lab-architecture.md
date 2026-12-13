> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](../../roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# ADR-001: Lab architecture

- **Status:** Decided in this note on 2026-11-29, for review with PR #168. No runtime code changes.
- **Sources:** the four reports under `reports/` and the ten proposals under `proposals/`. [GLM](proposals/glm.md) consolidated the agreed spine; [DeepSeek](proposals/deepseek.md) measured the reproducibility floor; [`complexity-vp-vnp-2026-11.md`](reports/complexity-vp-vnp-2026-11.md) is the case study for claim states.
- **Scope:** the five tensions below. The rest of GLM's backlog stays as recorded there.

This note is the folder's decision record. The proposals stay as the evidence. Later implementation ADRs in the code repos can cite this one.

## 1. Phased execution order

Build in three phases. A later phase does not start inside WSmart-Route until the previous phase's exit criterion holds.

| Phase | What ships | Exit criterion |
|---|---|---|
| **0. Fixtures and the reproducibility floor** | A small synthetic instance bundle committed in git (the simulator's 3.2 GB tree is git-ignored, so `test_sim` cannot be the golden harness). A required `Budget` (`iterations`, `wall_clock`, or `evaluations`). A frozen `seed_registry` of historical `adler32(canonical_name)` seeds. An `ENV.lock` platform fingerprint. `replay` on today's CLI. | From a fresh clone, with no `data/`, every iteration-capped fixture replays to the same hash twice on one machine. Wall-clock policies are counted as `non_golden`, never as a pass. Tier A bit-identity is required only on the locked platform. |
| **1. Core contracts and provenance** | `Problem`, `ObjectiveValue`, representation-typed ports, the `Formulation` port, operator contracts with generated Hypothesis tests, the run-bundle manifest, and versioned JSON Schemas in WSmart-Route `contracts/` (`wsr.graph/1`, `run_manifest`, `benchmark.yaml`, claim frontmatter). The Rosetta instances are frozen here as data. | A routing adapter and one non-routing adapter (knapsack) both satisfy the same contracts. Three fixture claims get the expected lint verdicts under the schema in §4. Schema copies in Second-Mind and Coding-Assistants validate against the pinned version. |
| **2. Graph compiler and Lab integration** | The two-tier `wsr.graph/1` compiler: skeleton subgraphs compile to closures; other topologies run on the interpreter, carry a performance flag, and stay out of the golden set. `LAB1` CLI one-shots first; `lab-serve` when the editor needs live `validate`. The Lab imports one archived run into `012_lab.cozo`. The xyflow editor comes after `validate` exists. | The classic chain, as a preset, matches the Phase 0 waste fixture on the locked machine. An exploration-mode graph is flagged and excluded from Tier A. One imported run's metric hash matches the archive. |

Hub messaging and the wiki (phase W, §5) may proceed in parallel. They touch no WSmart-Route code. They do not unlock phase 2.

This adopts DeepSeek's ordering correction and the golden-tag idea from Grok Bot, Kimi, and GLM, with the fixture corpus as the thing that makes the tag runnable. Cursor's "one committed daily log, then the graph" is the same shape once the log is a synthetic fixture. Antigravity's P0, which froze the Rosetta set and the core types in the same step as the golden snapshots, is split across phases 0 and 1.

## 2. RNG keys

Three rules.

1. **The executor does not touch process-global RNG.** `random.seed`, `np.random.seed`, and `torch.manual_seed` stay only on the deprecated single-threaded black-box path. Every module receives an explicit `RngContext` with `env` (shared across policies on a sample and day), `obs` (Antigravity's observation channel), and `policy` (this node). A lint fails the build on a bare `np.random.` or `random.` call outside `rng/`. `Parallel` and `Portfolio` ship after that lint is green. Until then those nodes are unsound, because two branches sharing one global generator depend on schedule order.
2. **New graph nodes key streams on the structural path**, the slot path inside the document (`route.slots.acceptance`, `loop.body[0]`), recorded in the run manifest as `streams: {node_path: stream_key}`. A display-name or node-id rename does not reseed. Moving a node changes its stream, and the manifest diff says so. This retires Cursor's `adler32(f"{graph.id}:{node_id}")` and Grok Bot's `(seed, seed_key, node_id, day)` for new nodes.
3. **Historical policies keep a frozen `seed_registry`.** Today's `policy_seed` hashes the display name, so a rename already reseeds production runs. The registry maps each shipped name to the `adler32` seed it had at the recorded commit. Grok Bot's preset-level `seed_key` freezes the policy stream on top of that table. New modules do not join the table; they use rule 2.

## 3. Rosetta set and the first non-routing benchmark

The conformance gate is Muse Wonder's five rows, stored as DeepSeek's committed synthetic fixtures (rational text, no BLAS in the stored numbers):

| Order | Problem | Role |
|---|---|---|
| 1 | Knapsack | First non-routing implementation. No tour, no depot, no geometry. It is the row that falsifies a routing-shaped `SubProblem`. |
| 2 | TSP, permutation view | Same operator type must type-check as on a scheduling permutation. |
| 3 | JSSP | `evaluate` is a decoder, not a tour length. |
| 4 | MaxCut | No sequence. The unsupervised paradigm needs a differentiable graph objective, so this row stays in the frozen set. |
| 5 | Waste preset | Regression of the classic chain against the Phase 0 fixture. |

Knapsack is the first non-routing problem to implement. The other three non-routing rows are frozen with it, so the core is not ratified on knapsack alone. A core pull request merges only when all five rows run with no problem-specific branch in `core/`. `benchmark.yaml` (pre-registered metric, seeds, statistics, no orphan figures) lives in `contracts/`. Adding a sixth problem is a reviewed pull request.

Codex's vertex-cover comparison is the first research protocol on top of this set. It is not a sixth Rosetta row.

## 4. Claim lifecycle and statement faithfulness

Empirical support, formalisation, and statement faithfulness are separate fields. One enum cannot say "Lean accepts the proof" and "the informal sentence overclaims the formal statement" at the same time. That split is what the Alpöge RH/GRH proof has and what both VP ≠ VNP claims lack.

```yaml
empirical:     none | supported | refuted
formal:        missing | statement_only | formalized
faithfulness:  unchecked | reviewed-statement | concern
review:        draft | reviewed
```

- A run may add `SUPPORTS` or `REFUTES` evidence. It writes `empirical` only. It does not write `formal`, `faithfulness`, or `review`.
- `formal: formalized` means a Lean build of the named declaration accepts the proof, with no `sorry`, and the axiom list is the standard one (`propext`, `Classical.choice`, `Quot.sound`) or an explicitly reviewed extension. The axiom list is recorded from the build. A README sentence that names those axioms is tagged `per README` until that build exists. The Anthropic `Statement.lean` axioms in the complexity note are in that state.
- `faithfulness: reviewed-statement` means a human has checked that the statement file matches the intended theorem. The Alpöge proof reached this because the statement is Mathlib's `RiemannHypothesis` and the Lean FRO with the Mathlib Initiative certified the statement and the proof. Anthropic's `Statement.lean` (`def Separation` at line 93, `def SeparationClosure` at line 96) and OpenAI's November 23, 2026 *VP and VNP are different* development are `formal` candidates only. Both stay `faithfulness: unchecked` until someone reads the statement file against the textbook definitions. `concern` blocks every promotion below.
- `review: reviewed` requires `empirical != refuted`, `faithfulness != concern`, and either `formal != missing` or an explicit reviewed bibliographic source.
- Prose that says the claim is proved requires `formal: formalized`, `faithfulness: reviewed-statement`, and `review: reviewed`.

This replaces the single enums in the Cursor, Kimi, and Vibe proposals. GLM's two-axis model is the empirical/formal half; `faithfulness` is the field the complexity note showed was missing. The metric-TSP example in the Kimi proposal states the integrality ratio of the subtour LP for metric TSP as at most 4/3. Hougardy's Euclidean lower bound (the ratio is at least 4/3) is a different claim and stays a different record.

## 5. Wiki memory, per-repo layout, and the citation hook

Wikis are a format with a home in each repo.

| Scope | Home |
|---|---|
| Code knowledge | `.agent/wiki/` inside that repository |
| The research programme | `wiki/` in the research repo, next to `lean/` and the paper |
| Personal notes and the cross-repo index | The Second-Mind vault |

Second-Mind mounts the repos (virtual vault mounts). Writes stay in the writable root and use the existing `base_sha256` conflict path. The Hub indexes every mount. A cloud agent that clones one repo still sees that repo's wiki. Cursor's single-vault layout does not.

Each wiki uses Karpathy's layers: immutable `raw/`, Markdown pages, `SCHEMA.md`, `index.md`, an append-only `log.md`. Markdown is the write authority. SQLite in the Hub, and Cozo in the Lab, are rebuildable indexes.

**Citation-verification hook.** `ca wiki lint` runs two deterministic checks, and no model:

- Claude's `verify:` block (grep, file exists, test id, `#print axioms` for a named declaration). A failed check marks the claim stale.
- A `raw:` or arXiv source must resolve to the work the page names. The worked example is Rothvoß's matching-polytope paper, [arXiv:1311.2369](https://arxiv.org/abs/1311.2369). Vibe and Antigravity both cited `1204.1420`. Grok Bot caught Vibe. Antigravity was caught only in the pre-merge pass. Both files now cite `1311.2369`.

Lint opens a proposal. It does not rewrite the page.

**CI restoration is a prerequisite for the hook as a merge gate.** Changelog S072 records that GitHub Actions stays unavailable on the free-tier account and that `just verify` is the check before a push. The hook is specified now and is run locally (`just verify`, and `mkdocs build --config-file docs/mkdocs.yml --strict` for this docs tree). It does not become a required GitHub check, and a missing Actions run is not a pass, until Actions is restored.

## 6. Left standing from the agreed spine

These were already shared across the folder. This note does not reopen them.

- Torch-free `core/`, with routing and waste as plugins. The classic chain is a pinned preset.
- One graph document, structured control regions, no free cycles. Two executors: search, and torch. Gymnasium is an export.
- The Lab is a `?surface=lab` feature. The vault holds prose, Cozo holds the bitemporal index, artifacts sit on disk by sha256, metric series sit in Parquet.
- Figures are queries bound to run ids. A report export with an orphan figure fails.
- Local `llama.cpp` is the default wiki maintainer. Cloud escalation is opt-in and budgeted.
- A solver run never sets a claim to proved. That sentence is now the promotion rule in §4.

## 7. Consequences

- Phase 0 is a WSmart-Route change: fixtures, `Budget`, `seed_registry`, `ENV.lock`, and the RNG lint. It is the first code phase.
- The claim schema in §4 can be fixture-tested with no WSmart-Route internals, in parallel with phase 0.
- The citation hook of §5 is local until Actions is restored. A page that names an arXiv id is still expected to name the paper that id is.
- Moving a node is a result-changing edit. Renaming its display id is not.
- Extension-complexity experiments on tiny instances are slack-matrix and rectangle-cover checks. They are not tests of the Fiorini et al. or Rothvoß bounds, which are asymptotic and which are not knapsack bounds. Computing nonnegative rank is NP-hard.
