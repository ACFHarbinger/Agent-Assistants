"""Plugin request and reply lines are size-capped."""

from __future__ import annotations

import socket
import threading

import pytest
from app_link import LinkError, TcpAppLink
from runtime import MAX_PLUGIN_LINE_BYTES, confine_link_args, set_allowed_root


def test_plugin_reply_larger_than_the_cap_is_rejected() -> None:
    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    server.listen(1)
    port = server.getsockname()[1]

    def serve() -> None:
        conn, _ = server.accept()
        with conn:
            conn.recv(65536)
            conn.sendall(b"x" * (MAX_PLUGIN_LINE_BYTES + 8))

    thread = threading.Thread(target=serve, daemon=True)
    thread.start()
    with server:
        with pytest.raises(LinkError, match="exceeds"):
            TcpAppLink(port, "test").request("list_objects", {})
        thread.join(5)


def test_editor_export_path_cannot_escape(tmp_path: Path) -> None:
    root = tmp_path / "ws"
    root.mkdir()
    set_allowed_root(root)
    try:
        with pytest.raises(ValueError, match="escapes"):
            confine_link_args("export_scene", {"path": str(tmp_path / "out.glb")})
        with pytest.raises(ValueError, match="project root"):
            confine_link_args("open_scene", {"path": "res:///etc/passwd"})
    finally:
        set_allowed_root(None)
