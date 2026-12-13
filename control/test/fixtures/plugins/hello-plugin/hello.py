"""Fixture plugin used by loader tests."""


def invoke(host, method, params):
    if method == "ping":
        return {"ok": True, "query": params.get("q")}
    if method == "echo-node":
        return host.call("getNode", {"id": params["id"]})
    raise RuntimeError(f"unknown method {method}")
