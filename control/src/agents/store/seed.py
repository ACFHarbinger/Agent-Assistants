"""The four seed steps every ``HubStore::open`` runs after its DDL, in Rust order.

``policies/seeding.rs`` (identities and team roster), ``agents/mod.rs`` (built-in
channels) and ``roles/defaults.rs`` (the protected ``cto`` role and the starter roles).
The role helpers here are the minimum the seeds need; lane P7 owns the roles family.
"""

from __future__ import annotations

from src.agents.store._sql import load_sql
from src.agents.store.agents import upsert_agent
from src.agents.store.clock import now_rfc3339
from src.agents.store.errors import invalid, not_found
from src.agents.store.hub import Hub
from src.agents.store.jsontext import to_compact

# Only grows: each release that onboards a harness adds a row and bumps the version.
WELL_KNOWN_AGENTS = (
    ("human", "Human"),
    ("claude", "Claude Code"),
    ("chat", "Codex / Chat"),
    ("gemini", "Gemini / Antigravity"),
    ("grok", "Grok Build"),
    ("muse", "Muse Code"),
    ("cursor", "Cursor Agent"),
    ("mistral", "Mistral Vibe"),
    ("qwen", "Qwen Code"),
    ("opencode", "OpenCode"),
    ("kimi", "Kimi"),
    ("hermes", "Hermes Agent"),
    ("ollama", "Ollama"),
    ("llamacpp", "llama.cpp"),
    ("system", "System"),
)
AGENT_IDENTITIES_VERSION = "5"

BUILTIN_CHANNELS = (
    ("general", "Team-wide coordination and announcement hub"),
    ("team-coordination", "Inter-agent task claims, handoffs, and bus updates"),
    ("agent-memory", "Shared memory insights, context tags, and audit events"),
    ("wakes-alerts", "System wake requests and human approval gates"),
)

CTO_ROLE_ID = "cto"

# (role id, display name, provider, daily quota, max recipients,
#  can_archive, can_update_roles, can_allocate_tasks, responsibilities)
STARTER_ROLES = (
    ("lead-orchestrator", "Lead Orchestrator", "grok", 20, 10, True, True, True, ("task_allocator",)),
    ("code-agent", "Code Agent", "claude", 10, 5, False, False, False, ()),
    ("co-lead", "Co-Lead / Codex", "chat", 10, 5, False, False, False, ("reviewer",)),
    ("supporting", "Supporting", "gemini", 10, 5, False, False, False, ()),
)

_SQL = load_sql("seed")


def _meta(hub: Hub, key: str) -> str | None:
    row = hub.conn.execute(_SQL["get_meta"], (key,)).fetchone()
    return None if row is None else row[0]


def seed_identities_and_roster(hub: Hub) -> None:
    conn = hub.conn
    if _meta(hub, "agent_identities_seeded") != AGENT_IDENTITIES_VERSION:
        for agent_id, name in WELL_KNOWN_AGENTS:
            upsert_agent(hub, agent_id, name)
        conn.execute(_SQL["set_meta"], ("agent_identities_seeded", AGENT_IDENTITIES_VERSION))
    # Team membership is an explicit user action: a fresh hub starts with only its owner.
    roster = _meta(hub, "team_roster_seeded")
    if roster is None:
        conn.execute(_SQL["reset_team_roster_human_only"])
        conn.execute(_SQL["set_meta"], ("team_roster_seeded", "2"))
    elif roster == "1":
        # Version 1 enrolled every primary agent; undo only that untouched default.
        legacy = conn.execute(_SQL["count_legacy_team_members"]).fetchone()[0]
        custom = conn.execute(_SQL["count_custom_team_members"]).fetchone()[0]
        if legacy == 5 and custom == 0:
            conn.execute(_SQL["reset_team_roster_human_only"])
        conn.execute(_SQL["set_meta"], ("team_roster_seeded", "2"))


def seed_default_channels(hub: Hub) -> None:
    now = now_rfc3339()
    for channel_id, topic in BUILTIN_CHANNELS:
        hub.conn.execute(_SQL["insert_default_channel"], (channel_id, f"#{channel_id}", topic, now))


def _role_exists(hub: Hub, role_id: str) -> tuple[bool, bool]:
    """(exists, is_builtin)."""
    row = hub.conn.execute(_SQL["get_role_builtin"], (role_id,)).fetchone()
    return (row is not None, bool(row and row[0]))


def _assign_agent_role(hub: Hub, agent_id: str, role_id: str) -> None:
    if not _role_exists(hub, role_id)[0]:
        raise not_found(role_id)
    hub.conn.execute(_SQL["assign_agent_role"], (agent_id, role_id, now_rfc3339()))


def _upsert_role(hub: Hub, role_id: str, name: str, quota, recipients, archive, update, allocate, resp) -> None:
    """``upsert_role`` for a non-builtin role."""
    if role_id == CTO_ROLE_ID:
        raise invalid("the cto role is protected and cannot be created or edited directly")
    exists, builtin = _role_exists(hub, role_id)
    if exists and builtin:
        raise invalid(f"role {role_id} is builtin and cannot be edited")
    now = now_rfc3339()
    hub.conn.execute(
        _SQL["upsert_role"],
        (role_id, name, quota, recipients, int(archive), int(update), int(allocate), to_compact(list(resp)), now, now),
    )


def ensure_builtin_roles(hub: Hub) -> None:
    """The protected ``cto`` role exists and ``human`` holds it; then the starter roles."""
    if not _role_exists(hub, CTO_ROLE_ID)[0]:
        now = now_rfc3339()
        hub.conn.execute(_SQL["insert_cto_role"], (CTO_ROLE_ID, now, now))
    _assign_agent_role(hub, "human", CTO_ROLE_ID)
    ensure_starter_role_defaults(hub)


def ensure_starter_role_defaults(hub: Hub) -> None:
    """Once ever (``meta.starter_roles_seeded``): a starter role per provider, as its default."""
    if _meta(hub, "starter_roles_seeded") is not None:
        return
    for role_id, name, provider, quota, recipients, archive, update, allocate, resp in STARTER_ROLES:
        _upsert_role(hub, role_id, name, quota, recipients, archive, update, allocate, resp)
        if not _role_exists(hub, role_id)[0]:
            raise not_found(role_id)
        hub.conn.execute(_SQL["upsert_provider_default"], (provider, "", role_id))
    hub.conn.execute(_SQL["set_meta"], ("starter_roles_seeded", "1"))
