"""Plugin permission vocabulary, ported from Second-Mind ``plugins.rs`` / ``permissions.ts``.

A plugin may only ask for these names. Slot permissions are ``ui_slot:<slot>``.
"""

from __future__ import annotations

PERM_READ_NODES = "read_nodes"
PERM_WRITE_EDGES = "write_edges"
PERM_QUERY_DATALOG = "query_datalog"
PERM_READ_DATA_FILES = "read_data_files"
PERM_CREATE_PAPER_NOTES = "create_paper_notes"
PERM_FETCH_METADATA = "fetch_metadata"
PERM_UI_SLOT_PREFIX = "ui_slot:"

PERMISSIONS = (
    PERM_READ_NODES,
    PERM_WRITE_EDGES,
    PERM_QUERY_DATALOG,
    PERM_READ_DATA_FILES,
    PERM_CREATE_PAPER_NOTES,
    PERM_FETCH_METADATA,
)

UI_SLOTS = (
    "editor:toolbar-right",
    "editor:below-content",
    "sidebar:bottom",
    "graph:overlay",
    "experiment-panel:data-viz",
    "area:dashboard",
)

PLUGIN_EDGE_TYPES = ("related", "MIGHT_UNBLOCK")

PLUGIN_METHODS = (
    "getNode",
    "searchNodes",
    "createEdge",
    "queryDatalog",
    "registerUISlot",
    "onNodeOpen",
    "onGraphChange",
    "readDataFile",
    "createPaperNote",
    "fetchMetadata",
    "onSlotMessage",
)

METADATA_HOSTS = ("doi.org", "api.crossref.org", "export.arxiv.org")

MAX_SLOT_HTML = 256 * 1024
MAX_PAPER_FIELD_CHARS = 20_000


def is_known_permission(permission: str) -> bool:
    if permission.startswith(PERM_UI_SLOT_PREFIX):
        return permission[len(PERM_UI_SLOT_PREFIX) :] in UI_SLOTS
    return permission in PERMISSIONS


def is_ui_slot(value: object) -> bool:
    return isinstance(value, str) and value in UI_SLOTS


def required_permission(method: str, params: dict) -> str:
    """The grant ``method`` needs. Raises ``ValueError`` when the slot is unknown."""
    if method in ("getNode", "searchNodes", "onNodeOpen", "onGraphChange"):
        return PERM_READ_NODES
    if method == "createEdge":
        return PERM_WRITE_EDGES
    if method == "queryDatalog":
        return PERM_QUERY_DATALOG
    if method == "readDataFile":
        return PERM_READ_DATA_FILES
    if method == "createPaperNote":
        return PERM_CREATE_PAPER_NOTES
    if method == "fetchMetadata":
        return PERM_FETCH_METADATA
    if method in ("registerUISlot", "onSlotMessage"):
        slot = params.get("slot")
        if not is_ui_slot(slot):
            raise ValueError(f"unknown UI slot {slot!r}")
        return f"{PERM_UI_SLOT_PREFIX}{slot}"
    raise ValueError(f"unknown method {method!r}")


def describe_permission(permission: str) -> str:
    if permission.startswith(PERM_UI_SLOT_PREFIX):
        return f"Show its own content in the {permission[len(PERM_UI_SLOT_PREFIX):]} slot"
    return {
        PERM_READ_NODES: "Read notes, search them, and hear when a note opens or the graph changes",
        PERM_WRITE_EDGES: "Add related or might-unblock links between notes (writes note frontmatter)",
        PERM_QUERY_DATALOG: "Run read-only Datalog queries over the whole database",
        PERM_READ_DATA_FILES: "Read the CSV and JSON data files attached to experiment notes",
        PERM_CREATE_PAPER_NOTES: "Create new #Paper notes in your vault",
        PERM_FETCH_METADATA: (
            f"Have the app fetch paper metadata from {', '.join(METADATA_HOSTS)} (network)"
        ),
    }.get(permission, "Unknown permission")
