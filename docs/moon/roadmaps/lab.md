> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/research` and `workbench`. **Lane:** lab. ADR-001 still wins over this file.

# Research Lab — Module Roadmap

**Paths**: `frontend/src/lab/`, `frontend/src-tauri/src/lab/` (behind the cargo feature `lab`), `schemas/0NN_lab.cozo` (next free migration number), `schemas/contracts/` (pinned copies)

**Release**: a **parallel track** beside Milestone A and v1 (owner decision, 2026-12-02). The morning-switch priority is unchanged. Lab work packages are gated on the phase exits of [ADR-001](../research/lab/ADR-001-lab-architecture.md), not on v1. See the [release cuts](../ROADMAP.md#release-cuts).

**Sources**: [ADR-001](../research/lab/ADR-001-lab-architecture.md) is the decision record. It synthesises the ten proposals and four reports under [`research/lab/`](../research/lab/README.md). Where this roadmap and ADR-001 disagree, ADR-001 wins until it is superseded.

---

## What the Lab is

A research journal and experimental lab inside Second-Mind (owner decision, 2026-11-21), reached as `?surface=lab`. It analyses runs and datasets from the WSmart-Route general simulator, writes reports whose figures are queries bound to run ids, builds optimisation algorithms and ML models as module graphs, and keeps research claims honest.

Storage follows the existing split (ADR-001 §6):

- The vault holds prose: notes, reports, methodology, claim records, and graph documents.
- CozoDB holds the bitemporal index: datasets, runs, artifacts, module graphs, and their edges.
- Artifacts sit on disk addressed by sha256. Metric series stay in Parquet, not in the database.

A solver run never sets a claim to proved.

## Cross-repo phase gates (ADR-001 §1)

| ADR phase | Where | Second-Mind work it unlocks |
|---|---|---|
| **0. Fixtures and the reproducibility floor** | WSmart-Route only (fixtures, `Budget`, `seed_registry`, `ENV.lock`, `replay`, RNG lint) | None. Nothing in Second-Mind waits on it except through phase 1 |
| **1. Core contracts and provenance** | WSmart-Route `contracts/` | `LAB-02` pinned schemas. Phase 1 exit includes "schema copies in Second-Mind validate against the pinned version" |
| **2. Graph compiler and Lab integration** | WSmart-Route compiler + Second-Mind Lab | `LAB-05` run import, `LAB-06` `LAB1` one-shots, `LAB-07` editor, `LAB-08` bound figures |
| **W. Hub messaging and the wiki** | Coding-Assistants + Second-Mind, in parallel | `LAB-04` virtual vault mounts. Does not unlock phase 2 |

`LAB-01` (the surface) and `LAB-03` (claim records) need no WSmart-Route code and can start any time. ADR-001 §7: the claim schema can be fixture-tested in parallel with phase 0.

Out of scope here: the phase 0 WSmart-Route changes, and the `ca wiki lint` citation hook (Coding-Assistants, ADR-001 §5).

---

## LAB-01 — Lab surface scaffold

- [x] `?surface=lab` route with a taskbar entry (ADR-001 §6: the Lab is a `?surface=lab` feature) (LAB-01, #171)
- [x] Rust Lab commands live in `frontend/src-tauri/src/lab/` behind a cargo feature `lab`, so the HQ build stays light
- [x] Heavy Lab frontend dependencies are lazy-loaded per surface and never load on the HQ path
- [x] The surface works with no Python, no WSmart-Route checkout, and no network: it shows what is missing instead of failing

## LAB-02 — Pinned contract schemas

- [ ] Copies of the versioned JSON Schemas from WSmart-Route `contracts/` (`wsr.graph/1`, `run_manifest`, `benchmark.yaml`, claim frontmatter) live in `schemas/contracts/` with the pinned version and source commit recorded
- [ ] `just verify` checks that each copy matches its pin, and validates the fixture documents against it
- [ ] Bumping a pin is one reviewed change that updates the copy, the pin, and any fixtures together
- [ ] Phase 1 exit (shared with WSmart-Route and Coding-Assistants): the copies validate against the pinned version

## LAB-03 — Claim records and the promotion rules

ADR-001 §4. A claim is a vault note with four independent fields:

```yaml
empirical:     none | supported | refuted
formal:        missing | statement_only | formalized
faithfulness:  unchecked | reviewed-statement | concern
review:        draft | reviewed
```

- [x] `#Claim` supertag with the four fields `empirical`, `formal`, `faithfulness`, and `review` in frontmatter; the vault stays the write authority (LAB-03, #173)
- [x] A run may add `SUPPORTS` or `REFUTES` evidence and write `empirical` only; it never writes `formal`, `faithfulness`, or `review`
- [x] `formal: formalized` records the Lean declaration and the axiom list from the build; a README sentence naming axioms stays tagged `per README` until that build exists
- [x] `review: reviewed` requires `empirical != refuted`, `faithfulness != concern`, and either `formal != missing` or a reviewed bibliographic source; `concern` blocks every promotion
- [x] Prose that says a claim is proved is flagged unless `formal: formalized`, `faithfulness: reviewed-statement`, and `review: reviewed` all hold
- [x] Three fixture claims get the expected lint verdicts (phase 1 exit); the schema moves under `LAB-02` pins when it lands

## LAB-04 — Virtual vault mounts

ADR-001 §5, phase W.

- [x] Mount another repository's wiki (`.agent/wiki/` in a code repo, `wiki/` in the research repo) into the vault tree as a virtual mount (LAB-04, #174)
- [x] Writes stay in the writable root and go through the existing `base_sha256` conflict path; a mount is never silently overwritten (mounts are read-only in this release: the editor refuses edits to a mounted page)
- [x] Every mount is indexed like the vault (wikilinks, anchors, backlinks), and the index is rebuildable from the files
- [x] A mount that disappears or changes branch shows as unavailable, not as deleted notes

## LAB-05 — Lab schema migration and run-bundle import

- [ ] A Lab migration, `0NN_lab.cozo` at the next free number (ADR-001 names it `012_lab.cozo`; 012 is now `012_occurrence_history`, #180, and 013–030 are taken by S076–S077, so the next free number is 031): `dataset`, `run`, `artifact` (path + sha256), metric summaries, and `module_graph`, with edge types such as `PRODUCES`, `EVALUATES`, `USES_DATASET`, `USES_MODULE`, `TESTS_HYPOTHESIS`. Full metric series stay in Parquet files
- [ ] Import one archived run bundle (validated against the pinned `run_manifest`) into the Lab
- [ ] Phase 2 exit: the imported run's metric hash matches the archive
- [ ] Runs link to `#Experiment` notes; a run never edits a claim beyond `empirical` evidence (`LAB-03`)

## LAB-06 — `LAB1` CLI one-shots

- [ ] Call the WSmart-Route `LAB1` CLI one-shot commands (`catalog`, `validate`, `run`) as child processes from the `lab` feature, with streamed progress events
- [ ] Runs that finish are imported through `LAB-05`
- [ ] A graph flagged as exploration mode (interpreter tier) is shown as such and never enters the golden set
- [ ] `lab-serve` (a long-lived process) is added only when the editor needs live `validate`

## LAB-07 — Module-graph editor

- [ ] Typed-port graph editor built on xyflow, started only after `validate` exists (ADR-001 §1, phase 2)
- [ ] The module catalog and port types come from `catalog`; validation comes from `validate`, not from hard-coded link rules
- [ ] Graph documents are vault files in `wsr.graph/1` and are mirrored as `module_graph` rows
- [ ] Moving a node is shown as a result-changing edit (its RNG stream changes); renaming its display id is not (ADR-001 §2)
- [ ] Phase 2 exit (shared): the classic chain, loaded as a preset, matches the phase 0 waste fixture on the locked machine

## LAB-08 — Figures bound to run ids

- [ ] A figure block in a note is a query bound to one or more run ids, not a pasted image
- [ ] Report export fails when a figure has no bound run (no orphan figures, ADR-001 §6)
- [ ] A figure shows when its runs or their metric hashes have changed since it was written

---

## Unscheduled

From the [Second-Mind Lab report](../research/lab/reports/second-mind.md) §5. These come from one agent's investigation, not a decision. No work packages exist for them yet.

- Data explorer: Rust loaders (CSV, NPZ, Arrow, Parquet), Arrow into DuckDB-Wasm, OLAP pivots and auto-charts, `#Dataset` nodes
- MLflow and Optuna import into `#Run` nodes; a generic process runner and run monitor
- Reports v1: Mermaid, chart, and cite blocks in the editor; figure/table/equation numbering; HTML/PDF export generalised from the WSmart-Route `gen/` engine; BibTeX import
- Knowledge map: graph view with a mindmap mode, a literature layer (`#Paper`, `#Author`, `CITES`), field clustering, and experiment → run → paper lineage. Overlaps `LT-01`, `LT-11`, `LT-12`, and `LT-14`
- Methodology and lab journal: `#Hypothesis`, `#Protocol`, and `#Experiment` templates, planned-vs-executed run tracking, and a pre-registration snapshot as a time-travel query
- Later: cloud runner, PPTX/DOCX export, a Jupyter bridge

## Open questions

Decided by ADR-001: the Lab is a Second-Mind surface, not a separate app, and the module-graph editor uses xyflow. These remain open:

1. **React 19.** The report recommends bumping Second-Mind from React 18 to 19 before porting WSmart-Route Studio code. The whiteboard (`@tldraw/tldraw` 5.5) shipped on React 18.
2. **Code execution in notes.** A Jupyter kernel or Python cells, or only declarative chart/SQL blocks plus runs launched through `LAB1`? `LT-13` already plans Python execution later.
3. **Literature sources.** May the Lab call OpenAlex, Semantic Scholar, or arXiv (opt-in), or only import files (BibTeX, PDF)? The app is local-first.
4. **Export targets.** HTML and PDF only, or also LaTeX papers, PPTX, and DOCX like the WSmart-Route `gen/` engine?
5. **WSmart-Route Studio.** Does the Studio app stay alive once the Lab can import runs, or does it become a thin consumer and retire?
6. **Lean and proof work.** Are Lean projects and proof-status tracking in scope for the Lab, beyond the `formal` field of a claim record?
7. **Styling.** Keep plain CSS in Lab components, or allow Tailwind inside them only?
