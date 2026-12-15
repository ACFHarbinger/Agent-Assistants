"""Standing-policy, harness-model, TUI, backup, and quarantine settings commands."""

from __future__ import annotations

from src.agents.routes import OVERSEER, Route
from src.agents.routes import _body as b
from src.agents.settings import harness_models, persist, standing
from src.agents.settings.commands import (
    _STATUS,
    _audit,
    _bool,
    _opt_bool,
    _query,
    _store,
)
from src.agents.settings.model import SettingsError
from src.agents.settings.persistence import BackupNotFound
from src.agents.settings.store import SettingsStore
from src.agents.store import budgets, wakes
from src.shared.errors import JobError
from src.shared.request import Request


def settings_get_standing_policy(request: Request) -> dict:
    workspace = b.query_text(request, "workspace")
    orchestration = SettingsStore.open().effective(workspace).orchestration
    policy = b.with_hub(wakes.get_wake_policy)
    return standing.snapshot(
        policy["default_requires_human_gate"], policy["allow_auto_wake"], orchestration
    )


def _set_wake_flag(request: Request, field: str, audit_field: str) -> dict:
    on = _bool(b.body(request), "value")

    def change(hub) -> dict:
        policy = wakes.get_wake_policy(hub)
        policy[field] = on
        wakes.set_wake_policy(hub, policy)
        return policy

    # Read, change and write back the whole policy under the settings lock, so the two flag
    # routes never undo each other (Tauri ran these sync commands one at a time).
    with persist.SAVE_LOCK:
        policy = b.with_hub(change)
        _audit(audit_field, "global", "update")
    orchestration = SettingsStore.open().effective(None).orchestration
    return standing.snapshot(
        policy["default_requires_human_gate"], policy["allow_auto_wake"], orchestration
    )


def settings_set_confirm_wakes(request: Request) -> dict:
    return _set_wake_flag(request, "default_requires_human_gate", "orchestration.confirm_wakes")


def settings_set_allow_auto_wake(request: Request) -> dict:
    return _set_wake_flag(request, "allow_auto_wake", "orchestration.allow_auto_wake")


def settings_list_agent_budgets(_request: Request) -> list[dict]:
    return b.with_hub(standing.list_agent_budgets)


def settings_set_agent_budget(request: Request) -> dict:
    data = b.body(request)
    agent_id = b.text_arg(data, "agent_id")
    limit = b.number_arg(data, "limit_units")
    status = b.with_hub(lambda hub: budgets.set_agent_budget(hub, agent_id, limit))
    _audit("orchestration.agent_budget", agent_id, "update")
    return status


# -- harness_models.rs ------------------------------------------------------------------


def settings_get_harness_model_options(request: Request) -> dict:
    harness = _query(request, "harness")
    return harness_models.catalog(harness, bool(b.query_bool(request, "refresh")))


def settings_get_all_harness_options(request: Request) -> dict:
    return harness_models.all_catalogs(bool(b.query_bool(request, "refresh")))


def _set_global_harness(request: Request, key: str) -> dict:
    data = b.body(request)
    harness = b.text_arg(data, "harness")
    chosen = b.opt_text_arg(data, key)

    def work(store: SettingsStore) -> dict:
        getattr(store, f"set_harness_default_{key}")(harness, chosen)
        store.save()
        _audit(f"harness.{harness}.{key}", "global", "update")
        return store.effective_harness(None, harness).to_json()

    return _store(work)


def settings_set_harness_model(request: Request) -> dict:
    return _set_global_harness(request, "model")


def settings_set_harness_effort(request: Request) -> dict:
    return _set_global_harness(request, "effort")


def _set_workspace_harness(request: Request, key: str) -> dict:
    data = b.body(request)
    workspace, harness, chosen = b.text_arg(data, "workspace"), b.text_arg(data, "harness"), b.text_arg(data, key)

    def work(store: SettingsStore) -> dict:
        getattr(store, f"set_workspace_default_{key}")(workspace, harness, chosen)
        store.save()
        _audit(f"harness.{harness}.{key}", workspace, "override")
        return store.effective_harness(workspace, harness).to_json()

    return _store(work)


def _reset_workspace_harness(request: Request, key: str) -> dict:
    workspace, harness = _query(request, "workspace"), _query(request, "harness")

    def work(store: SettingsStore) -> dict:
        getattr(store, f"reset_workspace_default_{key}")(workspace, harness)
        store.save()
        _audit(f"harness.{harness}.{key}", workspace, "reset")
        return store.effective_harness(workspace, harness).to_json()

    return _store(work)


def settings_set_workspace_harness_model(request: Request) -> dict:
    return _set_workspace_harness(request, "model")


def settings_reset_workspace_harness_model(request: Request) -> dict:
    return _reset_workspace_harness(request, "model")


def settings_set_workspace_harness_effort(request: Request) -> dict:
    return _set_workspace_harness(request, "effort")


def settings_reset_workspace_harness_effort(request: Request) -> dict:
    return _reset_workspace_harness(request, "effort")


# -- the TUI's settings screens (crates/tui, formerly its direct SettingsStore calls) ----------

# The [tui] table's keys in struct order, each with its setter.
_TUI_PATCH = (
    ("prefix_chord", "set_tui_prefix_chord"),
    ("unicode_fallback", "set_tui_unicode_fallback"),
    ("bell_notification", "set_tui_bell_notification"),
    ("high_contrast", "set_tui_high_contrast"),
)


def settings_update_tui(request: Request) -> dict:
    """``PATCH /ca/settings/tui``: change the keys given, null or absent leaves one as it is.

    A key outside the four, or of the wrong type, is a 400 and nothing is saved. One audit row
    per changed key, ``tui.<key>``, with the new value as the action (as the TUI wrote them).
    """
    data = b.body(request)
    for key in data:
        if key not in dict(_TUI_PATCH):
            expected = ", ".join(f"`{name}`" for name, _ in _TUI_PATCH)
            raise JobError(f"unknown field `{key}`, expected one of {expected}")
    chord = b.opt_text(data, "prefix_chord")
    flags = {name: _opt_bool(data, name) for name, _ in _TUI_PATCH[1:]}

    def work(store: SettingsStore) -> dict:
        changed = []
        if chord is not None:
            store.set_tui_prefix_chord(chord)
            changed.append(("prefix_chord", store.snapshot.tui.prefix_chord))
        for name, setter in _TUI_PATCH[1:]:
            if flags[name] is not None:
                getattr(store, setter)(flags[name])
                changed.append((name, "true" if flags[name] else "false"))
        if changed:
            store.save()
            for name, action in changed:
                _audit(f"tui.{name}", "global", action)
        return store.effective(None).to_json()

    return _store(work)


def settings_list_backups(request: Request) -> list[str]:
    """``GET /ca/settings/backups``: the backup file names, newest first."""
    del request
    try:
        return [path.name for path in SettingsStore.open().list_backups()]
    except SettingsError as err:
        raise JobError(str(err), _STATUS[err.kind]) from None


def settings_restore_backup(request: Request) -> str:
    """``POST /ca/settings/backups/restore`` ``{name}``: put a backup in place of ``settings.toml``.

    ``name`` is a file name from the list, never a path. The current file is backed up first
    (when it loaded) and one audit row is added. Answers the name.
    """
    name = b.text(b.body(request), "name")

    def work(store: SettingsStore) -> str:
        try:
            store.backup_file(name)
        except BackupNotFound:
            raise JobError(f"not found: backup {name}", 404) from None
        store.restore_backup(name)
        _audit("settings.file", "global", f"restore:{name}")
        return name

    return _store(work)


def settings_quarantine(request: Request) -> str:
    """``POST /ca/settings/quarantine``: move a ``settings.toml`` that did not load aside and
    write the defaults. Answers the new file name (never the folder); a file that loaded is a 409."""
    del request

    def work(store: SettingsStore) -> str:
        moved = store.quarantine_invalid_and_save()
        _audit("settings.file", "global", f"quarantine:{moved.name}")
        return moved.name

    return _store(work)


POLICY_ROUTES: tuple[Route, ...] = (
    Route("GET", "/ca/settings/standing-policy", OVERSEER, settings_get_standing_policy),
    Route("PUT", "/ca/settings/standing-policy/confirm-wakes", OVERSEER, settings_set_confirm_wakes),
    Route("PUT", "/ca/settings/standing-policy/allow-auto-wake", OVERSEER, settings_set_allow_auto_wake),
    Route("GET", "/ca/settings/agent-budgets", OVERSEER, settings_list_agent_budgets),
    Route("PUT", "/ca/settings/agent-budgets", OVERSEER, settings_set_agent_budget),
    Route("GET", "/ca/settings/harness-models/options", OVERSEER, settings_get_harness_model_options),
    Route("GET", "/ca/settings/harness-models", OVERSEER, settings_get_all_harness_options),
    Route("PUT", "/ca/settings/harness-models/model", OVERSEER, settings_set_harness_model),
    Route("PUT", "/ca/settings/harness-models/effort", OVERSEER, settings_set_harness_effort),
    Route("PUT", "/ca/settings/harness-models/workspace-model", OVERSEER, settings_set_workspace_harness_model),
    Route("DELETE", "/ca/settings/harness-models/workspace-model", OVERSEER, settings_reset_workspace_harness_model),
    Route("PUT", "/ca/settings/harness-models/workspace-effort", OVERSEER, settings_set_workspace_harness_effort),
    Route("DELETE", "/ca/settings/harness-models/workspace-effort", OVERSEER, settings_reset_workspace_harness_effort),
)

TUI_AND_BACKUP_ROUTES: tuple[Route, ...] = (
    Route("PATCH", "/ca/settings/tui", OVERSEER, settings_update_tui),
    Route("GET", "/ca/settings/backups", OVERSEER, settings_list_backups),
    Route("POST", "/ca/settings/backups/restore", OVERSEER, settings_restore_backup),
    Route("POST", "/ca/settings/quarantine", OVERSEER, settings_quarantine),
)
