"""Knowledge-worker embeddings: hashed-word FakeEmbedder, or local MiniLM on opt-in.

Default and tests use FakeEmbedder (``fake-hashed-words``, 384-d). MiniLM runs
only when ``CA_KNOWLEDGE_EMBEDDER=minilm`` and the local model files load.
Discovery matches the memory worker: an explicit dir, else
``CA_MEMORY_MODEL_DIR``, else ``<CA_HOME>/models/fastembed``, else
``~/.coding-assistants/models/fastembed``. Missing files fall back to
FakeEmbedder. Weights are never downloaded. CPU only (the memory MiniLM
session uses ``CPUExecutionProvider``).
"""

from __future__ import annotations

import os
import threading
from pathlib import Path

from src.knowledge.embeddings import (
    FAKE_MODEL_ID,
    KNOWLEDGE_EMBEDDER_ENV,
    KNOWLEDGE_MODEL_DIR_ENV,
    MINILM_MODEL_ID,
    fake_vector,
)

FASTEMBED_REPO_DIR = "models--Qdrant--all-MiniLM-L6-v2-onnx"
REQUIRED_FILES = ("model.onnx", "tokenizer.json", "tokenizer_config.json")

_CACHE: dict[str, object] = {}
_CACHE_LOCK = threading.Lock()
_FAKE: FakeEmbedder | None = None


class FakeEmbedder:
    """Hashed-word stand-in used by default and by tests."""

    model_id = FAKE_MODEL_ID

    def embed(self, text: str) -> list[float]:
        return fake_vector(text)


class MiniLMEmbedder:
    """Wrap the memory worker's local MiniLM session."""

    model_id = MINILM_MODEL_ID

    def __init__(self, inner: object) -> None:
        self._inner = inner

    def embed(self, text: str) -> list[float]:
        return self._inner.embed(text)  # type: ignore[no-any-return]


def reset_cache() -> None:
    """Drop a loaded MiniLM session (tests that change the environment)."""
    with _CACHE_LOCK:
        _CACHE.clear()


def requested_minilm() -> bool:
    """True when the explicit MiniLM opt-in env flag is set."""
    return os.environ.get(KNOWLEDGE_EMBEDDER_ENV, "").strip().lower() == "minilm"


def snapshot_dir(model_dir: Path) -> Path | None:
    """The directory holding ``model.onnx``: the dir itself, or the fastembed cache snapshot.

    Same layout as ``src.agents.workers.memory.embedder._snapshot_dir``.
    """
    if all((model_dir / name).is_file() for name in REQUIRED_FILES):
        return model_dir
    repo = model_dir / FASTEMBED_REPO_DIR
    snapshots = repo / "snapshots"
    ref = repo / "refs" / "main"
    candidates: list[Path] = []
    if ref.is_file():
        candidates.append(snapshots / ref.read_text(encoding="utf-8").strip())
    if snapshots.is_dir():
        candidates.extend(sorted(p for p in snapshots.iterdir() if p.is_dir()))
    for candidate in candidates:
        if all((candidate / name).is_file() for name in REQUIRED_FILES):
            return candidate
    return None


def discover_model_dir() -> Path | None:
    """Find local MiniLM files the same way the memory worker does. Never downloads."""
    explicit = os.environ.get(KNOWLEDGE_MODEL_DIR_ENV, "").strip()
    if explicit:
        found = Path(explicit)
        return found if snapshot_dir(found) is not None else None
    memory = os.environ.get("CA_MEMORY_MODEL_DIR", "").strip()
    if memory:
        found = Path(memory)
        return found if snapshot_dir(found) is not None else None
    from src.agents import paths

    candidates = [
        paths.data_root() / "models" / "fastembed",
        Path.home() / ".coding-assistants" / "models" / "fastembed",
    ]
    for candidate in candidates:
        if snapshot_dir(candidate) is not None:
            return candidate
    return None


def _load_minilm(model_dir: Path) -> MiniLMEmbedder | None:
    key = str(model_dir)
    with _CACHE_LOCK:
        cached = _CACHE.get(key)
        if cached is not None:
            return cached  # type: ignore[return-value]
    try:
        from src.agents.workers.memory.embedder import MiniLM

        loaded = MiniLMEmbedder(MiniLM(model_dir))
    except Exception:  # noqa: BLE001 — missing runtime or files: keep FakeEmbedder
        return None
    with _CACHE_LOCK:
        _CACHE[key] = loaded
        return loaded


def current_embedder() -> FakeEmbedder | MiniLMEmbedder:
    """FakeEmbedder unless MiniLM is opted in and the local model loads."""
    global _FAKE
    if _FAKE is None:
        _FAKE = FakeEmbedder()
    if not requested_minilm():
        return _FAKE
    model_dir = discover_model_dir()
    if model_dir is None:
        return _FAKE
    loaded = _load_minilm(model_dir)
    return loaded if loaded is not None else _FAKE


def current_model_id() -> str:
    return current_embedder().model_id
