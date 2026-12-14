"""Who a bus event written through the control API is from.

``ci/agent/bus_log.py`` accepts a narrower sender than an account name may be, so a name it
would refuse is refused here with a clear 400. Nothing is truncated or renamed: two accounts
must never look like one on the bus."""

from __future__ import annotations

import re

from src.server.accounts import accounts_initialized
from src.shared.errors import JobError

# ``_AGENT_RE`` in ci/agent/bus_log.py (test_bus_attribution keeps the two equal).
BUS_SENDER = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]{0,31}$")
# The sender before any account exists (Rogue Play's constant).
LOCAL_SENDER = "overseer"


def bus_sender_for(account: dict | None) -> str:
    """The ``from`` of a bus write by ``account``: its name once accounts exist, else
    ``overseer``. Whether accounts exist is read from the store, not guessed from the name,
    because a real account may be called ``local``."""
    if not accounts_initialized():
        return LOCAL_SENDER
    name = (account or {}).get("name", "")
    if not name:
        raise JobError("no authenticated account for this bus write", 401)
    if not BUS_SENDER.fullmatch(name):
        raise JobError(f"account {name!r} cannot post to the agent bus: a bus sender has at most 32 "
                       "characters and starts with a letter or digit; use an account with such a name")
    return name
