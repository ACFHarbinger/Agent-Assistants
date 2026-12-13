"""ONNX export placeholder. Port of Second-Mind ``second_mind.ai.export``."""

from __future__ import annotations

from pathlib import Path

from src.agents.store.errors import invalid
from src.agents.store.journal import io_error

PLACEHOLDER = "# ONNX model placeholder — train via second_mind.ai.train\n"


def export_placeholder_onnx(output_path: Path) -> Path:
    """Create a placeholder marker file until a trained model is available."""
    try:
        output_path.parent.mkdir(parents=True, exist_ok=True)
        output_path.write_text(PLACEHOLDER)
    except OSError as exc:
        raise io_error(exc) from exc
    if not output_path.is_file():
        raise invalid("onnx placeholder was not written")
    return output_path
