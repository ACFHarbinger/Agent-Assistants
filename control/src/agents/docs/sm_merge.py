"""Second-Mind native-port feature catalog (docs lane).

The table in ``docs/moon/roadmaps/second_mind_merge.md`` must match
``markdown_table()``. Implementation belongs to the named lane, not this module.
"""

from __future__ import annotations

from typing import NamedTuple

LANES = (
    "vault/editor",
    "graph/cozo/embeddings",
    "planner/recurrence/review",
    "whiteboard",
    "lab",
    "plugins+web-clipper",
    "middleware cas/ai/export+taskbar/reminders",
)

VAULT = LANES[0]
GRAPH = LANES[1]
PLANNER = LANES[2]
WHITEBOARD = LANES[3]
LAB = LANES[4]
PLUGINS = LANES[5]
MIDDLEWARE = LANES[6]

# Second-Mind commit this catalog was imported from.
SOURCE_SHA = "7cc17f3"


class Feature(NamedTuple):
    id: str
    name: str
    sm_source: str
    destination: str
    lane: str
    dest_exists: bool
    notes: str = ""


def _f(
    fid: str,
    name: str,
    sm_source: str,
    destination: str,
    lane: str,
    dest_exists: bool,
    notes: str = "",
) -> Feature:
    return Feature(fid, name, sm_source, destination, lane, dest_exists, notes)


# Destinations that already exist in Agent-Assistants and must be extended,
# not duplicated. Planned paths are documented; other lanes create them.
_EDITOR = "dashboard/src/screens/editor"
_LIBRARY = "dashboard/src/screens/library"
_RESEARCH = "dashboard/src/screens/research"
_REVIEW = "dashboard/src/screens/review"
_SEARCH = "dashboard/src/screens/search"
_MEMORY = "dashboard/src/screens/ca_memory"
_JOURNAL = "dashboard/src/screens/ca_journal"
_SCHEDULE = "dashboard/src/screens/ca_schedule"
_TASKS = "dashboard/src/screens/ca_tasks"
_BOARD = "dashboard/src/screens/ca_board"
_ORCH = "dashboard/src/screens/ca_orchestrate"
_OVERVIEW = "dashboard/src/screens/ca_overview"
_STATS = "dashboard/src/screens/stats"
_WORKBENCH = "dashboard/src/screens/workbench"
_CONTROL = "control/src"
_WORKERS = "control/src/agents/workers"
_ANDROID = "android"
_PLUGINS = "plugins"
_SCHEMAS = "schemas"
_CLIPPER = "extensions/web-clipper"
_WHITEBOARD_SCREEN = "dashboard/src/screens/whiteboard"


FEATURES: tuple[Feature, ...] = (
    # Scaffold (historical Tauri; AA already has the shell)
    _f("SC-01", "Desktop app shell", "frontend/", "dashboard/", MIDDLEWARE, True,
       "Tauri/React shell is gone; extend the Qt dashboard, do not resurrect Vite"),
    _f("SC-02", "CozoDB store and migrations", "frontend/src-tauri/src/db/", f"{_SCHEMAS}/; {_CONTROL} pycozo", GRAPH, True,
       "Official pycozo / cozo-embedded bindings; migrate .cozo scripts"),
    _f("SC-03", "Lint and format tooling", "frontend/; frontend/src-tauri/", "justfile", MIDDLEWARE, True,
       "AA already lints Python and C++; do not add ESLint for a deleted React app"),
    _f("SC-04", "IPC command skeleton", "frontend/src-tauri/src/commands/", f"{_CONTROL}/agents/routes/", MIDDLEWARE, True,
       "HTTP /ca routes, not Tauri invoke"),
    _f("SC-05", "Multi-window / surface strip", "frontend/src-tauri/", "dashboard shell + taskbar", MIDDLEWARE, True,
       "Qt windows; persistent surface strip"),
    # Milestone A slice 1
    _f("A1-01", "Planner schema and readiness rules", "schemas/; frontend/src-tauri/src/planner/", f"{_SCHEMAS}/; {_TASKS}", GRAPH, True,
       "Cozo planner relations; tasks screen consumes them"),
    _f("A1-02", "Planner state history and undo", "schemas/; frontend/src-tauri/src/planner/", f"{_SCHEMAS}/; {_TASKS}", PLANNER, True,
       "Validity key column lives in Cozo; undo UI on ca_tasks"),
    _f("A1-03", "Extended planner schema (sessions, habits)", "schemas/", f"{_SCHEMAS}/", GRAPH, True),
    _f("A1-04", "Task and project commands", "frontend/src-tauri/src/planner/", _TASKS, PLANNER, True),
    _f("A1-05", "Headquarters first screen", "frontend/src/", _OVERVIEW, PLANNER, True,
       "Extend ca-overview / agents home; do not add a parallel HQ screen"),
    _f("A1-06", "Task list, Inbox, project outline", "frontend/src/planner/", _TASKS, PLANNER, True),
    _f("A1-07", "Kanban with blocked/ready", "frontend/src/planner/", _BOARD, PLANNER, True),
    _f("A1-08", "Habit model and logging", "frontend/src-tauri/src/planner/", f"{_SCHEDULE}; {_SCHEMAS}/", PLANNER, True),
    _f("A1-09", "Habit check-in grid", "frontend/src/planner/", _SCHEDULE, PLANNER, True),
    _f("A1-10", "Work timer and time credit", "frontend/src-tauri/src/planner/", _TASKS, PLANNER, True),
    _f("A1-11", "Calendar views, compact month, agenda", "frontend/src/planner/", _SCHEDULE, PLANNER, True,
       "AA schedule is gate-driven agent goals; add personal calendar capability on the same screen"),
    _f("A1-12", "Recurrence engine", "frontend/src-tauri/src/planner/", f"{_CONTROL} recurrence; {_SCHEDULE}", PLANNER, True,
       "Reimplement Rust RRULE subset in Python"),
    _f("A1-13", "ICS import and export", "frontend/src-tauri/src/fs/", f"{_CONTROL}; {_SCHEDULE}", PLANNER, True),
    _f("A1-14", "Tray lifecycle and UI-closed reminders", "frontend/src-tauri/", "dashboard tray / OS notifications", MIDDLEWARE, True),
    _f("A1-15", "Early-start planning inputs", "frontend/src/planner/", _TASKS, PLANNER, True),
    _f("A1-16", "Live Markdown vault and note index", "frontend/src-tauri/src/fs/; schemas/", f"{_EDITOR}; {_SCHEMAS}/", VAULT, True,
       "File is write authority; Cozo indexes"),
    _f("A1-17", "Hybrid vault sync and two-writer merge", "frontend/src-tauri/src/fs/", _EDITOR, VAULT, True),
    _f("A1-18", "Plain Markdown editor + backlinks", "frontend/src/editor/", _EDITOR, VAULT, True,
       "Qt editor, not CodeMirror"),
    _f("A1-19", "Adopt existing Obsidian vault", "frontend/src-tauri/src/fs/", _EDITOR, VAULT, True),
    _f("A1-20", "Command palette, capture, shortcuts", "frontend/src/", _EDITOR, VAULT, True),
    _f("A1-21", "Global hotkey jot into Inbox", "frontend/src-tauri/", "dashboard tray jot", MIDDLEWARE, True),
    _f("A1-22", "Daily journal and shutdown screen", "frontend/src/planner/; frontend/src/editor/", _JOURNAL, PLANNER, True),
    _f("A1-23", "Persistent taskbar of open surfaces", "frontend/src/", "dashboard shell taskbar", MIDDLEWARE, True),
    _f("A1-24", "First-run wizard and settings", "frontend/src/", "dashboard/src/screens/ca_settings", MIDDLEWARE, True),
    _f("A1-25", "Slice-1 quality gate", "docs/moon/acceptance/", "docs/moon/acceptance/", MIDDLEWARE, True,
       "Historical X11 tray evidence imported; Qt tray re-verify is owed"),
    _f("A1-26", "Optional gamification", "frontend/src/planner/", _STATS, PLANNER, True),
    # Slice 2
    _f("A2-01", "Stats dashboard (hours per project/habit)", "frontend/src/planner/", _STATS, PLANNER, True),
    _f("A2-02", "Day board", "frontend/src/planner/", _BOARD, PLANNER, True,
       "Spatial day canvas on ca_board; not a new screen"),
    _f("A2-03", "Rich Markdown editor core", "frontend/src/editor/", _EDITOR, VAULT, True,
       "Capability (GFM, wikilinks, code) not the CodeMirror stack"),
    _f("A2-04", "Rendered inline and display LaTeX", "frontend/src/editor/", _EDITOR, VAULT, True),
    _f("A2-05", "Stable anchors / linkable spans", "frontend/src/editor/; schemas/", f"{_EDITOR}; {_SCHEMAS}/", VAULT, True),
    _f("A2-06", "Editor navigation history and settings", "frontend/src/editor/", _EDITOR, VAULT, True),
    # v1 morning switch
    _f("V1-01", "PDF intake and detached reader", "frontend/src/editor/", _LIBRARY, VAULT, True),
    _f("V1-02", "Experiments, papers, limitations", "schemas/; frontend/src/", f"{_LIBRARY}; {_RESEARCH}; {_SCHEMAS}/", GRAPH, True),
    _f("V1-03", "Dormant experiments / MIGHT_UNBLOCK", "schemas/", f"{_SCHEMAS}/; {_MEMORY}", GRAPH, True),
    _f("V1-04", "Zero-config local embeddings", "frontend/src-tauri/src/ai/", f"{_WORKERS}; {_SCHEMAS}/ HNSW", GRAPH, True,
       "Python worker, not fastembed-rs"),
    _f("V1-05", "Spatial whiteboard", "frontend/src/whiteboard/", _WHITEBOARD_SCREEN, WHITEBOARD, False,
       "No AA screen yet; whiteboard lane adds Qt canvas. tldraw does not come over"),
    _f("V1-06", "Deep Work flow", "frontend/src/planner/", _TASKS, PLANNER, True),
    _f("V1-07", "Planning proposals and assistance", "frontend/src/planner/", _TASKS, PLANNER, True),
    _f("V1-08", "Review queue with FSRS", "frontend/src-tauri/; frontend/src/", _REVIEW, PLANNER, True,
       "Extend review; keep clip-review, add knowledge-recall lanes"),
    _f("V1-09", "Starred cards in the editor", "frontend/src/editor/", _EDITOR, VAULT, True),
    _f("V1-10", "Graph hygiene / Graph Health", "frontend/src-tauri/src/db/", f"{_MEMORY}; {_SEARCH}", GRAPH, True),
    _f("V1-11", "Unstucking nudges", "frontend/src/", _OVERVIEW, PLANNER, True),
    _f("V1-12", "Area dashboards", "frontend/src/", _RESEARCH, LAB, True,
       "Research screen is the area launcher; do not add a parallel dashboard"),
    _f("V1-13", "Agent dispatch and run lifecycle", "frontend/src/; roadmaps/agent_integration.md", _ORCH, PLANNER, True,
       "In-process: this repo is the orchestrator; drop cross-app IPC"),
    _f("V1-14", "Context export and knowledge writeback", "frontend/src-tauri/", f"{_EDITOR}; {_SCHEMAS}/; {_ORCH}", VAULT, True),
    _f("V1-15", "Provider permissions for delegated work", "frontend/src/", "dashboard/src/screens/ca_settings", PLANNER, True),
    _f("V1-16", "Cozo/PDF snapshots and graph export", "frontend/src-tauri/src/fs/", f"{_CONTROL}; {_WORKERS}", MIDDLEWARE, True),
    _f("V1-17", "Trash, undo, note version history", "frontend/src-tauri/; frontend/src/editor/", _EDITOR, VAULT, True),
    _f("V1-18", "Note export and settings round-trip", "frontend/src-tauri/src/fs/", f"{_EDITOR}; {_WORKERS}", MIDDLEWARE, True),
    _f("V1-19", "Plugin sandbox", "plugins/; frontend/src/plugins/", _PLUGINS, PLUGINS, True,
       "AA plugins/ talks to MCP; reuse, do not add Web Workers"),
    _f("V1-20", "Reference plugins and data attachments", "plugins/", _PLUGINS, PLUGINS, True),
    _f("V1-21", "Web clipper", "extensions/web-clipper/", _CLIPPER, PLUGINS, True,
       "Stub README in this PR; clipper lane owns the extension"),
    _f("V1-22", "Android Today, agenda, tasks", "android/ (proposed)", _ANDROID, PLANNER, True,
       "Extend existing companion; monitoring already exists"),
    _f("V1-23", "Android habits, timers, time credit", "android/ (proposed)", _ANDROID, PLANNER, True),
    _f("V1-24", "Android UI-closed notifications", "android/ (proposed)", _ANDROID, MIDDLEWARE, True),
    _f("V1-25", "Own-device desktop/phone sync", "android/; frontend/src-tauri/", "docs/moon/roadmaps/cloud_sync.md; android/", PLANNER, True,
       "Prefer existing cloud_sync transports; P2P is extra"),
    _f("V1-26", "Images, media, Mermaid in notes", "frontend/src/editor/", _EDITOR, VAULT, True),
    _f("V1-28", "Inline edge creation and property panels", "frontend/src/editor/; schemas/", f"{_EDITOR}; {_MEMORY}", GRAPH, True),
    # v1.1
    _f("V11-01", "Connections View", "frontend/src/graph/; frontend/src-tauri/src/ai/", f"{_MEMORY}; {_SEARCH}", GRAPH, True),
    _f("V11-02", "Research Log", "frontend/src/", _RESEARCH, LAB, True),
    _f("V11-03", "Idea Incubator", "frontend/src/; schemas/", f"{_MEMORY}; {_SCHEMAS}/", GRAPH, True),
    # Later
    _f("LT-01", "Clickable graph view", "frontend/src/graph/", _MEMORY, GRAPH, True,
       "ca_memory already draws /ca/memory/graph; extend for vault nodes"),
    _f("LT-02", "Semantic zoom", "frontend/src/graph/", _MEMORY, GRAPH, True,
       "Qt, not Sigma.js"),
    _f("LT-03", "Full research edge ontology", "schemas/", f"{_SCHEMAS}/", GRAPH, True),
    _f("LT-04", "Time-travel query UI", "frontend/src-tauri/src/db/", _MEMORY, GRAPH, True),
    _f("LT-05", "Ollama embeddings and semantic search", "frontend/src-tauri/src/ai/", f"{_WORKERS}; {_SEARCH}", GRAPH, True),
    _f("LT-06", "GraphRAG pipeline", "frontend/src-tauri/src/ai/", _WORKERS, GRAPH, True),
    _f("LT-07", "GNN link prediction", "middleware/src/second_mind/ai/", _WORKERS, MIDDLEWARE, True),
    _f("LT-08", "Translation engine / abstract edges", "frontend/src-tauri/src/ai/", _WORKERS, GRAPH, True),
    _f("LT-09", "LLM planning intelligence", "frontend/src-tauri/src/ai/", _ORCH, PLANNER, True),
    _f("LT-10", "Math-Graphs and SymPy CAS", "middleware/src/second_mind/cas/", _WORKERS, MIDDLEWARE, True),
    _f("LT-11", "Knowledge Compass and Reading Paths", "frontend/src/", f"{_LIBRARY}; {_MEMORY}", GRAPH, True),
    _f("LT-12", "Hypothesis / experiment lineage", "frontend/src/", _RESEARCH, LAB, True,
       "research_insights already has run lineage; extend for #Experiment nodes"),
    _f("LT-13", "In-editor code execution", "frontend/src/editor/; middleware/", _EDITOR, VAULT, True),
    _f("LT-14", "Zotero/BibTeX import and watched folder", "frontend/src/", _LIBRARY, VAULT, True),
    _f("LT-15", "Document Composer", "frontend/src/editor/", _EDITOR, VAULT, True),
    _f("LT-16", "Concept-to-code tracking", "frontend/src-tauri/", f"{_SCHEMAS}/; {_MEMORY}", GRAPH, True),
    _f("LT-17", "Proof of Work summaries", "frontend/src/", _RESEARCH, LAB, True),
    _f("LT-18", "Plugin API extensions", "plugins/", _PLUGINS, PLUGINS, True),
    _f("LT-19", "Performance and polish", "frontend/; frontend/src-tauri/", "dashboard/; control/", MIDDLEWARE, True),
    _f("LT-20", "Android agents follow-up", "android/", _ANDROID, PLANNER, True),
    # Lab
    _f("LAB-01", "Lab surface scaffold", "frontend/src/lab/", _RESEARCH, LAB, True,
       "?surface=lab becomes the existing research screen"),
    _f("LAB-02", "Pinned WSmart-Route contract schemas", "schemas/contracts/", f"{_SCHEMAS}/contracts/", LAB, True),
    _f("LAB-03", "Claim records and promotion rules", "schemas/; docs/moon/research/lab/ADR-001-lab-architecture.md",
       "docs/moon/research/lab/ADR-001-lab-architecture.md; vault #Claim notes", LAB, True),
    _f("LAB-04", "Virtual vault mounts", "frontend/src-tauri/src/fs/", f"{_EDITOR}; {_SCHEMAS}/", LAB, True),
    _f("LAB-05", "Lab schema migration and run-bundle import", "schemas/; frontend/src-tauri/src/lab/",
       f"{_SCHEMAS}/; {_RESEARCH}", LAB, True),
    _f("LAB-06", "LAB1 CLI one-shots", "frontend/src-tauri/", "control/src/agents/cli/", LAB, True),
    _f("LAB-07", "Module-graph editor", "frontend/src/lab/", _WORKBENCH, LAB, True,
       "workbench is the node editor; xyflow does not come over"),
    _f("LAB-08", "Figures bound to run ids", "frontend/src/lab/", _RESEARCH, LAB, True),
    # Middleware / docs extras (not work-package IDs)
    _f("MW-CAS", "SymPy CAS HTTP server", "middleware/src/second_mind/cas/", _WORKERS, MIDDLEWARE, True),
    _f("MW-AI", "GNN training / ONNX export utilities", "middleware/src/second_mind/ai/", _WORKERS, MIDDLEWARE, True),
    _f("MW-API", "Sphinx / mkdocstrings Python API pages", "docs/sphinx/; docs/api/", "docs/sphinx/; docs/api/", MIDDLEWARE, True,
       "Docs lane imported the pages; CAS package is still the middleware lane"),
    _f("DOC-LAB", "Lab research, proposals, ADR-001", "docs/moon/research/lab/", "docs/moon/research/lab/", LAB, True,
       "Imported this PR"),
    _f("DOC-KG", "Knowledge-graph research report",
       "docs/moon/research/Digital Second Mind Knowledge Graph Development.md",
       "docs/moon/research/", GRAPH, True,
       "Imported this PR as Digital Second Mind Knowledge Graph Development.md"),
)


def features() -> tuple[Feature, ...]:
    return FEATURES


def by_lane() -> dict[str, list[Feature]]:
    grouped: dict[str, list[Feature]] = {lane: [] for lane in LANES}
    for feat in FEATURES:
        grouped[feat.lane].append(feat)
    return grouped


def markdown_table() -> str:
    lines = [
        "| ID | Feature | Second-Mind source | Agent-Assistants destination | Lane |",
        "| -- | ------- | ------------------ | ---------------------------- | ---- |",
    ]
    for feat in FEATURES:
        src = feat.sm_source.replace("|", "\\|")
        dest = feat.destination.replace("|", "\\|")
        lines.append(
            f"| `{feat.id}` | {feat.name} | `{src}` | `{dest}` | {feat.lane} |"
        )
    return "\n".join(lines) + "\n"
