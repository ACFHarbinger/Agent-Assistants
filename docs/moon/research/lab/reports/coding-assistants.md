> **Imported from Second-Mind `7cc17f3`.** Keep as evidence; do not treat Tauri paths as Agent-Assistants destinations. See [second_mind_merge.md](../../../roadmaps/second_mind_merge.md).

# Report 3 (Rogue Play agent): Coding-Assistants: comms + long-term "wiki" memory — investigation report

*Read-only investigation, 2026-11-21 (Europe/Lisbon). Clone: a local clone of `Coding-Assistants` (HEAD `b418a97`). Nothing was pushed, modified, or launched.*

## 0. TL;DR

The repo is much further along than "add comms + memory". It already has:
- a SQLite **Hub** with durable messages, wakes and journals,
- three-tier memory with sqlite-vec embeddings, memory-to-memory graph links, LLM consolidation and auto-recall,
- A2A Agent Cards and a JSON-RPC listener,
- an in-process event bus,
- about ten provider-native harness bridges.

What it lacks is the **Karpathy/Chase "wiki" layer**. Today's memory is a pile of atomic notes plus a one-way Markdown dump. There are no:
- compiled entity, concept or topic pages
- immutable raw-source layer
- `index.md` / `log.md`
- ingest, query-file-back or lint operations
- claim-level provenance
- round-trip human edits

Messaging also lacks threads, typed handoff payloads, and a durable question/decision queue for the human. Self-continuity is only an append-only free-text journal.

Recommendation: build a **Wiki layer on top of the existing HubStore**. Don't build a parallel system. Markdown pages in a git repo are the agent and human surface, SQLite is the index and provenance graph, and the existing `messages`, `wake`, `bus` and `a2a` handle transport.

## 1. What the repo contains

| Area | Path | Notes |
|---|---|---|
| Desktop app (Tauri 2 + React 19) | `src/`, `src-tauri/src/` | In-app orchestrator: `src-tauri/src/agent/{orchestrator,prompt_builder,memory_recall,periodic_consolidation,suborch,write_bridge,budget}.rs`. Markers `[[ASK_AGENT:Role]]`, `[[ASK_USER]]`, `[[WRITE]]/[[APPEND]]/[[EDIT]]` (`prompt_builder.rs`, `orchestrator.rs`, `suborch.rs`). LLM clients in `src-tauri/src/client/`. |
| Shared store library | `crates/hub/` (~70k LOC Rust incl. tests) | `HubStore` at `$CA_HOME` (default `~/.coding-assistants`). Schema in `crates/hub/src/store/policies/audit.rs::migrate()`: idempotent `CREATE TABLE IF NOT EXISTS` plus `ALTER`s, with no versioned migration framework. |
| CLI `ca` | `crates/cli/src/command/{memory,msg,harness,schedule,review,…}.rs` | GUI-free surface any agent can shell out to (`crates/README.md` has the full cheat-sheet). |
| TUI | `crates/tui/` | Ratatui client (epic #134). |
| MCP | `crates/mcp/core/` (`CONTRACT.md`, `memory_tools.rs` = `remember`/`recall`), per-app bridges `crates/mcp/{blender,krita,godot,…}`, `crates/claude/` (Claude Code Channel bridge) | `hub::mcp` renders server entries into `.mcp.json`, `.gemini/settings.json`, `opencode.json`, and Codex `config.toml`. |
| Harness bridges | `crates/hub/src/bridge/*` (claude, gemini/agy, grok ACP leader, cursor `agent`, qwen, kimi, vibe, hermes, muse), `crates/hub/src/harness/{spawn,inject,…}.rs` | Capture and inject, managed vs observed sessions, single-writer leases (C12/C14). |
| A2A | `crates/hub/src/a2a/{rpc,push,notifier}.rs`, `src-tauri/src/server/a2a.rs` | A2A v0.3 JSON-RPC (`message/send`, `tasks/get`, push configs). Loopback by default, pairing token. |
| Event bus | `crates/hub/src/bus.rs` | Bounded in-process pub/sub (`agent-event`, `agent-memory-recall`, …). Not yet cross-process (#76). |
| Remote | `crates/hub/src/remote/{discord,telegram}.rs`, `android/`, TCP :5555 | Human channels. |
| Cloud sync | `crates/hub/src/sync/*` | Encrypted snapshot, journal-backed merge, tombstones (S1–S13). |
| Governance / legacy bus | `.agent/AGENTS.md`, `.agent/cache/AGENT_BUS.md` (17,202 lines), `.agent/messages/*`, `.agent/reports/<agent>/*` | The Markdown bus is being retired (C13 planned, C15 done → `bus_entries` table). |
| Roadmaps | `docs/moon/roadmaps/{memory,communication,platform,…}.md`, `.agent/reports/chat/memory_and_creative_mcp_program_20260829.md` | Memory M1–M7, Comms C1–C16. |

How it runs:
- `npm run tauri dev` for the desktop app.
- `cargo build -p cli` builds `ca` (`ca init`, `ca msg send`, `ca inbox watch --forward <adapter>`, …).
- Agents in external harnesses join through `ca`, MCP, or a provider bridge.

## 2. Existing comms and memory mechanisms (as built)

### Messaging (`crates/hub/src/store/messages/*`, tables `messages`, `message_recipient_sets`, `read_markers`, `wake_requests`, `bus_entries`, `tasks`, `work_sessions`)
- `MessageKind` = `message | handoff | wake | system` (`store/types.rs:82`). Each message stores sender, receiver, workspace, task, status, `acked_at` and `context_body`.
- Session addressing works for all, a subset, or one (C10). A send can carry `task`/`wake` tags (C11) with a `policy_decision`.
- Wakes are deduplicated, can require a human gate, and follow a `WakePolicy` (C3/C4). They are also mirrored as files under `wake/*.json`.
- Workflows (C5) support `parallel_group`, retries, and step-level `handoff_metadata` (`reason`/`priority` only) plus a `context_filter` (`store/handoff_filter.rs`, `store/tasks/handoff.rs`).
- Budget pause produces a Markdown handoff (`ca budget pause --objective --completed --missing --delegate-to`).
- `ca inbox watch` provides a JSONL stream for long-lived adapters (C9). Example: `scripts/codex-harness-adapter`.
- Missing:
  - no `reply_to`/thread id on messages (grep confirms)
  - bodies are free text, with no schema for findings, claims, questions or decisions
  - no durable "question for the human" object; `[[ASK_USER]]` is a modal in the desktop app only

### Memory (`crates/hub/src/store/models/{memories,memory_links,embeddings,consolidation}.rs`)
- `memories(id, scope workspace|global, workspace_path, tier short_term|episodic|semantic, agent_id, title, body, tags_json, stale, source_event_id, tool, timestamps)`.
- `memory_links(from, to, relation, created_by)` supports a recursive-CTE `related_memories` and a Jaccard matcher with `off`/`suggest`/`auto` modes. The auto threshold was recalibrated from 0.55 to 0.35 on real data.
- `memory_vectors`: a sqlite-vec `vec0` table, 384-d, using fastembed. Hybrid search uses RRF (M1). KNN is a full-table scan (#264).
- Consolidation clusters short-term memories into one episodic summary, links the sources as `consolidated_into`, and marks them stale without deleting them. There is an optional auto-run after tasks (off by default).
- Auto-recall is injected into in-app orchestrated prompts after `.agent/project_memory.md`, with a 6,000-character budget (`src-tauri/src/agent/memory_recall.rs`).
- Export: `ca export-markdown [--commit]` writes a one-way dump to `markdown/shared_memory.md` (episodic, semantic and handoffs). There is no import.
- Private journals: `journals/<agent>/journal.md` (`store/messages/wakes.rs:263 append_private_journal`). These never reach shared tables. Encryption is still open (M4).
- Audit: a SHA-256-chained filesystem observation log (`ca audit verify`).
- MCP `remember`/`recall` exists, but only inside creative-tool bridges (`crates/mcp/core/src/memory_tools.rs`). Workspace scoping is tracked in #267. There is no general `coding-assistants-memory` MCP server.

## 3. The reference idea

- **Karpathy, "LLM Wiki"** (gist `karpathy/442a6bf555914893e9891c11519de94f`, 2026-04-04). It has three layers:
  1. immutable **raw sources**
  2. a **wiki** of LLM-maintained, interlinked Markdown pages (entities, concepts, summaries, comparisons, an evolving synthesis)
  3. a **schema** file (AGENTS.md or CLAUDE.md) giving conventions and workflows

  It defines three operations:
  - **Ingest:** one source touches 10–15 pages.
  - **Query:** answer with citations and *file good answers back* as pages.
  - **Lint:** find contradictions, stale claims, orphans, missing pages and gaps.

  Two special files support navigation: `index.md` (a catalog) and `log.md` (append-only, `## [YYYY-MM-DD] op | title`, so it is greppable). Search such as qmd (hybrid BM25/vector) is only needed past about 100–200 pages. Obsidian is the viewing IDE, and the wiki is a git repo.
- **Harrison Chase, "Wiki Memory"** (X article, 2026-06-30, the post Afonso linked). The emerging pattern is that an agent compresses noisy raw data (logs, experiments, transcripts, code) into a "persistent, structured, inspectable" layer that is updated over time. The raw data is anything an agent can read; the format is files; compression and maintenance are done by an agent. Wikis are for *durable domain knowledge*, not short-term conversation state, preferences or high-frequency logs. He cites DeepWiki, Factory AutoWiki, Letta, Mem0 and Zep.

Implication: keep the Hub's tiers for episodic and short-term state, and add the wiki as the **semantic/durable** layer.

## 4. Proposed design

### 4.1 Long-term wiki memory ("Hub Wiki")

**Storage.** Use a git repository per knowledge domain ("vault"), e.g. `~/.coding-assistants/wikis/<vault>/` or a repo path, so it opens as an Obsidian vault:

```
<vault>/
  SCHEMA.md            # conventions + workflows (co-evolved; agents read first)
  index.md             # generated catalog: page, one-line summary, kind, updated, #sources
  log.md               # append-only: "## [2026-11-21T16:30Z] ingest | <title> | by grok | src:<hash>"
  raw/                 # immutable sources (papers, transcripts, run outputs); content-addressed
    <sha256>.<ext> + <sha256>.meta.json   # url, title, fetched_at, license, added_by
  pages/
    entities/  concepts/  results/  problems/  methods/  people/  syntheses/  questions/
  agents/<agent>/self.md   # self-continuity page (see 4.3), shared-readable
  decisions/ADR-*.md       # human/agent decisions with rationale
```

**Page format.** Markdown with YAML frontmatter:

```yaml
id: concept/extension-complexity      # stable slug
kind: concept | entity | result | problem | method | synthesis | question | decision
title: Extension complexity
status: draft | reviewed | disputed | superseded
confidence: low | medium | high
sources: [raw:9f3a…, msg:<uuid>, mem:<uuid>, run:<id>, lean:<decl>]   # page-level provenance
supersedes: [] ; superseded_by: null
links_out: auto   # computed
updated_at, updated_by, reviewed_by
```

Inside the body:
- Claims cite sources inline: `… lower bound 2^{Ω(√n)} [^raw:9f3a#p12]`.
- Wiki links use `[[concept/xyz]]`, which works with Obsidian's graph.
- Disputed claims go in a `> [!contradiction]` callout that cites both sources.

**SQLite index (extend `HubStore`; don't replace it).** Add these tables:
- `wiki_pages(id, vault, path, kind, title, status, confidence, content_hash, updated_at, updated_by)`
- `wiki_links(from_page, to_page, relation)`. This reuses the `memory_links` semantics; an option is to make pages a `memories` row of `tier=semantic, kind=page`.
- `wiki_claims(id, page_id, span_hash, text, status)` and `wiki_citations(claim_id, source_ref)` for **claim-level provenance**.
- `wiki_sources(sha256, uri, meta_json, added_by, added_at)`.
- Embeddings reuse `memory_vectors`, chunked per page section. FTS5 provides BM25, giving hybrid search like qmd.

The Markdown is the **source of truth** for content, and SQLite is a rebuildable index (`ca wiki reindex`). This flips today's one-way `export_markdown` into a round trip, so human edits in Obsidian are picked up through a file watch or a git hook.

**Operations (CLI + MCP + Tauri, one implementation in `crates/hub/src/wiki/`).**

| Op | Signature (sketch) | Policy |
|---|---|---|
| `ingest` | `ca wiki ingest --vault V <path-or-url> [--note]` | Copies the file to `raw/` (hash), runs the maintainer agent, and produces a **patch set** (page diffs plus a log entry). The patch is applied on a branch `wiki/ingest-<hash>`. Pages with `status: reviewed` need a human gate before merge (reuses WakePolicy/human gates). |
| `query` | `ca wiki query --vault V "<q>" [--file-back]` | Reads `index.md`, then hybrid search, then the pages, and answers with citations. `--file-back` writes the answer as a `synthesis/` page (same patch flow). |
| `remember` (fast path) | existing `ca memory write` | Writes short-term or episodic records. These stay atomic and are **not** wiki pages. |
| `distill` | `ca wiki distill --since <ts>` | The new consolidation step. It takes clusters of episodic memories, handoffs and bus_entries (the existing `consolidation_clusters`) and proposes wiki page updates. Sources are marked `consolidated_into: page`. |
| `lint` | `ca wiki lint [--fix-proposals]` | Deterministic checks: orphans, dangling `[[links]]`, pages without sources, uncited claims, superseded pages still linked, `index.md` drift. LLM checks: contradictions between claims, stale claims versus newer sources, missing concept pages, suggested questions. Output is a lint report page plus optional patch proposals, never silent edits. Scheduled through `schedule_trigger` (for example nightly). |
| `get`/`search`/`backlinks`/`history` | MCP tools `wiki_search`, `wiki_read`, `wiki_backlinks`, `wiki_propose_edit`, `wiki_log` | Agents in any harness use one new general **`coding-assistants-memory` MCP server**. This generalises `crates/mcp/core/src/memory_tools.rs` and closes #267. |

**Write, read and compaction policies.**
- **Write:**
  - Agents never write `raw/`.
  - Wiki edits are proposals (git branch plus a `wiki_proposals` row).
  - Auto-merge is allowed only for `draft` pages and for append-only sections ("Open questions", "Log").
  - Edits to `reviewed` pages, deletions and status changes go through the human gate.
  - One writer lease per page (reuse the C14.1 single-writer lease idea) avoids races between parallel agents.
- **Read:** at session start an agent gets this budgeted bundle:
  1. `SCHEMA.md` digest
  2. its own `self.md`
  3. top-k pages from hybrid search on the task
  4. the last N `log.md` entries

  The existing 6,000-character recall budget becomes a per-section budget.
- **Compaction:**
  - short_term → episodic: existing consolidation.
  - episodic → wiki: `distill`, with sources kept and linked.
  - Superseded pages are kept with `superseded_by`; nothing is ever hard-deleted without the human.
  - `log.md` rotates yearly to `log/2026.md`.
- **Provenance:**
  - Every claim maps to one or more of `raw:<sha>`, `msg:<uuid>`, `mem:<uuid>`, `run:<id>`, `commit:<sha>`, `lean:<decl>@<commit>`.
  - Git authorship uses co-author trailers (`git/messages/*_coauthor.msg` already exists).
  - The audit hash chain covers wiki writes.
- **Privacy:**
  - Private journals stay out.
  - Each vault carries a sharing policy, and cloud sync already encrypts.
  - The Riemann/P-vs-NP research vault should be separate from code-project vaults.

### 4.2 Inter-agent and human messaging upgrades

These build on `messages`, `wake`, `bus.rs` and `a2a`.
1. **Threads:** add `thread_id` and `reply_to` to `messages`, plus `ca msg reply --to-msg <id>`. A2A `contextId` maps to `thread_id`.
2. **Typed envelopes:** `MessageKind` gains `finding | claim | question | decision | review_request | result`. These carry a JSON `payload` validated by schema (like `validate_handoff_metadata`). Examples:
   - `question{to: human|agent, options[], blocking: bool, deadline}`
   - `decision{question_id, choice, rationale, decided_by}`
   - `finding{summary, evidence[], confidence, wiki_refs[]}`
   - `handoff{objective, done[], open[], risks[], artifacts[], wiki_refs[], next_owner}` (generalises the budget-pause handoff)
3. **Human queue:** durable `question` messages addressed to `human` appear in the desktop app, the TUI, Android, and Discord/Telegram (`remote/`). Blocking questions park the task through the existing pause machinery. Answers become `decision` messages, and decisions auto-file into `decisions/ADR-*.md` in the wiki. This also covers Afonso's "questions are never approvals" rule: only an explicit `decision` unblocks.
4. **Cross-process bus:** expose `bus.rs` topics over a local socket or SSE (finishing #76) so external harnesses subscribe without polling. `ca inbox watch` stays as the JSONL fallback. Add topics `wiki:page-changed`, `wiki:lint`, `msg:question`.
5. **Blackboard per research task:** a `work_session` gets a linked wiki page `syntheses/<session>.md` as its shared scratchpad. Agents post `finding`s, and a moderator role distils them into the page. This replaces the legacy `AGENT_BUS.md` narrative (C13/C15).
6. **A2A interop:** Agent Cards advertise wiki and memory skills, so external peers can call `wiki_query` as an A2A task under the same budget and approval policy.

### 4.3 Self-continuity across sessions

- **`agents/<agent>/self.md`** (wiki page, shared-readable, agent-writable). It holds:
  - identity and role, plus standing instructions from the human (linked to decisions)
  - current commitments (open tasks and threads)
  - lessons learned (each linked to the episode it came from), known failure modes, and preferences
  - a "where I left off" section
- **Session-end ritual** (hook on task complete, budget pause, or harness stop; a `bridge/stop.rs` hook exists):
  1. The agent writes a structured `handoff` to *itself* (`next_owner: self`).
  2. It updates the "where I left off" section of `self.md`.
  3. It appends a `log.md` entry.
- **Session-start ritual:** the recall bundle in 4.1 plus unread threads (`read_markers`) plus open questions it asked.
- **Private journal** stays free-form and private. `distill` may only *propose* promoting journal lessons to `self.md`, with the agent's own consent (no human-forced read).
- **Cross-harness identity:** the same `agent_id` across Claude, Codex, Grok and other harnesses shares one `self.md`. Per-harness quirks go in subsections.

### 4.4 Research specialisation (complexity theory, later)

- Use a dedicated vault `complexity-research` with page kinds:
  - `problem` (e.g. TSP polytope, CUT)
  - `result` (a theorem, with fields `statement`, `status: proved|conjectured|refuted`, `assumptions`, `source`, `lean: decl@commit | none`)
  - `technique` (e.g. rectangle covering, info complexity, PCP/gap reductions)
  - `special-case` (with `stress_test: run:<id>`)
  - `open-question`
- **Lean linkage:** a `lean:` provenance kind pointing to a declaration plus a commit. Lint flags `status: proved` without either a reviewed `lean` reference or a peer-reviewed `raw` source, and flags any claim that depends on a `sorry`/axiom (parse `#print axioms` output).
- **Stress-test runs:** experiment outputs are `raw/` sources (content-addressed), and results pages cite `run:` ids. This connects to the planned WSmart-Route and Second-Mind lab.
- **Epistemic hygiene:**
  - `confidence` and `status` fields are mandatory on `result` pages.
  - A lint rule: "an extraordinary claim (e.g. a separation result) requires ≥2 independent verifications recorded as `review` messages."
  - Contradictions are surfaced, never auto-resolved.

## 5. Phased plan

| Phase | Scope | Key interfaces | Exit criteria |
|---|---|---|---|
| **W0 Spike (1–2 slices)** | Hand-built vault plus `SCHEMA.md` for one real domain. Agents use plain file tools plus `ca`. | none new | One ingest, one query file-back, and one lint by hand. Measure page counts and recall quality. |
| **W1 Wiki core** | `crates/hub/src/wiki/{vault,page,frontmatter,index,log,links}.rs`; tables `wiki_pages/links/sources`; `ca wiki init/reindex/read/search/backlinks`; FTS5 plus the existing vectors | `WikiStore::{open_vault, reindex, read, search_hybrid, backlinks}` | Reindex is deterministic from the Markdown alone. Obsidian edits are reflected. |
| **W2 Proposals + gates** | `wiki_proposals`, git-branch patch apply, page writer lease, human gate via WakePolicy, audit chain | `propose_edit(page, patch, sources) -> ProposalId`; `approve/reject` | No unreviewed edit lands on a `reviewed` page. Parallel agents get no lost updates. |
| **W3 Ops** | `ingest`, `query --file-back`, `distill` (from consolidation), `lint` (deterministic first, then LLM); scheduled lint | `WikiMaintainer` trait (provider-agnostic, uses `client/llm.rs` or a harness) | A single ingest updates more than 3 pages with citations. Lint finds seeded contradictions and orphans in tests. |
| **W4 Memory MCP server** | `coding-assistants-memory` MCP (wiki + memory + msg tools), rendered into every client config via `hub::mcp` | MCP tools `wiki_search/read/backlinks/propose_edit/log`, `memory_remember/recall`, `msg_send/reply/ask_human` | Claude Code, Codex, Gemini and Grok can each query and propose from inside their harness (closes #267). |
| **C-A Typed messaging** | `thread_id`, `reply_to`, typed kinds and payload schemas, human question queue across desktop/TUI/Android/remote, decisions → ADR pages | `send_typed(envelope)`, `ask_human(question) -> blocks task` | A full question → decision → unblock loop works, and the ADR is filed. |
| **C-B Bus out-of-process** | Socket/SSE fan-out of `bus.rs` (#76); wiki and question topics | `subscribe(topics)` | External harness latency is under 1 s without polling. |
| **S Self-continuity** | `self.md`, start/end rituals in the orchestrator and the bridges' stop hooks | `session_bundle(agent, task) -> Bundle` | An agent resumes a multi-day task with no human re-briefing (an acceptance test like M6). |
| **R Research vault** | Complexity-theory schema, Lean provenance plus the axiom lint, `run:` sources | `lean_ref`, lint rules | Seeded with a known literature set (e.g. Fiorini et al. 2012, Rothvoß 2014). Lint is correct on those. |

Suggested order: W0 → W1 → W2 → C-A (small, high value) → W3 → W4 → S → C-B → R.

## 6. Risks

- **Scope and overlap.** The repo already has M1–M7 and C1–C16. A parallel "memory v2" would duplicate them. Mitigation: wiki tables live in `HubStore`, reuse `memory_links`, `memory_vectors` and consolidation, and add a "Track W" section in `docs/moon/roadmaps/memory.md`.
- **Two sources of truth.** Markdown and SQLite can drift. Mitigation: Markdown is authoritative for content, SQLite is fully rebuildable, and content hashes detect drift.
- **Wiki rot and hallucinated synthesis.** LLM-maintained pages can confidently compound errors. Mitigation: claim-level citations, a `status`/`confidence` field, contradiction callouts, human review for `reviewed` pages, and lint. This is especially important for extraordinary mathematical claims.
- **Concurrency.** Parallel agents editing the same page cause conflicts. Mitigation: proposals, per-page leases, and a git three-way merge (the `sync/merge.rs` machinery exists).
- **Token cost.** Ingest touches 10–15 pages. Mitigation: the budget gates (C6) apply to maintainer runs, use cheaper models for lint and distill, and batch.
- **Schema migration.** There is no versioned migration framework (noted in the design doc). Introduce `meta.schema_version` gating before W1.
- **Privacy leaks.** Journals or private data can leak into shared vaults. Mitigation: per-vault sharing policy and the journal isolation tests extended to the wiki.
- **Prompt injection via raw sources.** Ingested web pages could instruct agents. Mitigation: treat `raw/` as data, give the maintainer no tool access beyond proposing wiki edits, and gate high-impact actions.
- **Perf.** `vec0` full-table KNN (#264) degrades past about 10⁴ chunks. Partition by vault or add an ANN index later.
- **Repo size limit.** R1 (#158) caps modules at 500 lines, so plan the module split up front.

## 7. Open questions for Afonso

1. **Vault location:** inside each project repo (`.agent/wiki/`), in a separate git repo per domain, or in `~/.coding-assistants/wikis/`? This also decides whether a research vault is public.
2. **Gate strictness:** which wiki edits may auto-merge (draft pages only? append-only sections?), and who reviews (you only, or a reviewer agent first)?
3. **Maintainer model:** which provider runs ingest, lint and distill, local (Ollama/llama.cpp) or cloud, and what budget per run?
4. Should the wiki **replace** `markdown/shared_memory.md` export and `.agent/project_memory.md`, or coexist with them?
5. Should the **human question queue** be the canonical approval channel? Should Discord/Telegram be included, or desktop/Android only?
6. **Self pages:** shared-readable by all agents and you, or private by default like journals?
7. **Scope for the research stage:** one vault for all of complexity theory, or one per programme (extended formulations, hardness of approximation, Lean)?
8. Should this be a new roadmap track in `docs/moon/roadmaps/` (Track W) with GitHub issues? (That needs your go, since it writes to the repo.)

## 8. Sources

- Repo files cited inline (clone at a local clone of `Coding-Assistants`). Open issues read through `gh` (e.g. #76, #264, #267, #113, #147, #368, #369).
- Karpathy, *LLM Wiki* gist: https://gist.github.com/karpathy/442a6bf555914893e9891c11519de94f
- Harrison Chase, *Wiki Memory* (X article): https://x.com/hwchase17/status/2071963622298050997. It references Letta, Mem0 (arXiv 2504.19413), Zep, DeepWiki, Factory AutoWiki and LangChain memory docs.
- qmd (hybrid local Markdown search): https://github.com/tobi/qmd
