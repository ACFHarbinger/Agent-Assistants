"""Lab vault: Markdown notes on disk. The file is the write authority.

Port of the vault walk in ``Second-Mind/frontend/src-tauri/src/lab/claims.rs``.
Agent-Assistants has no Cozo-backed vault index yet (that is the knowledge-store
lane). This module walks ``.md`` files under the Lab vault root and treats a
note as a claim when its frontmatter ``tags`` include ``Claim``.
"""

from __future__ import annotations

import os
import uuid
from pathlib import Path

from src.agents import paths
from src.agents.lab.claims import (
    SEVERITY_ERROR,
    ClaimLint,
    ClaimRecord,
    ClaimReport,
    Evidence,
    Finding,
    frontmatter_tags,
    is_claim,
    note_title,
)
from src.agents.lab.claims_lint import apply_run_evidence, lint_claim

LAB_VAULT_ENV = "LAB_VAULT"
CLAIM_NAMESPACE = uuid.UUID("6ba7b811-9dad-11d1-80b4-00c04fd430c8")  # URL namespace


def vault_root(override: Path | None = None) -> Path | None:
    """The Lab vault folder, or ``None`` when it is not set up.

    Order: ``override``, ``LAB_VAULT``, ``<CA_HOME>/lab/vault``. A path that is
    not a directory counts as missing.
    """
    if override is not None:
        return override if override.is_dir() else None
    raw = os.environ.get(LAB_VAULT_ENV, "").strip()
    if raw:
        candidate = Path(raw)
        return candidate if candidate.is_dir() else None
    default = paths.data_root() / "lab" / "vault"
    return default if default.is_dir() else None


def vault_detail(override: Path | None = None) -> tuple[bool, str]:
    """``(available, detail)`` for the status probe, matching the Rust wording."""
    if override is not None:
        if override.is_dir():
            return True, str(override)
        return False, f"the vault folder `{override}` is missing"
    raw = os.environ.get(LAB_VAULT_ENV, "").strip()
    if raw:
        candidate = Path(raw)
        if candidate.is_dir():
            return True, str(candidate)
        return False, f"the vault folder `{candidate}` is missing"
    default = paths.data_root() / "lab" / "vault"
    if default.is_dir():
        return True, str(default)
    return False, "no vault is set up yet"


def _iter_notes(root: Path) -> list[Path]:
    notes: list[Path] = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [name for name in dirnames if not name.startswith(".")]
        for name in filenames:
            if name.startswith("."):
                continue
            if name.lower().endswith(".md"):
                notes.append(Path(dirpath) / name)
    notes.sort()
    return notes


def _relative(root: Path, path: Path) -> str:
    try:
        return path.relative_to(root).as_posix()
    except ValueError:
        return path.as_posix()


def _claim_id(rel: str) -> str:
    return str(uuid.uuid5(CLAIM_NAMESPACE, rel))


def _unreadable(message: str) -> ClaimLint:
    return ClaimLint.from_record(
        ClaimRecord(),
        [Finding(code="unreadable", severity=SEVERITY_ERROR, message=message)],
    )


def lint_vault_claims(root: Path | None = None) -> list[ClaimReport]:
    """Lint every ``#Claim`` note under the vault, reading each file from disk.

    A file that cannot be read is reported, not skipped.
    """
    vault = vault_root(root)
    if vault is None:
        return []
    reports: list[ClaimReport] = []
    for path in _iter_notes(vault):
        rel = _relative(vault, path)
        try:
            raw = path.read_text(encoding="utf-8")
        except OSError as exc:
            reports.append(
                ClaimReport(
                    id=_claim_id(rel),
                    title=path.stem,
                    path=rel,
                    lint=_unreadable(f"the note file cannot be read: {exc}"),
                )
            )
            continue
        if not is_claim(frontmatter_tags(raw)):
            continue
        reports.append(
            ClaimReport(
                id=_claim_id(rel),
                title=note_title(raw, path.stem),
                path=rel,
                lint=lint_claim(raw),
            )
        )
    return reports


def apply_evidence_at(rel_path: str, evidence: Evidence, root: Path | None = None) -> str:
    """Apply run evidence to one claim file. Returns the new text."""
    vault = vault_root(root)
    if vault is None:
        raise FileNotFoundError("no vault is set up yet")
    path = (vault / rel_path).resolve()
    try:
        path.relative_to(vault.resolve())
    except ValueError as exc:
        raise ValueError(f"claim path `{rel_path}` leaves the vault") from exc
    if not path.is_file():
        raise FileNotFoundError(f"claim note `{rel_path}` is not a file")
    raw = path.read_text(encoding="utf-8")
    if not is_claim(frontmatter_tags(raw)):
        raise ValueError(f"`{rel_path}` is not a #Claim note")
    updated = apply_run_evidence(raw, evidence)
    if updated != raw:
        path.write_text(updated, encoding="utf-8")
    return updated
