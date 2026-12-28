#!/usr/bin/env python3
"""MCP server for Blender: the live-link tools plus Rogue Play's headless tools.

The live-link tools reach Blender through the add-on in ``plugins/blender/``. The add-on
opens a localhost line-JSON TCP server (default port 9765); this server is
its client, as in the Rust bridge, and never starts Blender for them. Not run against
a live Blender instance. Rogue Play's tools (inspection, GLB export, previews, scripts and
starter scenes) run a headless Blender inside this process and never use the add-on.

    uv run --directory mcp/blender python src/server.py [--port N] [--allow-run-python] [--workspace DIR]
"""

from __future__ import annotations

import sys
from pathlib import Path

_SRC_DIR = Path(__file__).resolve().parent
_BRIDGE_SRC = _SRC_DIR.parents[1] / "bridge" / "src"
for _p in (_SRC_DIR, _BRIDGE_SRC):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

from link_provider import Gate, build_link_server
from bridge_server import BridgeServer
from runtime import allowed_root, apply_workspace_root

from constants import (
    APP_LABEL,
    DEFAULT_PORT,
    GATE_FLAG,
    MEMORY_TOOL,
    SERVER_NAME,
    SERVER_VERSION,
)
from local_tools import project_tools
from tools import RUN_PYTHON, RUN_PYTHON_DISABLED, TOOLS

GATE = Gate(schema=RUN_PYTHON, flag=GATE_FLAG, disabled=RUN_PYTHON_DISABLED)


def build(argv: list[str]) -> BridgeServer:
    """The server for these command-line arguments."""
    from operations import set_allow_caller_scripts

    set_allow_caller_scripts(GATE_FLAG in argv)
    return build_link_server(
        argv,
        tool=MEMORY_TOOL,
        server_name=SERVER_NAME,
        version=SERVER_VERSION,
        tools=TOOLS,
        gate=GATE,
        default_port=DEFAULT_PORT,
        app_label=APP_LABEL,
        local_tools=project_tools(),
    )


if __name__ == "__main__":
    server = build(sys.argv[1:])
    if allowed_root() is None:
        apply_workspace_root(None, default_cwd=True)
    server.run(transport="stdio")
