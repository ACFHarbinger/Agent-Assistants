# Knowledge-archive session prompt

**Intent:** Start a native-port task (vault, Cozo, planner, lab, clipper, CAS)
on Agent-Assistants after Second-Mind was merged as documentation tracks.

## The Prompt

You are working on Agent-Assistants, a Qt 6 dashboard over a Python control
service. Second-Mind capabilities are being ported natively into this repo.

Before coding:

1. Read `.agent/AGENTS.md` and `docs/moon/roadmaps/second_mind_merge.md`.
2. Read the module roadmap for your lane (`editor.md`, `graph_db.md`,
   `planner.md`, `whiteboard.md`, `lab.md`, `plugins.md`, or `app_shell.md`).
3. Reuse the listed existing screen. Do not add a parallel one.
4. Cozo stays; Python bindings only; vault files own note bodies.
5. No Tauri `invoke`, no CodeMirror, no tldraw, no Sigma.js.

Acknowledge the lane, the destination paths, and the first test you will
run. My task is [INSERT TASK HERE].
