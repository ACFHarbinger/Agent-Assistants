This plan describes how to ship the ASP benchmark harness in Agent-Assistants: a synthetic-first CLI that freezes manifests, runs method and metric plugins, applies the veto-to-zero rule, and reports pairwise human-agreement Kendall τ. Internal research ingest follows the 2026-12-14 Provenance Gate. The 241-case Dev/Eval/Test split from 2026-12-17/18 stays alongside the archived 97-sequence bench until freeze. Design: [asp-benchmark-harness-design.md](asp-benchmark-harness-design.md).

# ASP benchmark harness — implementation plan

**Status:** Plan only (no code).  
**Home:** [ACFHarbinger/Agent-Assistants](https://github.com/ACFHarbinger/Agent-Assistants)  
**Design:** [asp-benchmark-harness-design.md](asp-benchmark-harness-design.md)  
**Audience:** Overseer Cross, AFS/ASP research programme.

---

## 1. Goals

Ship a **synthetic-first**, reproducible benchmark harness in Agent-Assistants that:

1. Freezes clip manifests, runs method plugins, scores with metric plugins, aggregates human pairwise agreement (**Kendall τ**), and applies the **veto → score 0** rule.
2. **Runs alongside** the archived Anime-Stitch-Pipeline **97-sequence** bench until the new 241-case manifest is frozen.
3. Admits internal research clips under the **Provenance Gate** (source, hash, retrieval record per item) and publishes **synthetic-only** manifests and ledger schemas before any real clip enters the default publish set.

v1 excludes billing, credential stores, and cloud job orchestration.

---

## 2. Placement in Agent-Assistants

Agent-Assistants already mirrors Rogue Play’s split: **Qt dashboard + Python control service** (`control/`), with headless tools launched as **plain-pipe subprocesses** (ADR 0004). Rogue Play keeps `harness/src/stitch_harness/` and routes CLI entrypoints through `harness/controllers/` and `control/controllers/`. The ASP bench follows the same pattern so CA and RP can share recipes and eventually one control surface.

### 2.1 Proposed directory layout

| Path | Role |
| --- | --- |
| `harness/pyproject.toml` | Workspace member `asp-bench`; Python ≥3.12; optional extras for heavy metrics |
| `harness/src/asp_bench/` | Core package: manifest, run orchestration, plugins, ledger, human τ |
| `harness/controllers/` | Router: `python3 -m harness.controllers asp-bench …` (same idea as RP `stitch-harness`) |
| `harness/test/` | Unit + integration tests |
| `schemas/asp-bench/` | JSON Schema for `manifest.jsonl`, `config.json`, `MethodOutput`, score records |
| `docs/research/asp-benchmark/` | User-facing harness docs (published with synthetic-only manifest policy) |
| `fixtures/asp-bench/` | Tiny PNG frame strips + golden score JSON (≤ few hundred KB total) |
| `justfile` (root) | Recipes: `asp-bench-ci`, `asp-bench-generate`, `asp-bench-score` |

**Data (never committed):** large manifests, generated panoramas, human labels, the 241-case scene frames, and ASP legacy bench outputs live under a single overseer data root, e.g. `$ASP_BENCH_DATA` (default `$CA_HOME/benchmarks/asp` when `CA_HOME` is set, else a documented path beside Rogue Play data). The harness only stores **hashes, provenance records, and relative keys** in the ledger. Committed fixtures and docs use case ids only.

### 2.2 Relation to existing apps

| Component | Relationship |
| --- | --- |
| `control/` | Optional later: `GET /ca/benchmarks/asp/runs` read-only status; v1 is CLI-only |
| `plugins/paper-importer` | Future: ingest AFS evidence keys (`AFS-E-*`) from bench ledger JSON |
| `plugins/data-viz` | Future: Pareto / τ comparison figures from `summary.parquet` |
| Rogue Play `pipeline/` | **Read-only upstream** for interface alignment (`perceptual_metrics`, `stitch_harness.gates`); optional dependency or gradual port |
| Archived ASP repo | **Read-only subprocess adapter** for dual-run; no edits to that repository |

### 2.3 Interface alignment (Rogue Play)

Mirror names and semantics so ports stay mechanical:

| Concept | Rogue Play reference | ASP bench module |
| --- | --- | --- |
| Case input / poses | `stitch_harness.cases` | `asp_bench.cases` |
| NR structural gates | `stitch_harness.gates` | `asp_bench.metrics.gates` |
| Pairwise labels + τ | `perceptual_metrics.evaluate` | `asp_bench.human.agreement` |
| Labeller HTTP | `perceptual_metrics.labeller.server` | `asp_bench.human.labeller` (loopback-only) |
| CLI dispatch | `harness.controllers` + `stitch_harness.cli` | `harness.controllers` + `asp_bench.cli` |

---

## 3. Modules and interfaces

### 3.1 Manifest (`asp_bench.manifest`)

- **`manifest.jsonl`:** one row per clip; fields include `clip_id`, `split`, `tier_tags[]`, `reference_tier` (`synth_full` \| `reference_free`), `provenance` (`source`, `sha256`, `retrieval` per item), optional `licence` when known, `frames[]` (path or content-addressed blob id), `truth` (poses, masks, optional GT panorama path for **Tier A synth only**).
- **Internal research admission (Cross, 2026-12-14):** any source is allowed when the provenance chain stays unbroken. `validate-manifest` fails a row that is missing source, hash, or retrieval record, or whose hash does not match the bytes.
- **Publication admission:** default publish export includes synthetic rows only. Real scene cases, including the 241-case pool, stay out until Cross freezes an expanded public manifest.
- **Validation:** schema in `schemas/asp-bench/manifest.schema.json`; `asp-bench validate-manifest`.
- **Freeze event:** `asp-bench freeze` copies manifest + writes `manifest.snapshot.jsonl` and `freeze.sha256` under a run or bench release id.
- **Real scene ids (Cross, 2026-12-17/18):** prepared cases start as `ASP/Train/asp_caseXX` (241 sequential-frame scenes) and, after split, use `asp_devXX`, `asp_evalXX`, and `asp_testXX` for Dev, Eval, and Test.

### 3.2 Method plugin (`asp_bench.methods`)

```text
MethodPlugin (entry point: asp_bench.methods:<id>)
  id: str
  capabilities: {poses, masks, plate, composite}
  prepare(env: RunEnv) -> Context
  run(case: CaseInput) -> MethodOutput
```

`MethodOutput`: `panorama_path | null`, `poses.json`, optional masks/owner_map, `timings`, `fallback_reason`, `log`.

v1 ships **`noop_composite`** (copies middle frame) and **`median_plate`** stub for pipeline testing. External stitchers (SCANS, ASP binary) land in Phase 6+.

### 3.3 Metric plugin (`asp_bench.metrics`)

```text
MetricPlugin
  id: str
  requires: {reference: none|full, truth_poses: bool}
  score(case, candidate_path, refs) -> MetricResult
```

`MetricResult`: `scalar | null`, `components{}`, `diagnostics{}`, `veto_flags[]`.

**Veto contract (Cross):** any raised structural veto on a candidate sets that candidate’s **effective scalar to 0.0** for ranking, pairwise diff, and τ computation (vetoes remain visible in `veto_flags` and ledger).

**Real clips:** no GT-SSIM, no background-plate GT; Tier B/C use NR metrics + human coherence only.

### 3.4 Run orchestration (`asp_bench.runner`)

Two-phase: **`predict`** then **`score`**.

```text
runs/<run_id>/
  manifest.snapshot.jsonl
  config.json
  environment.lock
  cases/<case_id>/method/<method_id>/...
  cases/<case_id>/scores/<metric_id>.json
  summary.parquet
```

`config.json` lists method ids, metric ids, seeds, git SHAs (for external repos), standardizer paths (train split only).

### 3.5 Human labeller (`asp_bench.human`)

- Pairwise JSONL compatible with `perceptual_metrics.labels` shape (generalized for stitch outputs).
- **Comparison count:** `n_comparisons` per protocol file, **32–48 inclusive**, chosen per study (not a single global constant).
- Labeller: loopback HTTP (127.0.0.1), arrow-key A/B/tie/neither; duplicate pairs for QC.
- **Primary analysis:** Kendall τ-b between human preference (+1/−1/0) and metric score difference, with **veto → 0** applied before diffs.
- Outputs: `human_labels.jsonl`, `metric_agreement.json` (versioned with manifest hash).

### 3.6 Ledger (`asp_bench.ledger`)

- Append-only `evidence.jsonl` with keys `ASP-E-<seq>` (parallel to AFS `AFS-E-*`).
- Each row: case, method, metric vector, veto flags, human stratum, run_id, manifest hash, provenance hash.
- **Aggregation:** Friedman + Holm across methods on per-clip scores; headline table column **Human τ** (pre-registered primary); diagnostic pixel columns optional on synth only.

### 3.7 Archived ASP 97-seq adapter (`asp_bench.adapters.asp_legacy`)

- **Read-only:** invoke archived repo’s benchmark entrypoint via configured `ASP_LEGACY_ROOT` (git clone path); never modify ASP sources.
- **Import:** map legacy sequence ids to `manifest.jsonl` rows where provenance metadata allow; tag `source: asp_legacy_97`.
- **Dual-run workflow:** `asp-bench dual-run --legacy-config … --harness-config …` writes two run trees and a **merged** `summary.parquet` with `bench_family` column (`asp_legacy` \| `asp_bench`).
- Keep legacy bench **authoritative for regression** on those 97 ids until Cross freezes the replacement 241-case manifest. The archived dump stays alongside Dev/Eval/Test until that freeze.

---

## 4. Phased delivery

### Phase 0 — Scaffold (first PR core)

**Goal:** Package exists in Agent-Assistants; CI smoke passes with no GPU and no external repos.

**Deliverables:**

- `harness/pyproject.toml`, `harness/src/asp_bench/` (`__init__`, `cli`, `ci`)
- `schemas/asp-bench/*.schema.json` (manifest + config stubs, including provenance fields)
- `docs/research/asp-benchmark/README.md` pointer to design + plan
- `just asp-bench-ci` → `python3 -m asp_bench ci`

**Exit criteria:**

- `asp-bench ci` exits 0 in GitHub Actions / local `uv sync`
- Manifest schema validates an empty example and one fixture row with a complete provenance chain

**Out of scope:** method plugins beyond noop, metrics beyond constant, human labeller, ASP adapter.

---

### Phase 1 — Synthetic manifest + generator

**Goal:** Self-made **ASP-H6+** and **ASP-SP12+** clips generated and validated.

**Deliverables:**

- `asp_bench.generator` (ported logic from `stitch_harness.generator` semantics)
- `asp-bench generate --suite h6+ | sp12+ --out $ASP_BENCH_DATA/...`
- Split tags, `reference_tier: synth_full`, truth poses + GT pano on disk, provenance rows for generator output

**Exit criteria:**

- ≥6 H6+ and ≥12 SP12+ cases in manifest; all frames sha256-listed
- `validate-manifest` passes; split assignment reproducible from seed

---

### Phase 2 — Metric plugins + veto scoring

**Goal:** NR gates + synth FR geometry; veto forces effective score 0.

**Deliverables:**

- Port/adapt `veto_duplication`, `veto_ghost`, `veto_seam_*`, `geom_rmse`, `proxy_seam`, `proxy_sharp`
- `asp-bench score --run …` populates per-metric JSON
- Unit tests with known-bad synthetic panoramas (duplicated sprite strip)

**Exit criteria:**

- Known-bad fixtures trigger vetoes and score 0 in summary
- Synth FR RMSE matches golden values within tolerance

---

### Phase 3 — Method plugins + predict/score pipeline

**Goal:** End-to-end run on synthetic core without human labels.

**Deliverables:**

- `noop_composite`, `median_plate` methods
- `asp-bench run --manifest … --methods … --metrics …`
- `summary.parquet` long-form tidy table

**Exit criteria:**

- Full matrix (methods × metrics × H6+ smoke subset) completes in &lt;2 min CPU on CI
- Re-run with same config reproduces scores (deterministic methods)

---

### Phase 4 — Human protocol + τ

**Goal:** Configurable 32–48 pairwise comparisons; headline τ with veto rule.

**Deliverables:**

- `asp_bench.human.labeller` (loopback)
- `asp-bench human-eval --protocol …` → labels + `metric_agreement.json`
- Primary endpoint: **τ** vs runner-up diagnostic (e.g. plain `proxy_seam` on synth)

**Exit criteria:**

- Toy protocol (≥8 pairs) achieves documented τ on fixture labels
- Duplicate-pair QC flags documented; κ threshold enforced in tooling warnings

---

### Phase 5 — Synthetic-only publish + ledger

**Goal:** Public manifest publishable without real footage.

**Deliverables:**

- `asp-bench publish --split test` exports redacted manifest + schema version + provenance rows (synth only)
- Evidence ledger exporter for paper tables (CSV/LaTeX snippets)
- **No** real-scene, `ASP-CC`, or `ASP-SCROLL` rows in the default publish manifest

**Exit criteria:**

- Published tarball contains only self-made synth assets and hashes
- Cross review: provenance column complete for every published row

---

### Phase 6 — Dual-run with archived 97-seq bench

**Goal:** Regression parity alongside legacy ASP benchmark, while the 241-case split is prepared.

**Deliverables:**

- `asp_bench.adapters.asp_legacy` subprocess driver
- Manifest import tool for legacy ids (metadata only; frames path external)
- Import path for the 241 sequential-frame scene cases, recording Dev/Eval/Test ids after split
- `asp-bench dual-run` merged ledger

**Exit criteria:**

- At least one legacy sequence runs both ways; merged summary has two `bench_family` values
- Documented mapping file `legacy_id_map.jsonl` versioned in repo
- 241-case rows, once imported, carry Dev/Eval/Test membership and a complete provenance chain; frames stay outside git

---

### Phase 7 — Real clips + production methods (post–v1)

**Goal:** After v1, import real scene cases for **internal** runs under the Provenance Gate; wire ASP/OpenCV/Hugin method plugins. Public release of those clips still waits on Cross freezing an expanded public manifest.

**Not in v1.** Internal ingest requires a complete provenance chain per item. Publication remains synthetic-only first. Optional GPU workers.

---

## 5. Test plan

| Layer | What | Commands / location |
| --- | --- | --- |
| **Unit** | Manifest validation, provenance-chain checks, veto→0 transform, τ on fixed arrays, split assignment | `pytest harness/test/unit` |
| **Unit** | Metric gates on fixture PNGs | `harness/test/fixtures/` |
| **Integration** | `generate` → `run` → `score` on H6+ subset | `harness/test/integration/test_smoke_h6.py` |
| **Integration** | SP12+ strata (blur, hold-heavy tags) | `harness/test/integration/test_sp12_tags.py` |
| **Smoke CI** | `asp-bench ci` | root `just asp-bench-ci`, no optional ML deps |
| **Dual-run (manual)** | Legacy adapter against local ASP clone | documented with the adapter when Phase 6 lands; not CI by default |

Property tests (optional): manifest round-trip; score monotonicity when veto cleared on synth.

---

## 6. First PR scope (Phase 0 + Phase 1 starter)

**In:**

| Area | Files / packages |
| --- | --- |
| Package | `harness/pyproject.toml`, `harness/src/asp_bench/{cli,ci,manifest,errors}.py` |
| Schemas | `schemas/asp-bench/manifest.schema.json`, `config.schema.json` |
| Fixtures | `fixtures/asp-bench/` minimal frame list + one valid manifest row |
| Tests | `harness/test/test_manifest.py`, `harness/test/test_ci.py` |
| Docs | `docs/research/asp-benchmark/README.md` |
| Just | `justfile` recipes `asp-bench-ci`, `asp-bench-validate-manifest` |
| Workspace | Root `pyproject.toml` uv workspace member line for `harness/` |

**Explicitly out:**

- Archived ASP subprocess adapter (Phase 6)
- Human labeller HTTP (Phase 4)
- Method plugins other than import stubs / registry placeholder
- `perceptual_metrics` / DINOv2 / GPU metrics
- Real video, scene-case frames, or legacy 97-seq frame blobs in git
- Control HTTP routes, dashboard UI, job supervisor integration
- Keys, billing, account stores, or any credential handling

**One-liner:** Scaffold the `asp_bench` Python package under `harness/`, JSON schemas, CI smoke, and manifest validation—synthetic data paths only.

---

## 7. Dependencies and risks

| Risk | Mitigation |
| --- | --- |
| Rogue Play host not present on CA-only machines | Heavy metrics behind optional extra; gates port is stdlib+numpy+Pillow |
| Legacy ASP env drift | Pin commit SHA in dual-run config; adapter reports version mismatch |
| GT-coupling confusion on real clips | Design forbids GT-SSIM on Tier B/C; linter in `validate-manifest` |
| Broken provenance on internal clips | `validate-manifest` requires source, hash, and retrieval record per item |
| Private titles leaking into git | Manifests and docs use case ids; source-reference names stay out of committed files |
| Human labour variance | 32–48 configurable; pre-register n per comparison in protocol JSON |
| Split confusion between 97-seq and 241-case sets | Dual-run until freeze; Dev/Eval/Test ids recorded on the new manifest |

---

## 8. BYPRODUCTS

| Path | Description |
| --- | --- |
| `docs/research/asp-benchmark/asp-benchmark-harness-implementation-plan.md` | This plan |
| `docs/research/asp-benchmark/asp-benchmark-harness-design.md` | Companion design |
