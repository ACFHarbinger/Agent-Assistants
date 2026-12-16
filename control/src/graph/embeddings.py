"""Deterministic local text embeddings for hybrid graph search (no network, no keys)."""

from __future__ import annotations

import hashlib
import math
import re
import struct
from collections.abc import Sequence

_DEFAULT_DIMS = 64


def tokenize(text: str) -> list[str]:
    return [t for t in re.findall(r"[a-z0-9]+", text.lower()) if len(t) > 2]


def embed_text(text: str, *, dims: int = _DEFAULT_DIMS) -> list[float]:
    """Feature-hashing embedding, L2-normalized. Stable across runs and machines."""
    vec = [0.0] * dims
    for tok in tokenize(text):
        digest = hashlib.sha256(tok.encode()).digest()
        h = int.from_bytes(digest[:8], "big")
        idx = h % dims
        sign = 1.0 if (h >> 8) & 1 else -1.0
        vec[idx] += sign
    norm = math.sqrt(sum(x * x for x in vec)) or 1.0
    return [x / norm for x in vec]


def pack_vector(vec: Sequence[float]) -> bytes:
    return struct.pack(f"{len(vec)}f", *vec)


def unpack_vector(blob: bytes) -> list[float]:
    count = len(blob) // 4
    return list(struct.unpack(f"{count}f", blob))


def cosine(a: Sequence[float], b: Sequence[float]) -> float:
    if len(a) != len(b) or not a:
        return 0.0
    return sum(x * y for x, y in zip(a, b, strict=True))


def node_document(title: str, summary: str, tags: Sequence[str], attrs: dict[str, object]) -> str:
    parts = [title, summary, " ".join(tags), " ".join(map(str, attrs.values()))]
    return " ".join(p for p in parts if p)
