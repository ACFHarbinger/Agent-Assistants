"""Lazy handler imports for Rogue Play's route table.

Each handler module is imported through ``_from``: one that cannot be imported (for example
on a host repository without ``pipeline/``) becomes an ``_Unavailable`` stand-in whose
handlers answer 503 with the reason, so the server starts anyway.
"""

from __future__ import annotations

import importlib

from src.server import telemetry_ingest as _telemetry_ingest  # noqa: F401  (registers the minute-loop ingest lifecycle hooks)
from src.shared.errors import JobError


class _Unavailable:
    """Stands in for a Rogue Play handler module (or a name in it) that could not be imported.

    A row that uses it still builds; calling it answers 503 with the reason. On a host
    repository that is not Rogue Play's (no ``pipeline/``) this is how those routes say so."""

    def __init__(self, name: str, reason: str) -> None:
        self.__name__ = name.rsplit(".", 1)[-1]
        self.__module__ = name.rsplit(".", 1)[0] if "." in name else "unavailable"
        self._name, self._reason = name, reason

    def __getattr__(self, attribute: str) -> _Unavailable:
        if attribute.startswith("__"):
            raise AttributeError(attribute)
        return _Unavailable(f"{self._name}.{attribute}", self._reason)

    def __call__(self, *args, **kwargs):
        raise JobError(f"{self._name} is not available here ({self._reason}); it needs the "
                       "host repository to be Rogue Play's", 503)


def _from(module: str, *names: str):
    """``from module import names``, each name that cannot be imported being an ``_Unavailable``."""
    try:
        loaded = importlib.import_module(module)
    except Exception as exc:  # noqa: BLE001 - reported on first use, not at import
        return tuple(_Unavailable(f"{module}.{name}", f"{type(exc).__name__}: {exc}") for name in names)
    found = []
    for name in names:
        try:
            found.append(getattr(loaded, name))
        except AttributeError:
            try:
                found.append(importlib.import_module(f"{module}.{name}"))
            except Exception as exc:  # noqa: BLE001
                found.append(_Unavailable(f"{module}.{name}", f"{type(exc).__name__}: {exc}"))
    return tuple(found)


(agent_bus,) = _from("src.dashboard", "bus")
(hints,) = _from("src.dashboard", "hints")
(project_board,) = _from("src.dashboard", "project_board")
(stitch_lineage,) = _from("src.dashboard", "stitch_lineage")
(paintover,) = _from("src.dashboard", "paintover")
lore, media, overseer, research, review = _from(
    "src.dashboard.api", "lore", "media", "overseer", "research", "review")
(lore_editor,) = _from("src.dashboard", "lore_editor")
(daily_sketch,) = _from("src.dashboard", "daily_sketch")
(bench_annotations,) = _from("src.dashboard.bench", "annotations")
(bench_api,) = _from("src.dashboard.bench", "api")
(bench_launch,) = _from("src.dashboard.bench", "launch")
(bench_lora_norms,) = _from("src.dashboard.bench", "lora_norms")
(bench_review,) = _from("src.dashboard.bench", "review")
(run_index,) = _from("src.dashboard.bench", "run_index")
(bench_runs,) = _from("src.dashboard.bench", "runs")
(bench_training,) = _from("src.dashboard.bench", "training")
(training_report,) = _from("src.dashboard.training", "routes")
(bible,) = _from("src.dashboard.bible", "bible")
(workbench,) = _from("src.dashboard.bridge", "jobs")
(cast,) = _from("src.dashboard.cast", "routes")
(figure_lab,) = _from("src.dashboard.figure_lab", "routes")
credit_balance, credit_critique = _from("src.dashboard.credit_calls", "balance", "critique")
fsbrowse, worktrees = _from("src.dashboard.files", "fsbrowse", "worktrees")
(tasks,) = _from("src.dashboard.overseer", "tasks")
bot_arena_catalog, bot_arena_match = _from("src.dashboard.bot_arena", "catalog", "run_match")
practice_drills_list, practice_drills_get, practice_drills_submit = _from(
    "src.dashboard.practice_drills", "list_drills", "get_drill", "submit")
(economy_card_templates, economy_summary) = _from(
    "src.dashboard.overseer.economy", "card_templates", "summary")
hash_model, ledger_rows = _from("src.dashboard.overseer.ledger", "hash_model", "ledger_rows")
(current_report,) = _from("src.dashboard.overseer.stats", "current_report")
(time_log,) = _from("src.dashboard", "time_log")
(overview,) = _from("src.dashboard.overview", "overview")
(provenance_join,) = _from("src.dashboard", "provenance_join")
(playtests,) = _from("src.dashboard.playtests", "routes")
(playtest_store,) = _from("src.dashboard.playtests", "store")
dataset_stats, gpu_usage = _from("src.dashboard.research", "dataset_stats", "gpu_usage")
(research_journals,) = _from("src.dashboard.research", "journals")
(research_runs,) = _from("src.dashboard.research", "runs")
(network_plans,) = _from("src.dashboard.research.networks", "network_plans")
(t1_batch,) = _from("src.dashboard.research.runs", "t1_batch")
(training_plan,) = _from("src.dashboard.research.training_plan", "training_plan")
ballots, caption_review, extract, stitch_ws = _from(
    "src.dashboard.review", "ballots", "caption_review", "extract", "stitch_ws")
(stitch_repair,) = _from("src.dashboard", "stitch_repair")
(media_store,) = _from("src.dashboard.review", "media")
(media_meta,) = _from("src.dashboard.review", "meta")
(best_of_four,) = _from("src.dashboard.review.blind", "best_of_four")
(blind_bt,) = _from("src.dashboard.review.blind", "bt")
list_packs, pack_info = _from("src.dashboard.review.blind.pairs", "list_packs", "pack_info")
(catalog,) = _from("src.dashboard.review.catalog", "catalog")
accept_draft, list_drafts = _from("src.dashboard.review.drafts", "accept_draft", "list_drafts")
create_set, diversity, get_set, list_sets, warnings = _from(
    "src.dashboard.review.sets", "create_set", "diversity", "get_set", "list_sets", "warnings")
assist_board, list_boards = _from("src.dashboard.review.studio", "assist_board", "list_boards")
(weekly_report,) = _from("src.metrics.report", "weekly_report")
(check_workflows,) = _from("src.workflows.check", "check_workflows")
(agent_traces,) = _from("src.dashboard.telemetry", "agent_traces")
(agent_traces_artifacts,) = _from("src.dashboard.telemetry", "agent_traces_artifacts")
(today,) = _from("src.dashboard.today", "routes")
