"""Permissioned host API a loaded plugin calls. Every method checks grants first."""

from __future__ import annotations

from src.agents.plugins import grants as grant_store
from src.agents.plugins import knowledge as knowledge_mod
from src.agents.plugins import metadata as metadata_mod
from src.agents.plugins.datalog import check_read_only_datalog
from src.agents.plugins.paper import parse_draft
from src.agents.plugins.permissions import (
    MAX_SLOT_HTML,
    PERM_CREATE_PAPER_NOTES,
    PERM_FETCH_METADATA,
    PERM_QUERY_DATALOG,
    PERM_READ_DATA_FILES,
    PERM_READ_NODES,
    PERM_UI_SLOT_PREFIX,
    PERM_WRITE_EDGES,
    PLUGIN_EDGE_TYPES,
    required_permission,
)
from src.shared.errors import JobError


class PluginHost:
    def __init__(
        self,
        name: str,
        granted: list[str],
        *,
        user_root=None,
        bundled=None,
        store=None,
        transport=None,
    ) -> None:
        self.name = name
        self.granted = set(granted)
        self.user_root = user_root
        self.bundled = bundled
        self.store = store if store is not None else knowledge_mod.current_store()
        self.transport = transport
        self.slots: dict[str, str] = {}
        self.events: set[str] = set()
        self.slot_messages: set[str] = set()

    def _require(self, permission: str) -> None:
        if permission not in self.granted:
            raise JobError(f"plugin `{self.name}` has not been granted `{permission}`")
        grant_store.require_grant(self.name, permission, self.user_root, self.bundled)

    def call(self, method: str, params: dict | None = None) -> object:
        params = params or {}
        try:
            needed = required_permission(method, params)
        except ValueError as exc:
            raise JobError(str(exc)) from exc
        self._require(needed)
        handler = getattr(self, f"_do_{method}", None)
        if handler is None:
            raise JobError(f"unknown method {method!r}")
        return handler(params)

    def _do_getNode(self, params: dict) -> dict:
        note_id = _text(params, "id")
        return self.store.get_node(note_id)

    def _do_searchNodes(self, params: dict) -> list:
        return self.store.search_nodes(_text(params, "query"))

    def _do_createEdge(self, params: dict) -> dict:
        edge_type = _text(params, "type")
        if edge_type not in PLUGIN_EDGE_TYPES:
            raise JobError(f"edge type must be one of {', '.join(PLUGIN_EDGE_TYPES)}")
        return self.store.create_edge(
            _text(params, "from"), _text(params, "to"), edge_type
        )

    def _do_queryDatalog(self, params: dict) -> dict:
        script = _text(params, "script")
        extra = params.get("params")
        if extra is not None and not isinstance(extra, dict):
            raise JobError("params must be an object")
        check_read_only_datalog(script)
        return self.store.query_datalog(script, extra or {})

    def _do_registerUISlot(self, params: dict) -> None:
        html = params.get("html") if isinstance(params.get("html"), str) else ""
        if len(html) > MAX_SLOT_HTML:
            raise JobError(f"slot HTML is larger than {MAX_SLOT_HTML} characters")
        self.slots[str(params.get("slot"))] = html
        return None

    def _do_onNodeOpen(self, params: dict) -> None:
        del params
        self.events.add("node_open")
        return None

    def _do_onGraphChange(self, params: dict) -> None:
        del params
        self.events.add("graph_change")
        return None

    def _do_onSlotMessage(self, params: dict) -> None:
        self.slot_messages.add(str(params.get("slot")))
        return None

    def _do_readDataFile(self, params: dict) -> str:
        return self.store.read_data_file(_text(params, "note"), _text(params, "stored"))

    def _do_createPaperNote(self, params: dict) -> dict:
        draft = parse_draft(params.get("draft", params))
        note = self.store.create_paper_note(draft)
        return {"id": note["id"], "title": note["title"], "path": note["path"]}

    def _do_fetchMetadata(self, params: dict) -> dict:
        fetched = metadata_mod.fetch(_text(params, "url"), self.transport)
        return fetched.to_json()

    def has(self, permission: str) -> bool:
        return permission in self.granted

    def slot_permission(self, slot: str) -> str:
        return f"{PERM_UI_SLOT_PREFIX}{slot}"


def _text(params: dict, key: str) -> str:
    value = params.get(key)
    if not isinstance(value, str) or not value:
        raise JobError(f"{key} must be a non-empty string")
    return value


# Re-export permission constants the host used to name in errors.
__all__ = [
    "PluginHost",
    "PERM_CREATE_PAPER_NOTES",
    "PERM_FETCH_METADATA",
    "PERM_QUERY_DATALOG",
    "PERM_READ_DATA_FILES",
    "PERM_READ_NODES",
    "PERM_WRITE_EDGES",
]
