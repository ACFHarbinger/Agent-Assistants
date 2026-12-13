> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** `dashboard/src/screens/ca_orchestrate`. **Lane:** planner/recurrence/review. This repo *is* the orchestrator; drop cross-app IPC.

# Coding-Assistants Integration — Module Roadmap

**Related modules**: [Planner](planner.md), [AI Intelligence](ai_intelligence.md), [Android](android.md).

Second Mind is the desktop HQ for dispatching and following agent work. Coding-Assistants remains the execution/orchestration application. The owner's reference checkout is `/home/pkhunter/Repositories/Repo/Coding-Assistants`; installations must use configurable discovery/connection settings rather than a hardcoded path.

## Integration Basis and Sequencing

Read-only inspection found hub task creation, workspace-scoped workflow steps, task status, questions/user-input handling, cancellation/retry, and approval controls. These are candidates for reuse, not proof of an already available cross-application API.

**Release**: v1, on the desktop, after the Milestone A task model exists. It does not wait for embeddings or GraphRAG. Agent features are excluded from the phone. The Agents queue is a destination opened from the headquarters, not a block on the first screen. Opening a task shows that task's run, questions, and result. See the [release cuts](../ROADMAP.md#release-cuts).

## Desktop Task Lifecycle & Two-Way Hypergraph Bridge

- [ ] Select a supported inter-application interface and document/version the request and event contracts
- [ ] **Granular Context Export (In)**: User-controlled context compiler; dispatch configuration packages selected parent project goals, linked notes, PDF highlight anchors, and open `#Limitation`s into the task payload
- [ ] **Structured Knowledge Writeback (Out)**: Agents can write structured entities back to Second Mind (logging `#Experiment` results, filing newly uncovered `#Limitation` anchors, and proposing subtasks). Note and limitation text updates the vault files; planner and typed edges update CozoDB
- [ ] Persist the relationship between the Second Mind task and Coding-Assistants run(s); reconnect and retries must not accidentally dispatch duplicate work
- [ ] Show queued/running/failed/completed execution states in the Agents destination and on the originating task. The first screen links to that destination and does not list the runs itself
- [ ] Surface agent questions and route the user's replies back to the correct run
- [ ] Display progress, results, and produced artifact references alongside the originating task/project
- [ ] Support cancellation, retry, and opening the corresponding Coding-Assistants session
- [ ] Distinguish an agent run completing from the user's task being accepted as complete; review and automatic status changes follow the selected authority policy
- [ ] Reconcile state after either application restarts or the connection drops

## User-Selected Authority & Review Policies

The user has full control over agent authority, with a configurable setting supporting all three review modes:

- [ ] **Mode 1 — Staging Queue / Review Inbox**: All agent-created knowledge nodes, limitations, and subtasks land in a dedicated staging area on the task/inbox for explicit user review and 1-click approval
- [ ] **Mode 2 — Direct Write with Activity Feed**: Agent writes note text to the vault and structured rows into CozoDB, and the HQ displays an activity log with reversible change history
- [ ] **Mode 3 — Granular Per-Action Policy**: Independent toggles by action type (e.g. task status updates and experimental test metrics write directly, while creating new subtasks or `#Limitation` anchors requires explicit approval)
- [ ] Settings for agent-created subtasks, schedule changes, progress updates, follow-up dispatch, and task completion
- [ ] Apply the authority policy consistently at the Second Mind boundary and the Coding-Assistants execution boundary
- [ ] Make effective permissions visible and revocable; record changes and their originating run
- [ ] Reversible plan changes with review/undo where possible; distinguish these from external execution side effects

## Local and Authorized Cloud Execution

- [ ] Keep the core HQ, planner, and knowledge storage usable offline
- [ ] Allow local providers; permit cloud providers for delegated work only when the user allows it
- [ ] Show the selected provider and context-sharing scope; enforce permission before context leaves the device
- [ ] Send only authorized task/context content; cloud permission is not blanket permission to export the graph
- [ ] Honor permission revocation for subsequent dispatches and context transfers
- [ ] Keep human work-session totals separate from agent runtime, even when both concern the same task

## Acceptance Criteria

- Dispatch, progress, questions/replies, result review, cancellation, and retry are usable from the desktop HQ.
- Reconnecting does not duplicate a run or incorrectly complete its source task.
- Disallowed schedule/task mutations and unapproved cloud context transfer are blocked before execution.
- Local planning remains usable when Coding-Assistants is unavailable; failures are visible on the affected run.

## Open Implementation Choices

Connection transport, interface compatibility, result/artifact mapping, permission presets, and completion-review defaults remain open. Integration depth is a product objective; implementation should reuse the orchestration application rather than duplicate its execution engine.
