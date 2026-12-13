"""Example data-visualization plugin (reference). Superseded by ``data-viz``."""

from __future__ import annotations

SLOT = "experiment-panel:data-viz"
PLACEHOLDER = "<p>Example chart placeholder — wire ECharts here.</p>"


def invoke(host, method: str, params: dict):
    if method in ("onNodeOpen", "render"):
        node = params.get("node") or {}
        tags = node.get("supertags") or []
        if any(str(tag).lstrip("#") == "Experiment" for tag in tags):
            host.call("registerUISlot", {"slot": SLOT, "html": PLACEHOLDER})
            return {"html": PLACEHOLDER, "slot": SLOT}
        host.call("registerUISlot", {"slot": SLOT, "html": ""})
        return {"html": "", "slot": SLOT}
    raise RuntimeError(f"unknown method {method}")
