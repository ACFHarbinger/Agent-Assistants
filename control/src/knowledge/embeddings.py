"""Local 384-d embeddings for the knowledge store (stdlib).

Second-Mind's production engine is ``bge-small-en-v1.5`` (ONNX). Tests and the
default worker use the hashed-word stand-in from
``frontend/src-tauri/src/embeddings/mod.rs`` (``FakeEmbedder``). MiniLM from
the memory worker is an optional upgrade when a model dir is configured.

Control stays standard-library only. ONNX MiniLM runs in the knowledge worker
(``src.agents.workers.knowledge.embedder``), never here.

Opt in with ``CA_KNOWLEDGE_EMBEDDER=minilm``. Model files are discovered the
same way as the memory worker: ``CA_KNOWLEDGE_MODEL_DIR`` or
``CA_MEMORY_MODEL_DIR``, else ``<CA_HOME>/models/fastembed``, else the Rust
cache ``~/.coding-assistants/models/fastembed``. Missing files fall back to
FakeEmbedder. Weights are never downloaded. CPU only.

Stored rows keep a model id (``fake-hashed-words`` or ``all-MiniLM-L6-v2``).
A MiniLM query against FakeEmbedder rows, or the reverse, is refused until
``reindex``.
"""

from __future__ import annotations

import math
import re

DIM = 384
FAKE_MODEL_ID = "fake-hashed-words"
MINILM_MODEL_ID = "all-MiniLM-L6-v2"
KNOWLEDGE_EMBEDDER_ENV = "CA_KNOWLEDGE_EMBEDDER"
KNOWLEDGE_MODEL_DIR_ENV = "CA_KNOWLEDGE_MODEL_DIR"
UNBLOCK_SIMILARITY = 0.72
NEIGHBOUR_SIMILARITY = 0.75
DUPLICATE_SIMILARITY = 0.93

_WORD = re.compile(r"[0-9A-Za-z]+")


def normalize(vector: list[float]) -> list[float]:
    """Scale to unit length; a zero vector stays zero."""
    norm = math.sqrt(sum(x * x for x in vector))
    if norm <= 0.0:
        return list(vector)
    return [x / norm for x in vector]


def cosine(a: list[float], b: list[float]) -> float:
    """Cosine similarity; 0 when either vector is zero."""
    if len(a) != len(b):
        return 0.0
    dot = sum(x * y for x, y in zip(a, b))
    na = math.sqrt(sum(x * x for x in a))
    nb = math.sqrt(sum(y * y for y in b))
    if na == 0.0 or nb == 0.0:
        return 0.0
    return dot / (na * nb)


def fake_vector(text: str) -> list[float]:
    """Deterministic 384-d unit vector: each alphanumeric word hashes into a bucket."""
    out = [0.0] * DIM
    for word in _WORD.findall(text):
        digest = 0xCBF29CE484222325
        for byte in word.lower().encode("utf-8"):
            digest ^= byte
            digest = (digest * 0x0100000001B3) & 0xFFFFFFFFFFFFFFFF
        out[digest % DIM] += 1.0
    return normalize(out)


def is_heading(line: str) -> bool:
    stripped = line.lstrip()
    hashes = 0
    for ch in stripped:
        if ch != "#":
            break
        hashes += 1
    if hashes < 1 or hashes > 6:
        return False
    rest = stripped[hashes:]
    return not rest or rest[0].isspace()


def block_text(text: str) -> str:
    """Drop ``^slug`` block ids and a structural ``#Limitation`` tag."""
    words = []
    for word in text.split():
        if word.lower() == "#limitation":
            continue
        if len(word) > 1 and word.startswith("^"):
            continue
        words.append(word)
    return " ".join(words)


def note_text(title: str, body: str) -> str:
    """Title plus body without heading lines (Second-Mind ``embeddings::index::note_text``)."""
    lines = [block_text(line) for line in body.splitlines() if not is_heading(line)]
    lines = [line for line in lines if line]
    return f"{title}\n\n" + "\n".join(lines)


def has_words(text: str) -> bool:
    return any(ch.isalnum() for ch in text)
