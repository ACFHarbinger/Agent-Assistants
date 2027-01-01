"""Second-Mind CozoDB schema catalog and statement splitter (stdlib).

Scripts live in ``schemas/NNN_*.cozo`` next to this file. The knowledge worker
applies them; this module does not import pycozo. Numbering matches Second-Mind
(gaps at 8, 14, 22, 26).
"""

from __future__ import annotations

from pathlib import Path

SCHEMAS_DIR = Path(__file__).resolve().parent / "schemas"

# (version, stem without .cozo) — append only, same order as Second-Mind.
MIGRATIONS: tuple[tuple[int, str], ...] = (
    (1, "001_initial"),
    (2, "002_planner"),
    (3, "003_recurrence_habits"),
    (4, "004_supertags"),
    (5, "005_planner_extensions"),
    (6, "006_vault"),
    (7, "007_vault_sync"),
    (9, "009_pinned_goals"),
    (10, "010_gamification"),
    (11, "011_anchors"),
    (12, "012_occurrence_history"),
    (13, "013_research_notes"),
    (15, "015_recovery"),
    (16, "016_xp_award_log"),
    (17, "017_derived_fields"),
    (18, "018_claim_supertag"),
    (19, "019_vault_mounts"),
    (20, "020_graph_hygiene"),
    (21, "021_review"),
    (23, "023_paper_annotations"),
    (24, "024_dormant"),
    (25, "025_card_sources"),
    (27, "027_data_files"),
    (28, "028_semantic_index"),
    (29, "029_web_clip"),
    (30, "030_native_store"),
)


def latest_version() -> int:
    return MIGRATIONS[-1][0] if MIGRATIONS else 0


def schema_path(name: str) -> Path:
    path = SCHEMAS_DIR / f"{name}.cozo"
    if not path.is_file():
        raise FileNotFoundError(f"missing Cozo schema {path}")
    return path


def load_script(name: str) -> str:
    return schema_path(name).read_text(encoding="utf-8")


def statements(script: str) -> list[str]:
    """Split a migration script into Cozo statements.

    CozoDB runs one statement per script. Statements are separated by blank
    lines; a query and its ``:put`` / ``:replace`` clause stay together. ``#``
    comment lines are dropped and do not separate statements. Port of
    Second-Mind ``frontend/src-tauri/src/db/migrations.rs``.
    """
    out = [""]
    for line in script.splitlines():
        line = line.rstrip()
        if line.lstrip().startswith("#"):
            continue
        if not line:
            out.append("")
            continue
        out[-1] += line + "\n"
    return [part for part in out if part]


CREATE_LEDGER = """:create schema_migration {
    version: Int =>
    name: String,
    applied_at: Float,
    statements: Int,
    complete: Bool
}"""
