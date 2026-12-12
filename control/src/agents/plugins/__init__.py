"""Second-Mind plugin sandbox, ported to the control service.

Discovery, grants, a permissioned host, and the three reference plugins
(``paper-importer``, ``data-viz``, ``example-data-viz``). Knowledge writes go
through ``knowledge.KnowledgeStore`` (file-backed stub until Cozo is wired).
"""

from __future__ import annotations

from src.agents.plugins.grants import list_plugins, set_grants
from src.agents.plugins.loader import invoke_plugin
from src.agents.plugins.manifest import plugins_root

__all__ = ["invoke_plugin", "list_plugins", "plugins_root", "set_grants"]
