"""Request-gate helpers so the Manifest V3 extension can POST clips.

The control server refuses cross-site writes. The clipper extension is not a
web page: it sends ``Origin: chrome-extension://…`` or ``moz-extension://…``.
Only ``POST /ca/clipper/clip`` accepts those origins; every other route stays
closed.
"""

from __future__ import annotations

CLIP_PATH = "/ca/clipper/clip"


def is_extension_origin(origin: str) -> bool:
    lower = origin.strip().lower()
    return lower.startswith("chrome-extension://") or lower.startswith("moz-extension://")


def clipper_extension_write(path: str, headers) -> bool:
    if path != CLIP_PATH:
        return False
    origin = headers.get("Origin", "")
    return is_extension_origin(origin)


def clipper_cors_origin(path: str, origin: str) -> bool:
    return path == CLIP_PATH and is_extension_origin(origin)
