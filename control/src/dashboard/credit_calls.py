"""Control routes for the shared credit call.

The app's Ops screen uses these two JSON routes. A call is a dry plan unless the body
sets ``live`` true. The client, its ledger and its keys are the host repository's
(``generation/``), imported when a route is called.
"""

from __future__ import annotations

import sys
from pathlib import Path

from common.paths import repo_root

from src.shared.errors import JobError
from src.shared.request import Request


def _root() -> Path:
    root = repo_root()
    if not (root / "generation").is_dir():
        raise JobError("credit calls need the host repository's generation/, which is not there",
                       503)
    if str(root) not in sys.path:
        sys.path.append(str(root))
    return root


def balance(_request: Request) -> dict:
    root = _root()
    from generation.src.api.io_ledger import balance as read_balance
    from generation.src.api.io_ledger import ledger_path

    return read_balance(ledger_path(), root=root)


def critique(request: Request) -> dict:
    root = _root()
    from generation.src.api.client import CreditError
    from generation.src.api.client import critique as run
    from generation.src.api.io_ledger import CreditStop, KeyMissing, ledger_path

    body = request.body
    live = body.get("live", False)
    if type(live) is not bool:
        raise JobError("live must be a JSON boolean")
    image = body.get("image")
    brief = body.get("brief")
    if not isinstance(image, str) or not image or not isinstance(brief, str):
        raise JobError("provide an image path and a short visual brief")
    try:
        return run(
            Path(image),
            brief,
            root=root,
            ledger=ledger_path(),
            provider=str(body.get("provider") or "anthropic"),
            model=body.get("model") or None,
            max_tokens=body.get("max_tokens", 800),
            effort=body.get("effort") or None,
            live=live,
        )
    except (CreditError, CreditStop, KeyMissing, ValueError) as exc:
        # ReferenceRefused is a ValueError from generation's image check.
        # Match the class name so control/src does not import pipeline.
        if type(exc).__name__ == "ReferenceRefused":
            raise JobError("image requires a registered T0 or T1 reference") from None
        raise JobError(str(exc)) from None
    except Exception as exc:
        # generation raises pipeline's ReferenceRefused; control must not import pipeline.
        if type(exc).__name__ == "ReferenceRefused":
            raise JobError("image requires a registered T0 or T1 reference") from None
        raise
