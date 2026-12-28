"""Safe path validation, bounded subprocess execution, assets, and responses."""

from __future__ import annotations

import os
import re
import subprocess
from pathlib import Path
from typing import Any, Iterable

_ALLOWED_ROOT: Path | None = None
_FILENAME_TOKEN = re.compile(r"^[A-Za-z0-9._-]*$")
_COLOR_TOKEN = re.compile(
    r"^(?:[A-Za-z][A-Za-z0-9]*|#[0-9A-Fa-f]{3}|#[0-9A-Fa-f]{6}|#[0-9A-Fa-f]{8})$"
)
MAX_PLUGIN_LINE_BYTES = 1_048_576


def set_allowed_root(root: str | Path | None) -> None:
    """Set the workspace/output root that ``safe_path`` confines to."""
    global _ALLOWED_ROOT
    if root is None:
        _ALLOWED_ROOT = None
        return
    _ALLOWED_ROOT = Path(root).expanduser().resolve()


def allowed_root() -> Path | None:
    """The active confinement root, if a server or test has set one."""
    if _ALLOWED_ROOT is not None:
        return _ALLOWED_ROOT
    env = os.environ.get("CA_MCP_WORKSPACE", "").strip()
    if env:
        candidate = Path(env).expanduser()
        if candidate.is_absolute():
            return candidate.resolve()
    return None


def apply_workspace_root(workspace: str | None, *, default_cwd: bool = True) -> Path | None:
    """Bind confinement to an absolute workspace, otherwise the process cwd."""
    if workspace:
        candidate = Path(str(workspace).strip()).expanduser()
        if candidate.is_absolute():
            set_allowed_root(candidate)
            return allowed_root()
    if default_cwd:
        set_allowed_root(Path.cwd())
        return allowed_root()
    return allowed_root()


def _raw_parts(text: str) -> tuple[str, ...]:
    return Path(text).parts


def _reject_dotdot(text: str) -> None:
    if ".." in _raw_parts(text) or ".." in text.replace("\\", "/").split("/"):
        raise ValueError("Path must not contain '..'.")


def _is_within(path: Path, root: Path) -> bool:
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def safe_path(
    raw_path: str | Path,
    *,
    must_exist: bool = False,
    create_parent: bool = False,
    root: str | Path | None = None,
) -> Path:
    """Validate and resolve a user-supplied filesystem path.

    Rejects empty strings, embedded null bytes, ``..`` segments, absolute
    escapes, and symlink escapes. Expands `~`, resolves the path, and keeps
    it inside the allowed workspace/output root when one is set.
    """
    text = str(raw_path).strip()
    if not text:
        raise ValueError("Path must not be empty.")
    if "\x00" in text:
        raise ValueError("Path must not contain null bytes.")
    _reject_dotdot(text)

    confine = Path(root).expanduser().resolve() if root is not None else allowed_root()
    expanded = Path(text).expanduser()
    if not expanded.is_absolute():
        base = confine if confine is not None else Path.cwd()
        expanded = base / expanded
    resolved = expanded.resolve()
    if confine is not None and not _is_within(resolved, confine):
        raise ValueError(f"Path escapes the allowed root: {resolved}")
    if must_exist and not resolved.exists():
        raise FileNotFoundError(f"Path does not exist: {resolved}")
    if create_parent:
        parent = resolved.parent
        if confine is not None and not _is_within(parent, confine):
            raise ValueError(f"Path escapes the allowed root: {parent}")
        parent.mkdir(parents=True, exist_ok=True)
    return resolved


def safe_filename_token(value: str, *, field: str = "name", allow_empty: bool = True) -> str:
    """Accept a single filename token with no separators or parent segments."""
    text = "" if value is None else str(value)
    if text == "":
        if allow_empty:
            return text
        raise ValueError(f"{field} must not be empty.")
    if "/" in text or "\\" in text or ".." in text or "\x00" in text:
        raise ValueError(f"{field} must be a filename token without path separators.")
    if not _FILENAME_TOKEN.fullmatch(text):
        raise ValueError(f"{field} must be a filename token without path separators.")
    return text


def confined_output_path(directory: str | Path, filename: str, *, root: str | Path | None = None) -> Path:
    """Join a confined output directory with a filename token and re-check the result."""
    out_dir = safe_path(directory, root=root)
    token = safe_filename_token(filename, field="filename", allow_empty=False)
    dest = (out_dir / token).resolve()
    confine = Path(root).expanduser().resolve() if root is not None else allowed_root()
    check_root = confine if confine is not None else out_dir
    if not _is_within(dest, out_dir) or (confine is not None and not _is_within(dest, check_root)):
        raise ValueError(f"Path escapes the allowed root: {dest}")
    return dest


def confined_glob(directory: str | Path, pattern: str, *, recursive: bool = False) -> list[Path]:
    """Glob under ``directory`` and keep only matches that resolve inside it."""
    root_dir = safe_path(directory)
    if not root_dir.is_dir():
        raise FileNotFoundError(f"Path does not exist: {root_dir}")
    raw = "" if pattern is None else str(pattern)
    if not raw:
        raise ValueError("glob pattern must not be empty.")
    if "\x00" in raw:
        raise ValueError("glob pattern must not contain null bytes.")
    if Path(raw).is_absolute() or raw.startswith(("/", "\\")):
        raise ValueError("glob pattern must be relative to the input directory.")
    _reject_dotdot(raw)
    iterator = root_dir.rglob(raw) if recursive else root_dir.glob(raw)
    matched: list[Path] = []
    for item in iterator:
        try:
            resolved = item.resolve()
        except OSError:
            continue
        if not _is_within(resolved, root_dir):
            continue
        confine = allowed_root()
        if confine is not None and not _is_within(resolved, confine):
            continue
        matched.append(resolved)
    return matched


def safe_color_token(value: str, *, field: str = "background") -> str:
    """Accept an FFmpeg named colour or #RGB / #RRGGBB / #RRGGBBAA token."""
    text = "" if value is None else str(value).strip()
    if not text or not _COLOR_TOKEN.fullmatch(text):
        raise ValueError(f"{field} must be a named colour or #RGB/#RRGGBB/#RRGGBBAA token.")
    return text


def resolve_res_path(project_root: str | Path, res_path: str) -> Path:
    """Resolve ``res://`` only under the Godot project root."""
    text = "" if res_path is None else str(res_path).strip()
    if not text.startswith("res://"):
        raise ValueError("Godot resource path must start with res://.")
    if "\x00" in text:
        raise ValueError("Path must not contain null bytes.")
    rel = text[len("res://") :]
    if rel.startswith(("/", "\\")):
        raise ValueError("res:// path must stay under the project root.")
    _reject_dotdot(rel)
    root = safe_path(project_root)
    if not rel:
        return root
    return safe_path(root / rel, root=root)


_LINK_PATH_KEYS: dict[str, tuple[str, ...]] = {
    "export_scene": ("path",),
    "render_still": ("path",),
    "export_document": ("path",),
    "open_scene": ("path",),
}


def confine_link_args(op: str, args: Any) -> Any:
    """Rewrite editor-bridge filesystem path arguments so they stay inside the allowed root."""
    keys = _LINK_PATH_KEYS.get(op)
    if not keys or not isinstance(args, dict):
        return args
    confined = dict(args)
    for key in keys:
        value = confined.get(key)
        if not isinstance(value, str) or not value:
            continue
        if value.startswith("res://"):
            root = allowed_root() or Path.cwd()
            resolve_res_path(root, value)
        else:
            safe_path(value)
        confined[key] = value
    return confined


def truncate_text(text: str, max_chars: int = 8000) -> str:
    """Keep the tail of a long stdout/stderr string within MCP payload limits."""
    if max_chars <= 0 or len(text) <= max_chars:
        return text
    prefix = f"... [truncated {len(text) - max_chars} chars] ...\n"
    return prefix + text[-max_chars:]


def ok_response(**data: Any) -> dict[str, Any]:
    """Build a uniform success payload for MCP tools."""
    payload: dict[str, Any] = {"ok": True}
    payload.update(data)
    return payload


def error_response(message: str, **extra: Any) -> dict[str, Any]:
    """Build a uniform failure payload for MCP tools."""
    payload: dict[str, Any] = {"ok": False, "error": str(message)}
    payload.update(extra)
    return payload


def run_subprocess(
    cmd: list[str],
    *,
    timeout: float = 60.0,
    cwd: Path | str | None = None,
    env: dict[str, str] | None = None,
    max_output_chars: int = 8000,
    stdin: int | None = None,
) -> dict[str, Any]:
    """Run an external command safely (no shell=True) with structured capture."""
    if not cmd:
        return error_response("Command argument list must not be empty.")

    try:
        proc = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            timeout=timeout,
            cwd=str(cwd) if cwd is not None else None,
            env=env,
            stdin=stdin,
            shell=False,
            check=False,
        )
    except FileNotFoundError:
        return error_response(f"Executable not found: {cmd[0]}", command=cmd)
    except subprocess.TimeoutExpired as exc:
        stdout = (
            exc.stdout.decode("utf-8", errors="replace")
            if isinstance(exc.stdout, bytes)
            else (exc.stdout or "")
        )
        stderr = (
            exc.stderr.decode("utf-8", errors="replace")
            if isinstance(exc.stderr, bytes)
            else (exc.stderr or "")
        )
        return error_response(
            f"Command timed out after {timeout}s: {cmd[0]}",
            command=cmd,
            timed_out=True,
            stdout=truncate_text(stdout, max_output_chars),
            stderr=truncate_text(stderr, max_output_chars),
        )
    except OSError as exc:
        return error_response(f"Failed to execute {cmd[0]}: {exc}", command=cmd)

    result: dict[str, Any] = {
        "ok": proc.returncode == 0,
        "returncode": proc.returncode,
        "command": cmd,
        "stdout": truncate_text(proc.stdout or "", max_output_chars),
        "stderr": truncate_text(proc.stderr or "", max_output_chars),
    }
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip()
        first_line = (
            detail.splitlines()[-1] if detail else f"exit code {proc.returncode}"
        )
        result["error"] = f"{cmd[0]} failed (exit {proc.returncode}): {first_line}"
    return result


def load_text_asset(anchor_file: str | Path, *rel_parts: str) -> str:
    """Read a UTF-8 text template or script relative to a module file."""
    base = Path(anchor_file).resolve()
    if base.is_file():
        base = base.parent
    target = base.joinpath(*rel_parts).resolve()
    if not target.is_file():
        raise FileNotFoundError(f"Asset not found: {target}")
    return target.read_text(encoding="utf-8")
