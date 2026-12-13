"""Plugin sandbox routes, ``/ca/plugins``.

| Route | Role |
| --- | --- |
| ``GET /ca/plugins`` | OVERSEER |
| ``GET /ca/plugins/dir`` | OVERSEER |
| ``PUT /ca/plugins/{plugin}/grants`` ``{permissions}`` | OVERSEER |
| ``POST /ca/plugins/{plugin}/invoke`` ``{method, params?}`` | OVERSEER |
| ``POST /ca/plugins/{plugin}/import-paper`` ``{query}`` | OVERSEER |

A plugin with no grants does not run. ``import-paper`` is the paper-importer
convenience: it still goes through the plugin's ``invoke``.
"""

from __future__ import annotations

from src.agents import events
from src.agents.plugins import grants as grant_store
from src.agents.plugins.loader import invoke_plugin
from src.agents.plugins.manifest import plugins_root
from src.agents.routes import OVERSEER, Route
from src.agents.routes import _body as b
from src.shared.errors import JobError
from src.shared.request import Request

PLUGINS_CHANGED = "hub:plugins-changed"
PARAMS = {"plugin": r"[a-z0-9][a-z0-9_-]{0,63}"}


def list_plugins(_request: Request) -> list[dict]:
    return grant_store.list_plugins()


def plugins_dir(_request: Request) -> dict:
    return {"path": str(plugins_root())}


def set_grants(request: Request) -> dict:
    name = request.args[0]
    data = b.body(request)
    permissions = data.get("permissions")
    if not isinstance(permissions, list) or any(not isinstance(p, str) for p in permissions):
        raise JobError("permissions must be a list of strings")
    granted = grant_store.set_grants(name, permissions)
    events.publish(PLUGINS_CHANGED, {"name": name, "granted": granted})
    return {"name": name, "granted": granted}


def invoke(request: Request) -> object:
    name = request.args[0]
    data = b.body(request)
    method = b.text(data, "method")
    params = data.get("params")
    if params is None:
        params = {}
    if not isinstance(params, dict):
        raise JobError("params must be an object")
    return invoke_plugin(name, method, params)


def import_paper(request: Request) -> object:
    name = request.args[0]
    data = b.body(request)
    query = b.text(data, "query")
    return invoke_plugin(name, "importPaper", {"query": query})


ROUTES = (
    Route("GET", "/ca/plugins", OVERSEER, list_plugins),
    Route("GET", "/ca/plugins/dir", OVERSEER, plugins_dir),
    Route("PUT", "/ca/plugins/{plugin}/grants", OVERSEER, set_grants),
    Route("POST", "/ca/plugins/{plugin}/invoke", OVERSEER, invoke),
    Route("POST", "/ca/plugins/{plugin}/import-paper", OVERSEER, import_paper),
)
