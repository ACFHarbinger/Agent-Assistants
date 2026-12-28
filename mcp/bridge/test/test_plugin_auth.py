"""Plugin TCP requests need the shared token; missing or wrong tokens are refused."""

from __future__ import annotations

import json
import socket
import stat
import threading
from pathlib import Path

import pytest
from app_link import LinkError, TcpAppLink
from plugin_auth import (
    TOKEN_ERROR,
    authorize_request,
    load_or_create_token,
    token_path,
    tokens_match,
)

PLUGINS = Path(__file__).resolve().parents[3] / "plugins"


def _serve_once(handler) -> tuple[socket.socket, int]:
    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    server.listen(1)
    port = server.getsockname()[1]

    def serve() -> None:
        conn, _ = server.accept()
        with conn:
            data = b""
            while not data.endswith(b"\n"):
                chunk = conn.recv(65536)
                if not chunk:
                    break
                data += chunk
            reply = handler(data)
            conn.sendall(reply)

    threading.Thread(target=serve, daemon=True).start()
    return server, port


def test_token_file_is_created_mode_0600(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    token = load_or_create_token()
    path = token_path()
    assert path.is_file()
    assert stat.S_IMODE(path.stat().st_mode) == 0o600
    assert tokens_match(token, path.read_text(encoding="utf-8").strip())
    assert load_or_create_token() == token


def test_missing_or_wrong_token_is_refused(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    expected = load_or_create_token()
    assert authorize_request({"op": "ping", "args": {}}) == TOKEN_ERROR
    assert authorize_request({"op": "ping", "args": {}, "token": "0" * 64}) == TOKEN_ERROR
    assert authorize_request({"op": "ping", "args": {}, "token": expected}) is None


def test_tcp_link_sends_the_token_and_never_puts_it_in_errors(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    seen: list[dict] = []

    def handler(data: bytes) -> bytes:
        seen.append(json.loads(data.decode("utf-8")))
        return b'{"ok":true,"result":"pong"}\n'

    server, port = _serve_once(handler)
    with server:
        assert TcpAppLink(port, "test").request("ping", {}) == "pong"
    token = load_or_create_token()
    assert seen[0]["token"] == token
    assert seen[0]["op"] == "ping"

    def refuse(_data: bytes) -> bytes:
        return b'{"ok":false,"error":"plugin token missing or wrong"}\n'

    server, port = _serve_once(refuse)
    with server, pytest.raises(LinkError, match="plugin token missing or wrong") as caught:
        TcpAppLink(port, "test").request("ping", {})
    assert token not in str(caught.value)


def _load_plugin(rel: str, name: str):
    import importlib.util

    path = PLUGINS / rel
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


def _plugin_handle(module, server_factory):
    server = server_factory()
    missing = server._handle(b'{"op":"ping","args":{}}\n')
    wrong = server._handle(b'{"op":"ping","args":{},"token":"' + b"ab" * 32 + b'"}\n')
    return missing, wrong


@pytest.mark.parametrize(
    "rel, name, factory",
    [
        ("blender/coding_assistants_bridge.py", "ca_blender_bridge", lambda m: m._BridgeServer(0)),
        ("krita/coding_assistants_bridge.py", "ca_krita_bridge", lambda m: m._BridgeServer(0)),
        ("unreal/init_unreal.py", "ca_unreal_bridge", lambda m: m._BridgeServer(0)),
        (
            "ableton/__init__.py",
            "ca_ableton_bridge",
            lambda m: m._BridgeServer(0, __import__("queue").Queue()),
        ),
    ],
)
def test_python_plugins_refuse_missing_or_wrong_token(
    rel: str, name: str, factory, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    load_or_create_token()
    module = _load_plugin(rel, name)
    missing, wrong = _plugin_handle(module, lambda: factory(module))
    assert missing == {"ok": False, "error": TOKEN_ERROR}
    assert wrong == {"ok": False, "error": TOKEN_ERROR}
    token = load_or_create_token()
    assert token not in json.dumps(missing)
    assert token not in json.dumps(wrong)


def test_python_plugin_tcp_refuses_missing_token(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("CA_HOME", str(tmp_path / "ca"))
    module = _load_plugin("blender/coding_assistants_bridge.py", "ca_blender_bridge_tcp")
    server = module._BridgeServer(0)
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    # Bind the plugin on a spare port by starting its thread after swapping the port.
    server.port = 0
    # _BridgeServer binds self.port; use an ephemeral port via a short-lived socket.
    probe = socket.socket()
    probe.bind(("127.0.0.1", 0))
    server.port = probe.getsockname()[1]
    probe.close()
    sock.close()
    server.start()
    try:
        for _ in range(50):
            try:
                conn = socket.create_connection(("127.0.0.1", server.port), timeout=0.2)
                break
            except OSError:
                threading.Event().wait(0.05)
        else:
            raise AssertionError("plugin did not listen")
        with conn:
            conn.sendall(b'{"op":"get_scene_summary","args":{}}\n')
            buf = b""
            while b"\n" not in buf:
                chunk = conn.recv(4096)
                if not chunk:
                    break
                buf += chunk
        reply = json.loads(buf.partition(b"\n")[0])
        assert reply["ok"] is False
        assert reply["error"] == TOKEN_ERROR
        token = load_or_create_token()
        assert token not in json.dumps(reply)
    finally:
        server.stop()
