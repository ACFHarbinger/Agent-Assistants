"""Read-only provenance join and rerun preview (M-UX-28 / #399 / #405).

The host module joins PNG metadata, the asset register and run records.
This adapter never queues a job and never opens the private catalog.
"""

from __future__ import annotations

import sys
from pathlib import Path

from common.paths import repo_root

from src.shared.errors import JobError
from src.shared.request import Request


def _host():
    root = repo_root()
    if str(root) not in sys.path:
        sys.path.append(str(root))
    try:
        from host.src.provenance import evidence_join
    except ImportError as exc:
        raise JobError("The host provenance join is unavailable.", 503) from exc
    return evidence_join, root


def _image(request: Request) -> tuple[object, Path, Path]:
    module, root = _host()
    image = request.q("image")
    if not image:
        raise JobError("provide an image path")
    path = Path(image)
    if not path.is_absolute():
        path = root / path
    return module, root, path


def join_image(request: Request) -> dict:
    module, root, path = _image(request)
    try:
        view = module.join_image(path, root=root)
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except ValueError as exc:
        raise JobError(str(exc), 400) from exc
    payload = view.to_dict()
    payload["facts"] = module.display_facts(view)
    return payload


def preview_rerun(request: Request) -> dict:
    module, root, path = _image(request)
    try:
        view = module.join_image(path, root=root)
    except FileNotFoundError as exc:
        raise JobError(str(exc), 404) from exc
    except ValueError as exc:
        raise JobError(str(exc), 400) from exc
    preview = module.preview_rerun(view)
    preview["queued"] = False
    return preview
