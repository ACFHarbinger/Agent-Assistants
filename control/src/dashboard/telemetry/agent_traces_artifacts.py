"""Visual artifact extraction, two-part status pills, and safe read-only image serving
for local CLI agent traces (AGENT-TELEMETRY-V1 v1.1 UI addendum).

Strictly read-only: never writes to the telemetry DB, source CLI logs, or artifact files.
"""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

from common import paths as common_paths
from src.dashboard.files import worktrees
from src.shared.errors import JobError
from src.shared.paths import data_root

_MAX_IMAGE_BYTES = 32 * 1024 * 1024  # 32 MiB hard cap for preview reads
_IMAGE_TYPES: dict[str, tuple[str, tuple[bytes, ...]]] = {
    ".png": ("image/png", (b"\x89PNG\r\n\x1a\n",)),
    ".jpg": ("image/jpeg", (b"\xff\xd8\xff",)),
    ".jpeg": ("image/jpeg", (b"\xff\xd8\xff",)),
    ".webp": ("image/webp", (b"RIFF",)),
    ".gif": ("image/gif", (b"GIF87a", b"GIF89a")),
    ".bmp": ("image/bmp", (b"BM",)),
}
_IMAGE_EXTS = frozenset(_IMAGE_TYPES)
_BLOCKED_PARTS = frozenset({"PRIVATE"})
_BLOCKED_REL_PREFIXES = (
    ("config",),
    ("git", "private"),
    ("generation", "benchmark", "keys"),
    ("pipeline", "data", "provenance"),
)

# Matches explicit file:// URIs, markdown image links, ~/... paths, absolute paths,
# or relative paths ending in a supported image extension.
_IMAGE_PATH_RE = re.compile(
    r"(?:file://)?((?:~/|/|(?:\./)?[A-Za-z0-9._-]+/)[A-Za-z0-9._/@+\- ]+?"
    r"\.(?:png|jpe?g|webp|gif|bmp))(?=$|[\s\"'`,;)\]>}])",
    re.IGNORECASE,
)


def redact_home(value: Any) -> str:
    if value is None:
        return ""
    text = str(value).strip()
    home = str(Path.home())
    if home and text.startswith(home):
        return "~" + text[len(home) :]
    return text


def _allowed_roots() -> list[Path]:
    """Allowlisted real directories that ``/api/telemetry/agent-traces/artifact`` may read."""
    roots: list[Path] = []
    seen: set[Path] = set()

    def _add(candidate: Path) -> None:
        try:
            resolved = candidate.resolve()
        except OSError:
            return
        if resolved not in seen:
            seen.add(resolved)
            roots.append(resolved)

    droot = data_root()
    _add(droot / "screenshots")
    _add(droot / "dashboard" / "attachments")
    _add(droot / "telemetry")
    repo = common_paths.repo_root()
    _add(repo)
    worktrees_parent = repo.parent / f"{repo.name}.worktrees"
    if worktrees_parent.is_dir():
        _add(worktrees_parent)
    try:
        for entry in worktrees.list_entries():
            raw = entry.get("path")
            if raw:
                _add(Path(str(raw)))
    except Exception:  # noqa: BLE001 — worktree listing optional in isolated unit tests
        pass
    return roots


def _is_blocked_path(resolved: Path, roots: list[Path]) -> bool:
    if any(part in _BLOCKED_PARTS for part in resolved.parts):
        return True
    for root in roots:
        try:
            rel = resolved.relative_to(root)
        except ValueError:
            continue
        rel_parts = rel.parts
        for prefix in _BLOCKED_REL_PREFIXES:
            if rel_parts[: len(prefix)] == prefix:
                return True
    return False


def _is_under_any(resolved: Path, roots: list[Path]) -> bool:
    return any(resolved == root or root in resolved.parents for root in roots)


def _expand_candidate(raw: str, worktree: str = "") -> Path | None:
    text = raw.strip().strip("\"'`")
    if not text or "\0" in text:
        return None
    if text.startswith("file://"):
        text = text[len("file://") :]
    if text.startswith("~/"):
        return Path.home() / text[2:]
    p = Path(text)
    if p.is_absolute():
        return p
    if worktree:
        wt_raw = worktree[2:] if worktree.startswith("~/") else worktree
        wt_base = (Path.home() / wt_raw) if worktree.startswith("~/") else Path(wt_raw)
        candidate = wt_base / p
        if candidate.is_file():
            return candidate
    return common_paths.repo_root() / p


def _verdict_for_event(
    *,
    kind: str,
    exit_code: int | None,
    summary: str,
    flags: list[dict[str, Any]],
) -> tuple[str, str]:
    """Return ``(verdict_line, tone)`` for a visual artifact attached to an event."""
    unresolved = [f for f in flags if not f.get("resolved")]
    if unresolved:
        top = sorted(
            unresolved,
            key=lambda f: {"HIGH": 0, "MEDIUM": 1, "LOW": 2}.get(
                str(f.get("severity") or "LOW").upper(), 3
            ),
        )[0]
        sev = str(top.get("severity") or "LOW").upper()
        rule = str(top.get("rule_id") or "FLAG")
        title = str(top.get("title") or summary or "flagged").strip()
        tone = "error" if sev == "HIGH" else ("warn" if sev == "MEDIUM" else "info")
        return f"FLAGGED [{sev}] {rule} · {title[:96]}", tone
    if kind.lower() == "error" or (exit_code is not None and exit_code != 0):
        code_txt = f"exit {exit_code}" if exit_code is not None else "error"
        detail = (summary or "failed").strip()[:96]
        return f"ERROR · {code_txt} · {detail}", "error"
    if exit_code == 0:
        detail = (summary or "verified").strip()[:96]
        return f"PASS · exit 0 · {detail}", "ok"
    detail = (summary or "captured").strip()[:96]
    return f"CAPTURED · {detail}", "info"


def extract_event_artifacts(
    *,
    event_id: str,
    seq: int,
    kind: str,
    target_path: str,
    command: str,
    summary: str,
    raw_ref: str,
    exit_code: int | None,
    flags: list[dict[str, Any]],
    worktree: str = "",
    explicit_artifacts_raw: Any = None,
    allowed_roots: list[Path] | None = None,
) -> list[dict[str, Any]]:
    """Extract normalized visual artifact references from one trace event."""
    candidates: list[str] = []

    if explicit_artifacts_raw:
        parsed = explicit_artifacts_raw
        if isinstance(parsed, str):
            try:
                parsed = json.loads(parsed)
            except ValueError:
                parsed = [parsed]
        if isinstance(parsed, list):
            for item in parsed:
                if isinstance(item, str) and item.strip():
                    candidates.append(item.strip())
                elif isinstance(item, dict) and item.get("path"):
                    candidates.append(str(item["path"]).strip())

    for field in (target_path, raw_ref):
        text = str(field or "").strip()
        if text and Path(text).suffix.lower() in _IMAGE_EXTS:
            candidates.append(text)

    for blob in (command, summary):
        if not blob:
            continue
        for match in _IMAGE_PATH_RE.finditer(str(blob)):
            candidates.append(match.group(1).strip())

    if not candidates:
        return []

    roots = allowed_roots if allowed_roots is not None else _allowed_roots()
    verdict, tone = _verdict_for_event(
        kind=kind, exit_code=exit_code, summary=summary, flags=flags
    )

    out: list[dict[str, Any]] = []
    seen_keys: set[str] = set()
    for raw in candidates:
        expanded = _expand_candidate(raw, worktree=worktree)
        if expanded is None or expanded.suffix.lower() not in _IMAGE_EXTS:
            continue
        try:
            resolved = expanded.resolve()
        except OSError:
            continue
        if _is_blocked_path(resolved, roots):
            continue
        allowed = _is_under_any(resolved, roots)
        exists = allowed and resolved.is_file()
        display = redact_home(resolved if allowed else raw)
        key = display.lower()
        if key in seen_keys:
            continue
        seen_keys.add(key)
        out.append(
            {
                "path": display,
                "display_path": display,
                "name": resolved.name,
                "exists": exists,
                "verdict": verdict,
                "tone": tone,
                "event_id": event_id,
                "seq": seq,
            }
        )
    return out


def derive_status_pill(
    *,
    status: str,
    event_count: int,
    error_count: int,
    high_flags: int,
    medium_flags: int,
    artifact_count: int,
    kinds: list[str],
    commands: list[str],
    targets: list[str],
    shell_total: int = 0,
    shell_ok: int = 0,
    trailing_error: bool = False,
) -> dict[str, str]:
    """Derive a two-part color-coded status pill ``{facet, state, label, tone}``."""
    cmd_blob = " ".join(c.lower() for c in commands if c)
    tgt_blob = " ".join(t.lower() for t in targets if t)
    kind_set = {k.lower() for k in kinds if k}

    if any(k in cmd_blob or k in tgt_blob for k in ("godot", "playtest", "smoke_all", "smoke-all")):
        facet = "Playtest"
    elif any(k in cmd_blob or k in tgt_blob for k in ("run_batch", "sweep_batch", "comfy", "workflow")):
        facet = "Batch"
    elif any(k in cmd_blob or k in tgt_blob for k in ("ctest", "cmake", "dashboard/", "screen_capture")):
        facet = "Dashboard"
    elif any(k in cmd_blob or k in tgt_blob for k in ("pytest", "unittest", "just ci", "test_")):
        facet = "Tests"
    elif "git_commit" in kind_set or "git rebase" in cmd_blob or "git merge" in cmd_blob:
        facet = "Git"
    elif "file_touch" in kind_set or targets:
        facet = "Project files"
    else:
        facet = "Session"

    norm_status = (status or "").strip().lower()
    if high_flags > 0:
        state = f"{high_flags} HIGH flag" if high_flags == 1 else f"{high_flags} HIGH flags"
        tone = "error"
    elif norm_status in ("failed", "error") or (trailing_error and error_count > 0):
        state = "Failed" if norm_status in ("failed", "error") else f"{error_count} err"
        tone = "error"
    elif medium_flags > 0:
        state = f"{medium_flags} flag" if medium_flags == 1 else f"{medium_flags} flags"
        tone = "warn"
    elif norm_status in ("running", "in_progress", "active"):
        state = "Running"
        tone = "warn"
    elif norm_status in ("done", "completed", "ok", "success"):
        if facet == "Batch" and shell_total > 0:
            state = f"{shell_ok}/{shell_total} done"
        elif artifact_count > 0 and facet in ("Project files", "Session", "Dashboard"):
            state = "Captured"
        elif facet in ("Playtest", "Tests", "Dashboard"):
            state = "Verified"
        elif facet in ("Project files", "Git"):
            state = "Updated"
        else:
            state = "Done"
        tone = "ok"
    elif artifact_count > 0:
        state = "Captured"
        tone = "info"
    elif event_count > 0:
        state = "Active"
        tone = "info"
    else:
        state = "Idle"
        tone = "muted"

    return {
        "facet": facet,
        "state": state,
        "label": f"{facet} | {state}",
        "tone": tone,
    }


def artifact_image(query: dict[str, list[str]]) -> tuple[bytes, str]:
    """``GET /api/telemetry/agent-traces/artifact?path=...`` — read-only image preview."""
    values = query.get("path")
    raw = str(values[0]).strip() if values else ""
    if not raw or "\0" in raw:
        raise JobError("artifact path is required", 400)

    expanded = _expand_candidate(raw)
    if expanded is None:
        raise JobError("invalid artifact path", 400)

    suffix = expanded.suffix.lower()
    if suffix not in _IMAGE_TYPES:
        raise JobError("unsupported artifact image type", 400)

    try:
        resolved = expanded.resolve()
    except OSError as exc:
        raise JobError(f"cannot resolve artifact path: {exc}", 400) from exc

    roots = _allowed_roots()
    if not _is_under_any(resolved, roots) or _is_blocked_path(resolved, roots):
        raise JobError("artifact path is outside allowlisted roots", 403)
    if not resolved.is_file():
        raise JobError("artifact not found", 404)

    try:
        size = resolved.stat().st_size
        if size <= 0 or size > _MAX_IMAGE_BYTES:
            raise JobError("artifact image exceeds size limit", 400)
        data = resolved.read_bytes()
    except JobError:
        raise
    except OSError as exc:
        raise JobError(f"unable to read artifact: {exc}", 500) from exc

    mime, magics = _IMAGE_TYPES[suffix]
    if not any(data.startswith(sig) for sig in magics):
        raise JobError("artifact file header does not match image type", 400)
    return data, mime
