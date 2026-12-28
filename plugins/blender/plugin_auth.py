"""Shared token for editor-plugin TCP requests.

Loopback bind is not authentication: any local client that can reach the
plugin port could otherwise call gated tools. The plugin and the MCP client
share ``<CA_HOME>/plugin.token`` (mode 0600). The token is never logged.

This copy lives next to the plugins so a folder install can import it.
Single-file plugins embed the same helpers when this file is not beside them.
"""

from __future__ import annotations

import os
import uuid
from pathlib import Path

TOKEN_FILE = "plugin.token"
TOKEN_ERROR = "plugin token missing or wrong"
TOKEN_UNAVAILABLE = "plugin token unavailable"


def ca_home() -> Path:
    """``CA_HOME``, else ``$ROGUE_PLAY_DATA/ca``, else ``~/RoguePlay-Data/ca``."""
    ca_home_env = os.environ.get("CA_HOME", "").strip()
    if ca_home_env:
        return Path(ca_home_env)
    raw = os.environ.get("ROGUE_PLAY_DATA", "").strip()
    rp_root = Path(raw).expanduser() if raw else Path.home() / "RoguePlay-Data"
    return rp_root / "ca"


def token_path(directory: Path | None = None) -> Path:
    return (directory if directory is not None else ca_home()) / TOKEN_FILE


def is_token(token: str) -> bool:
    return len(token) >= 32 and all(c in "0123456789abcdefABCDEF" for c in token)


def tokens_match(presented: str, expected: str) -> bool:
    left = presented.encode("utf-8")
    right = expected.encode("utf-8")
    if len(left) != len(right):
        return False
    diff = 0
    for a, b in zip(left, right):
        diff |= a ^ b
    return diff == 0


def write_token(path: Path, token: str) -> None:
    fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    os.fchmod(fd, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as stream:
        stream.write(token)
        stream.flush()
        os.fsync(stream.fileno())


def load_or_create_token(directory: Path | None = None) -> str:
    path = token_path(directory)
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file():
        existing = path.read_text(encoding="utf-8").strip()
        if is_token(existing):
            try:
                os.chmod(path, 0o600)
            except OSError:
                pass
            return existing
    token = uuid.uuid4().hex + uuid.uuid4().hex
    try:
        fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        existing = path.read_text(encoding="utf-8").strip()
        if is_token(existing):
            try:
                os.chmod(path, 0o600)
            except OSError:
                pass
            return existing
        write_token(path, token)
        return token
    os.fchmod(fd, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as stream:
        stream.write(token)
        stream.flush()
        os.fsync(stream.fileno())
    return token


def request_token_ok(message: object, expected: str | None = None) -> bool:
    """True when ``message`` is a dict whose ``token`` matches the shared secret."""
    if not isinstance(message, dict):
        return False
    presented = message.get("token")
    if not isinstance(presented, str) or not presented:
        return False
    try:
        secret = expected if expected is not None else load_or_create_token()
    except OSError:
        return False
    return tokens_match(presented, secret)


def authorize_request(message: object) -> str | None:
    """Return an error string when the request must be refused, else ``None``."""
    try:
        expected = load_or_create_token()
    except OSError:
        return TOKEN_UNAVAILABLE
    if request_token_ok(message, expected):
        return None
    return TOKEN_ERROR
