"""Clipper bearer token, stored under ``<CA_HOME>/clipper.token`` mode 0600."""

from __future__ import annotations

import os
import uuid
from pathlib import Path

from src.agents.paths import data_root

TOKEN_FILE = "clipper.token"


def token_path() -> Path:
    return data_root() / TOKEN_FILE


def is_token(token: str) -> bool:
    return len(token) >= 32 and all(c in "0123456789abcdefABCDEF" for c in token)


def load_or_create_token(directory: Path | None = None) -> str:
    path = (directory if directory is not None else data_root()) / TOKEN_FILE
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.is_file():
        existing = path.read_text(encoding="utf-8").strip()
        if is_token(existing):
            return existing
    token = uuid.uuid4().hex + uuid.uuid4().hex
    write_token(path, token)
    return token


def write_token(path: Path, token: str) -> None:
    fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    os.fchmod(fd, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as stream:
        stream.write(token)
        stream.flush()
        os.fsync(stream.fileno())


def tokens_match(presented: str, expected: str) -> bool:
    left = presented.encode("utf-8")
    right = expected.encode("utf-8")
    if len(left) != len(right):
        return False
    diff = 0
    for a, b in zip(left, right):
        diff |= a ^ b
    return diff == 0
