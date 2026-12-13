> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

**Agent-Assistants destination:** existing `android/` companion. **Lane:** planner/recurrence/review (phone HQ); notifications under the middleware reminders lane.

# Android Companion — Module Roadmap

**Proposed path**: `android/` (not implemented). **Language**: Kotlin.

The first Android version carries the daily planning and tracking part of the HQ onto the phone. It supports use with the PC off and does not require a cloud account. The owner asked to keep initial synchronization simple and defer agent features on Android.

## Scope and Dependencies

**Release**: v1 phone headquarters, after the desktop Milestone A contracts exist. It is part of the morning switch and does not include PDF reading, the whiteboard, or agents. Simple local sync ships with the phone. Desktop trust is the vault folder plus CozoDB/PDF snapshots; it does not wait on sync. See the [release cuts](../ROADMAP.md#release-cuts).

## First Android Version

- [ ] Today view with habits, tasks, approaching/overdue actions, and focused/comprehensive display setting
- [ ] Reading tasks by title. Opening the PDF and highlighting stay on the desktop
- [ ] Revisit queue as text. Creating `MIGHT_UNBLOCK` links and opening the whiteboard stay on the desktop
- [ ] Monthly agenda overview and daily schedule
- [ ] Create/edit/manage projects, nested projects, tasks, deadlines, and intended start dates
- [ ] Manual effort and lead-time inputs; expose planning-proposal and automatic-estimation preferences consistently with desktop, with manual fallback if the estimator is unavailable
- [ ] Habit check-ins and per-habit target/missed-session settings
- [ ] Work timers, pause/resume, manual duration entries, and corrections
- [ ] Explicit project/task-to-habit links and the same deduplicated time-credit rules as desktop
- [ ] Configurable modular help for postponed or approaching-deadline tasks
- [ ] Local storage and offline edits, including when the PC is off
- [ ] No agent dispatch, questions, review, or monitoring in the first release; revisit after the planner companion is usable

## Simple Own-Device Synchronization

Offline use followed by local synchronization when devices reconnect. The owner decided on a configurable sync transport with **Local Wi-Fi P2P as default**, and an **explicit conflict prompt** model for concurrent edits.

- [ ] Configurable transport: **Local Wi-Fi P2P** (mDNS discovery + local WebSocket exchange) as the default for planner events; folder-based sync (shared directory e.g. via Syncthing) as an alternative that can also carry the Markdown vault
- [ ] Share stable task/project/habit/session identifiers and compatible schema versions between Rust desktop and Kotlin mobile
- [ ] Transfer edits, completions, work sessions, and deletions without duplicate application (additive CRDT-style events for logs/timers)
- [ ] Show last sync, pending changes, and failures; never imply unsent edits are already on the other device
- [ ] **Conflict Resolution (Option B)**: Concurrent conflicting edits to tasks or notes preserve both versions and flag an explicit conflict prompt in the HQ Inbox for 1-click triage
- [ ] Reconcile overlapping phone/desktop work sessions before calculating aggregate work time
- [ ] Keep remote/cloud sync and external relay servers outside the scope; all sync occurs directly between owner's devices

## Notifications With the UI Closed

- [ ] Persist scheduled reminders and use an Android-appropriate background delivery mechanism
- [ ] Support notifications with the UI closed, independent of the desktop being online
- [ ] Provide on/off and reminder-intensity controls; honor notification permission and device settings
- [ ] Reconcile schedules after restart/time changes and suppress duplicate overdue bursts
- [ ] Clearly distinguish supported background delivery from OS force-stop, disabled permissions, or device power-off

## Acceptance Criteria

- Record tasks, habit check-ins, and work sessions offline, then reconnect without losing or duplicating records.
- One hour on work linked to two habits credits both habits but remains one hour in total workload, even after repeated synchronization.
- Notification settings work with the UI closed; turning reminders off stops future reminder delivery.
- Conflicting task edits and overlapping timers are visible and recoverable.

## Open Implementation Choices

Kotlin UI toolkit, local persistence, supported Android versions, and release timing remain to be chosen. Synchronization transport (Wi-Fi P2P default) and conflict resolution (Inbox triage prompt) are decided. Agent features are explicitly deferred beyond this first mobile version.
