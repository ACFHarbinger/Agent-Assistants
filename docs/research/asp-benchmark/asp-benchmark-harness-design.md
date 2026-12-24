This design specifies a reproducible ASP benchmark harness that ranks stitcher outputs by pairwise human-agreement Kendall τ after a structural veto, keeps internal research open to any source whose provenance chain stays unbroken, and publishes synthetic clips first. It folds Cross decisions from 2026-12-13, the 2026-12-14 Provenance Gate, and the 2026-12-17/18 dataset split plan. The companion plan is [asp-benchmark-harness-implementation-plan.md](asp-benchmark-harness-implementation-plan.md).

# ASP research benchmark harness — design

**Status:** Design. Cross decisions folded in through 2026-12-18. Implementation plan: [asp-benchmark-harness-implementation-plan.md](asp-benchmark-harness-implementation-plan.md).  
**Home:** [ACFHarbinger/Agent-Assistants](https://github.com/ACFHarbinger/Agent-Assistants) (not a new repo; not a revived ASP monorepo).  
**Audience:** Overseer Cross, AFS/ASP research programme.  
**Sources:** `ACFHarbinger/Anime-Stitch-Pipeline` (archived, read-only), `ACFHarbinger/Animated-Frame-Stitching` (paper + `LIMITATIONS.md`), Rogue Play `perceptual_metrics` / `stitch_harness` / `paper_bench/afs_*` (read-only patterns).

---

## 1. Executive summary

The **ASP benchmark harness** is a reproducible evaluation layer that sits *above* stitcher implementations and *below* paper claims. It answers one question the current programme cannot settle with SSIM alone: **when registration is accurate, does an end-to-end method produce a panorama that reads as one coherent drawing?**

**Headline test metric (Cross):** **pairwise human-agreement Kendall τ** between automated score differences and blind human preferences on the frozen TEST split. Any candidate output that fails a **structural veto** is scored as **0** before ranking or τ (the veto remains explicit in the ledger).

**Publish path:** **Synthetic-only first** (ASP-H6+, ASP-SP12+, human protocol on synth) before any real clip enters the default public manifest. That publication gate is separate from the internal-research Provenance Gate.

The harness is **not** another optimisation bench for isolated MILP/graph-cut instances (the AFS paper already has SEAM/SEL/CFG/COVER). It unifies **(a)** frozen clip manifests, **(b)** method plugins that emit panoramas and sidecars, **(c)** classic and anime-aware metrics, **(d)** human judgement protocols, and **(e)** aggregation into ledger-style evidence for tables and figures.

---

## 2. ASP today

### 2.1 Production pipeline (Anime-Stitch-Pipeline)

The archived **Anime Stitch Pipeline (ASP)** targets **scrolling captures** of anime/manga: ordered frames → registration → compositing → optional HITL (PySide6 GUI, adjustments sidecars). The compute story is a **C++ core** with a **Python orchestration** layer; the repo also documents a long-running **quality benchmark** (`just asp-benchmark`: 97 sequences, 55 with hand-made ground-truth panoramas) comparing ASP to **OpenCV SCANS**, **Overmix**, and **Hugin**.

**Documented strengths (engineering reports):** broader coverage than adjacent-frame stitching, higher sharpness from sub-pixel alignment, lower periodic ghosting on some metrics, competence on **uniform scroll** subsets (`dy_cv` gate).

**Documented failure mode:** **structural incoherence** — duplicated faces/torsos, misordered strips, black gap bands — while **pose and tone metrics look fine**. The critical evaluation report documents **GT-SSIM ranking inversions** (e.g. incoherent ASP “wins” over coherent SCANS when coverage grows). The glossary explicitly states **no automated metric measures “parses as one character”** today; side-by-side visual assessment is mandatory.

**Dual-run policy (Cross):** Keep the archived **97-sequence** bench in use until the new manifest is frozen; run it **alongside** this harness and merge results in the ledger (`bench_family`: `asp_legacy` \| `asp_bench`) via a read-only adapter (no edits to the archived repo). The 2026-12-17/18 split plan keeps that archived dump alongside the 241-case set until freeze.

### 2.2 Research paper (Animated Frame Stitching)

The private paper reframes stitching as **eleven tasks (T1–T11)** in three groups: extract, register, compose, configure, accept. Camera model: **translation + isotropic zoom** per frame; rotation, perspective, and parallax are out of scope.

**What the paper measures well:** geometric registration on **H6** and **SP-12**; **optimization gaps** on isolated seam ownership, frame selection, and knob tuning (exact min-cut, DP, MILP vs 23+ search methods); **source-assignment ablations** on SP-12 (median residual mask vs stationarity rule).

**What it does not establish:** end-to-end superiority on **licensed real footage**; **human ratings** of final panoramas (paper notes none exist yet); **transfer** from synthetic proxy judges to perceived quality (`LIMITATIONS.md`: GT-SSIM favored duplicated-torso composites; truth-free gates passed SP-12 with character copies while flagging a clean plate).

### 2.3 Where evaluation is thin

| Layer | Typical metrics today | Blind spots |
| --- | --- | --- |
| **Pixel vs GT** | MSE, PSNR, GT-SSIM, aligned-SSIM | Rewards coverage/tone; weak on duplication, wrong frame choice |
| **Geometry** | Translation RMSE, scale error, inlier counts | **Necessary, not sufficient** (SP-12: 0.049 px RMSE, multiple character copies) |
| **Heuristic gates** | Seam band, plate error, duplication NCC, ghost correlation | Calibrated on small sets; **disagreement with human ranking unmeasured** on a frozen real set |
| **Learned judge** | Ordinal model on synthetic panoramas (`seam`, `sharp`, features) | Spearman ~0.48–0.56 to held-out utility; **not validated on real cuts** |
| **Human** | Planned blind A/B, 0–4 coherence scale | **Not yet collected** at paper scale |

The harness exists to make **perceptual failure modes first-class** in the benchmark ledger, not an afterthought to SSIM tables.

---

## 3. Datasets

Two gates apply, and they stay separate:

1. **Internal research (Provenance Gate, Cross 2026-12-14).** The earlier CC-licence whitelist is dropped for internal research. Any source may be used for internal research when the provenance chain stays unbroken: **source**, **hash**, and **retrieval record** per item.
2. **External publication.** The default published manifest stays **synthetic-only** until Cross freezes an expanded public manifest. Publication is its own gate. Internal use of a clip does not put that clip on the public manifest.

Committed docs, manifests, and ledger exports identify clips by case id. They do not record private external series titles or source-reference names.

### 3.1 Reference / ground-truth strategy

Stitching benchmarks need **three reference layers** (not all apply to every clip):

1. **Geometric truth** — per-frame $(t_x, t_y, s)$ in the anchor gauge (synthetic: exact; real: from synthetic re-render or metrology when available).
2. **Structural truth** — foreground masks, desired owner frame per character region, seam labels (synthetic: raster masks; real: sparse human scribbles or exported from self-made renders).
3. **Appearance reference** — **Tier A (synthetic) only:** raster GT panorama + masks for MSE/PSNR/**masked** SSIM diagnostics.

**Real clips (Tier B/C) — Cross:** **Drop GT-SSIM entirely.** Do **not** build background-plate GT for pixel match on real footage. Coherence on real pans is **structural vetoes + human pairwise preference**, not GT image agreement.

Alignment for metrics on **Tier A:** ECC or phase correlation in overlap ROI (ASP’s aligned-SSIM pattern), plus **owner-masked regions** where GT exists.

### 3.2 Benchmark sources (proposed)

| Split | Name | Origin | Role | Default publish |
| --- | --- | --- | --- | --- |
| **Synth core** | **ASP-H6+** | Self-made generator (extend H6: 6 cases, 8×96×64) | CI-smoke, exact pose/mask truth | **Yes** |
| **Synth diagnostic** | **ASP-SP12+** | Self-made 12-frame pan family | Drift, blur, flicker, noise strata | **Yes** |
| **Synth stress** | **ASP-MOTION** | Self-made 2D paths, holds, zoom | Tier tags: pan / zoom / diagonal / hold-heavy | **Yes** |
| **Synth ablation** | **ASP-OWN**, **ASP-SEAM** | Isolated ownership/seam tiles | Import paper benches as nested suites | **Yes** |
| **Legacy import** | **ASP-LEGACY-97** | Metadata bridge to archived 97-seq bench | Dual-run regression until superseded | Metadata only in git; frames external |
| **Real scene pool** | **ASP-SCENE-241** | 241 sequential-frame scene cases (`ASP/Train/asp_caseXX`) | Prepared Dev / Eval / Test split | **No** until a later public-manifest freeze |
| **Public video** | **ASP-CC** | Licence-clean self-rendered cel pans (Blender/Godot) | Codec + compression | **No** until post–synth-freeze |
| **Public stills → pans** | **ASP-SCROLL** | Ken Burns on stills with a complete provenance chain | Diversity without putting source titles in git | **No** until post–synth-freeze |
| **Optional classical** | **UVP / Middlebury-style** subsets | Public stitching sets | Non-anime sanity for OpenCV/Hugin plugins | Optional |

**Internal research ingest:** a row is admissible when `validate-manifest` can show source, content hash, and retrieval record for every item.  
**Default publish manifest:** unidentified clips without a provenance row stay out; real scene cases stay out until Cross freezes a public expansion.

### 3.3 Splits

**Synthetic metric fitting** (unchanged from the 2026-12-13 design, applied to synth suites):

| Split | Fraction | Use |
| --- | --- | --- |
| `train` | 40% | Metric weight fitting, judge calibration, threshold search |
| `dev` | 30% | Method development, ablation |
| `test` | 30% | **Frozen** — no knob tuning after lock; paper numbers |
| `holdout_human` | Fixed pool per protocol | Reserved for blind human protocol only |

Stratify by **clip id**, not by frame, when splitting derived pairs for metric learning.

**Real scene cases (Cross, 2026-12-17/18):** 241 sequential-frame scene cases currently stored as `ASP/Train/asp_caseXX` are prepared for splitting into three named sets:

| Prepared split | Case id after split | Role |
| --- | --- | --- |
| **Dev** | `asp_devXX` | Method development |
| **Eval** | `asp_evalXX` | Evaluation during development |
| **Test** | `asp_testXX` | Frozen paper numbers after lock |

The archived **97-sequence** benchmark dump stays alongside this 241-case set until the new set is frozen. Split membership, once assigned, is recorded on the manifest row; frames stay outside git.

### 3.4 Difficulty tiers (tags)

Each manifest row carries orthogonal tags (multi-label):

| Tag | What varies | Why it matters |
| --- | --- | --- |
| `pan_uniform` | Near-constant scroll step | ASP sweet spot (`dy_cv` low) |
| `pan_irregular` | Variable scroll / inertial UI | ARAP / selection stress |
| `zoom` | Isotropic scale change | Breaks pure translation baselines |
| `parallax_sim` | FG/BG differential motion (synthetic) | Tests mask + ownership |
| `character_moving` | FG sprite motion on plate | Stationarity mask failure mode |
| `character_static` | FG fixed in screen space | Opposite mask failure |
| `holds` | On-twos duplicates | Frame selection + registration |
| `effects` | Blur, glow, rain, compression | Mask IoU collapse (SP-12 blurred frame) |
| `overlap_thin` | <20% pairwise overlap | Graph topology stress |

### 3.5 Provenance Gate (Cross, 2026-12-14)

Internal research no longer uses a CC-licence whitelist. A clip may enter the internal manifest when every item keeps an unbroken provenance chain:

| Field | Required record |
| --- | --- |
| **Source** | Where the item came from, stored as a retrieval locator that does not put a private series title or source-reference name into committed docs |
| **Hash** | Content hash (`sha256`) of each frame or blob |
| **Retrieval record** | When and how the item was obtained, plus the operator or tool that recorded it |

`validate-manifest` rejects an internal row whose provenance chain is broken (missing source, hash, or retrieval record, or a hash that does not match the bytes on disk).

Licence metadata may still be stored when it is known. It is **not** the internal-research admission rule.

**Publication remains a separate gate.** The default public manifest stays synthetic-only. Real clips, including the 241-case scene pool, stay off that public manifest until Cross freezes an expanded publication set. Public character designs, when a later freeze allows them, stay generic: no commercial series identifiers in the published manifest.

---

## 4. Metrics

### 4.0 Headline metric and veto rule (Cross)

| Role | Metric | Definition |
| --- | --- | --- |
| **Primary (paper endpoint)** | **Human agreement τ** | Kendall τ-b between human pairwise preference (+1 left / −1 right / 0 tie) and metric score difference $(s_A - s_B)$ on the same clip pair, evaluated on frozen TEST pairs |
| **Veto transform** | **Fail → 0** | If a candidate triggers any configured structural `veto_*` on that output, its **effective scalar** used for diffs and ranking is **0.0** (flags remain in JSON) |
| **Secondary (reporting)** | Veto rate | Per-method fraction of cases with any veto on TEST |
| **Diagnostic (synth Tier A only)** | MSE/PSNR/masked SSIM | Legacy tables; **not** primary on real clips |

Pre-register: primary comparison is **ensemble or chosen perceptual scalar** τ vs **proxy_seam** on synth; on real clips, no GT-pixel primary.

### 4.1 Classic baselines (always reported where valid)

Report on **aligned overlap** (and globally where Tier A GT exists):

- **MSE / PSNR** — legacy compatibility with ASP benchmark tables (**Tier A synth only** for headline use).
- **SSIM / MS-SSIM** — **GT-SSIM only on Tier A**; label *diagnostic*. **Not used on real clips.**
- **LPIPS / DISTS** (optional plugins) — learned perceptual; duplication-blind.

These populate the **“pixel agreement”** column family in aggregation (synth tables).

### 4.2 Rogue Play metric plugins (first-class)

Adapter interface mirrors `pipeline/src/perceptual_metrics` (same semantics, harness-local entry points):

| Plugin key | Aspect | Definition (summary) | Stitching relevance |
| --- | --- | --- | --- |
| `structure` | structure | Line-map F1 + soft gradient correlation (Canny-tolerant) | Seam cuts through line art; torn edges |
| `shape` | shape | Silhouette IoU + symmetric Chamfer on contours | Duplicated torsos, wrong FG extent |
| `colour` | colour | Context-relative palette distance (internal + surround ring) | Grade shifts across seams; less punitive on BG swap |
| `identity` | identity | Embedding cosine (default **DINOv2** CLS) | Duplicate character instances; global coherence |
| `ensemble` | overall | Z-scored weighted sum with **comprehensibility gate** (detail metrics × σ(structure)) | Single scalar for τ when calibrated on train |

**Ensemble contract:** fit `Standardizer` on `train` only; expose per-component vector in results JSON for ablation.

### 4.3 ASP / AFS structural metrics (port as plugins)

From Rogue Play `stitch_harness.gates` and AFS judge code — **no GT required**:

| Plugin key | Type | Detects |
| --- | --- | --- |
| `geom_rmse` | FR (requires truth) | Pose graph error |
| `geom_scale` | FR | Zoom drift |
| `veto_duplication` | NR | High NCC duplicate regions |
| `veto_ghost` | NR | Periodic horizontal ghost correlation |
| `veto_seam_step` | NR | Sharp vertical seam energy |
| `veto_seam_band` | NR | Frame-boundary zebra (vignette stacks) |
| `proxy_seam` | NR | Median luma disagreement in overlap (AFS `seam`) |
| `proxy_sharp` | NR | Laplacian variance |
| `proxy_ordinal` | NR | Learned ordinal on feature vector (synthetic-trained; report **domain tag**) |

**NR** = no reference image; **FR** = full GT (Tier A synth) or pose truth.

### 4.4 Recommended additional metrics

| Metric | Rationale |
| --- | --- |
| **Masked SSIM** on background mask | Tier A only; reduces GT-coupling when character GT frame differs |
| **Seam-line count through Canny** | Interpretable seam penalty |
| **Ownership error** | IoU vs truth owner map (synthetic) |
| **Coverage / canvas efficiency** | Flags “win by collage” behavior |
| **Runtime / peak memory** | Per clip; required for practical claims |

### 4.5 Human judgement validation protocol

**Goal:** Calibrate automated metrics and **freeze primary ranking metric** for TEST.

**Design:**

1. **Stimuli:** **32–48 pairwise comparisons per protocol** (Cross: configurable in `[32, 48]`, chosen per comparison campaign—not one global fixed N). Stratify across tiers (`character_moving`, `pan_irregular`, effects). Each pair = two method outputs on the **same clip** (A/B order randomized).
2. **Question:** “Which panorama is more **coherent** as a single drawing?” (forced choice; optional “neither” ≤15%).
3. **Raters:** 3 trained raters; include **duplicate insertion** (10% pairs) for quality control.
4. **Acceptance:** κ or Fleiss’ κ ≥ 0.45 on duplicates; discard rater if < 0.3.
5. **Analysis:** Per-metric **pairwise accuracy** and **Kendall τ** vs human; Holm-corrected; **pre-registered primary endpoint: τ** with **veto → 0** applied to candidate scores.
6. **Output:** `human_labels.jsonl` + `metric_agreement.json` versioned beside manifest hash.

This follows Rogue Play’s `perceptual_metrics` labeller flow (arrow-key A/B/tie) scaled for stitching.

---

## 5. Baselines

Each baseline is a **method plugin** with declared capabilities (pose-only vs full composite).

| Method | Class | Inputs needed | Notes |
| --- | --- | --- | --- |
| **Adjacent SCANS** | Classical | Ordered frames | OpenCV stitcher; coherence baseline |
| **Hugin / PTGui CLI** | Classical | Frames + optional EXIF | Homography/mosaic; often crops |
| **Overmix** (ASP repo) | Domain classical | Ordered frames + hold hints | Phase-aware adjacent composite |
| **Phase corr + ECC** | Registration-only | Frames | Upper bound on geometry w/o composite |
| **Adjacent SAD chain** | Weak classical | Frames | Paper’s integer SAD reference |
| **Median plate only** | Ablated ASP | Frames + poses | Tests ownership/blend in isolation |
| **Border-distance (Voronoi) owner** | AFS rule | Poses + masks | Paper baseline for ownership gap |
| **Graph-cut seam (exact bench)** | Oracle seam | Pair/tile | Not end-to-end; nested suite |
| **ASP default** | Target system | Frames + sidecars | Version-pinned commit |
| **ASP + ablations** | Variants | Config flags | e.g. residual mask vs stationarity |
| **Flow-based** (RAFT/UniMatch) + warp | Learned | Frames, GPU | Optional; record checkpoint |
| **Anime-specific learned** | Learned | Frames | Only when public weights exist |

**Fairness rules:** same **input frame list** per clip after T1 extract; same **max canvas** policy; log **fallbacks** (SCANS substitution) as separate outcome class, not a win.

---

## 6. Harness architecture

### 6.1 Home repository (Cross)

Implementation lives in **Agent-Assistants** as a top-level **`harness/`** Python package (`asp_bench`), dispatched like Rogue Play’s `stitch_harness`:

- `python3 -m harness.controllers asp-bench …` or `python3 -m asp_bench …`
- JSON schemas under `schemas/asp-bench/`
- User-facing docs under `docs/research/asp-benchmark/`

See the [implementation plan](asp-benchmark-harness-implementation-plan.md) for paths and phases.

### 6.2 Design principles

- **Manifest-first:** no implicit paths; everything hashed (`sha256` per file).
- **Provenance-complete for internal research:** source, hash, and retrieval record per item.
- **Two-phase runs:** `predict` (method → panorama + sidecar) then `score` (metrics → JSON).
- **Immutable test split** after `benchmark freeze` event.
- **Ledger aggregation** compatible with AFS evidence keys (`AFS-E-xxx` style; harness uses `ASP-E-xxx`).
- **Dual-run:** legacy 97-seq and new bench coexist until freeze; merged ledger distinguishes `bench_family`.
- **Publication gate separate from research ingest:** synthetic-only first on the default public manifest.

### 6.3 Method plugin API (conceptual)

```text
MethodPlugin
  id: str                    # e.g. "asp/default@commit"
  capabilities: {poses, masks, plate, composite}
  prepare(env) -> Context
  run(case: CaseInput) -> MethodOutput
    CaseInput: frames[], manifest_row, optional_human_sidecar
    MethodOutput:
      panorama_path | null
      poses.json (schema asp-poses@1)
      masks/ (optional)
      owner_map (optional)
      log, timings, fallback_reason
```

Sidecars follow ASP **adjustments / poses** schema where possible (paper `asp-sidecars-schema` lineage).

### 6.4 Metric plugin API

```text
MetricPlugin
  id: str
  requires: {reference: none|full, truth_poses: bool}
  score(case, candidate_path, refs) -> MetricResult
    MetricResult: scalar | null, components{}, diagnostics{}, veto_flags[]
```

**Effective score:** `effective_scalar = 0.0` if any `veto_flags` active; else `scalar`.

Composite pass/fail for reporting uses lexicographic rule from AFS T11: **human override > veto > geom > proxy**.

### 6.5 Run manifest and reproducibility

Per run directory:

```text
runs/<run_id>/
  manifest.snapshot.jsonl   # frozen copy
  config.json               # methods, metrics, seeds, versions
  environment.lock          # conda/uv/docker digest
  cases/<case_id>/
    method/<method_id>/output.png
    scores/<metric_id>.json
  summary.parquet             # long-form tidy table
```

`config.json` must list: git SHA for each method repo, model weights URLs + hashes, metric standardizer path.

### 6.6 Aggregation for paper tables

- **Table 1 — Datasets:** clips per tier, frames, resolution, provenance completeness (synth publish first).
- **Table 2 — Geometry:** RMSE / scale on synth subsets.
- **Table 3 — Structure:** veto rates + **human τ** per method (headline).
- **Table 4 — Pixel (diagnostic, Tier A synth):** MSE/SSIM with **coherence-failures highlighted**.
- **Figure — Pareto:** coverage vs human coherence; show SSIM-optimal points off-manifold.

Friedman + Holm across methods on per-clip scores; report **effect sizes**, not only p-values.

### 6.7 Flow diagram

```mermaid
flowchart LR
  subgraph ingest
    M[manifest.jsonl]
    F[frames + provenance]
  end
  subgraph run
    MP[Method plugins]
    OUT[panorama + sidecars]
    M --> MP
    F --> MP
    MP --> OUT
  end
  subgraph score
    MET[Metric plugins]
    V[veto to 0]
    HUM[Human labels]
    OUT --> MET
    MET --> V
    V --> LED[Evidence ledger]
    OUT --> HUM
    HUM --> LED
  end
  subgraph legacy
    LEG[ASP 97-seq adapter]
    LEG --> LED
  end
  subgraph report
    LED --> TBL[LaTeX / CSV tables]
    LED --> FIG[Figures]
  end
```

---

## 7. Extensions (optional)

| Idea | One-line why |
| --- | --- |
| **Active clip acquisition** | Add real failures where vetoes disagree with SSIM most |
| **Conformal abstention on ensemble** | Refuse to rank when structure score below gate |
| **Differentiable render synth** | Infinite labelled pans with exact ownership |
| **Seam MCMC oracle upper bound** | Separate “composite error” from “seam choice error” |
| **Cross-bench import (SEAM/SEL JSON)** | Keep optimization paper benches linked, one ledger |
| **VLM advisory only** | Describe failures for rater training, never as primary metric |

---

## 8. Resolved decisions (Cross)

| # | Date | Question | Decision |
| --- | --- | --- | --- |
| 1 | 2026-12-13 | Primary endpoint | **Pairwise human-agreement Kendall τ**, with **veto → score 0** on failing outputs |
| 2 | 2026-12-13 | GT on real clips | **Drop GT-SSIM entirely**; no background-plate GT for real Tier B/C |
| 3 | 2026-12-14 | Internal research sources | **Provenance Gate:** CC-licence whitelist dropped for internal research. Any source may be used when the provenance chain (source, hash, retrieval record per item) stays unbroken |
| 4 | 2026-12-13 | Harness home | **Agent-Assistants** app (`ACFHarbinger/Agent-Assistants`), package under `harness/` |
| 5 | 2026-12-13 / 2026-12-17–18 | Archived 97-seq bench | **Keep in use** until the new set is frozen; **dual-run alongside** the new harness and the 241-case scene pool |
| 6 | 2026-12-13 | Human labour | **32–48** pairwise comparisons, **configurable per comparison** campaign |
| 7 | 2026-12-13 / 2026-12-14 | Publish order | **Synthetic-only first** before real clips enter the default public manifest. This publication gate stays separate from the Provenance Gate |
| 8 | 2026-12-17/18 | Real scene split | **241** sequential-frame scene cases (`ASP/Train/asp_caseXX`) prepared for **Dev**, **Eval**, and **Test** (`asp_devXX`, `asp_evalXX`, `asp_testXX`) |

---

## 9. BYPRODUCTS

| Path | Description |
| --- | --- |
| `docs/research/asp-benchmark/README.md` | Folder index for the design and plan |
| `docs/research/asp-benchmark/asp-benchmark-harness-design.md` | This design document |
| `docs/research/asp-benchmark/asp-benchmark-harness-implementation-plan.md` | Phased implementation plan |
