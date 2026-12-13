"""Local web clipper: HTML → ``#WebClip`` note, filed through the control service."""

from __future__ import annotations

from src.agents.clipper.extract import ClipRequest, preview_clip
from src.agents.clipper.file import file_clip
from src.agents.clipper.token import load_or_create_token

__all__ = ["ClipRequest", "file_clip", "load_or_create_token", "preview_clip"]
