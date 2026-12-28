"""``.agent`` listings and file reads (``core/agent_resources.rs``, ``core/hidden_path.rs`` and
the ``get_resource_content`` / ``read_file_absolute`` wrappers in ``src-tauri/src/lib.rs``).

Errors keep Rust's text. A failed read is Rust's ``io::Error`` Display (``No such file or
directory (os error 2)``), and a file that is not UTF-8 is ``stream did not contain valid
UTF-8``, as ``read_to_string`` says.
"""

from __future__ import annotations

import os
import stat
from pathlib import Path

from src.agents.paths import data_root
from src.agents.providers.values import io_error_text
from src.agents.routes.workspaces import expand_tilde
from src.agents.store.text import is_absolute, trim
from src.shared.errors import JobError

RESOURCE_KINDS = ("prompts", "rules", "workflows", "skills")
NOT_UTF8 = "stream did not contain valid UTF-8"
NUL_IN_PATH = "file name contained an unexpected NUL byte"
AGENT_JAIL = "Invalid path: must be within .agent directory"
OUTSIDE_ROOTS = "path is outside configured roots"


def _lossy(name: str) -> str:
    """``OsStr::to_string_lossy``: undecodable bytes become U+FFFD."""
    return os.fsencode(name).decode("utf-8", errors="replace")


def _is_utf8(name: str) -> bool:
    """``OsStr::to_str`` succeeds."""
    try:
        os.fsencode(name).decode("utf-8")
    except UnicodeDecodeError:
        return False
    return True


def _list_files(directory: Path, prefix: str) -> list[str]:
    """Regular files (symlinks followed) directly in ``directory``; a read error is no files."""
    try:
        names = os.listdir(directory)
    except (OSError, ValueError):
        return []
    out = [f"{prefix}/{_lossy(name)}" for name in names if (directory / name).is_file()]
    return sorted(out)


def list_agent_resources(work_dir: str) -> dict:
    """``list_agent_resources``: the four ``.agent`` folders of ``work_dir``, as given."""
    base = Path(work_dir) / ".agent"
    return {kind: _list_files(base / kind, f".agent/{kind}") for kind in RESOURCE_KINDS}


def list_agent_config_files(work_dir: str) -> list[str]:
    """``list_agent_config_files``: JSON files directly in ``<work_dir>/.agent``, hidden names too."""
    root = trim(work_dir)
    if not root:
        raise JobError("Workspace path cannot be empty")
    if not is_absolute(root):
        raise JobError("Workspace root must be an absolute path")
    agent_dir = Path(root) / ".agent"
    if not agent_dir.exists():
        return []
    if not agent_dir.is_dir():
        raise JobError(".agent exists but is not a directory")
    try:
        names = os.listdir(agent_dir)
    except OSError as err:
        raise JobError(io_error_text(err), 500) from err
    out = [
        f".agent/{name}"
        for name in names
        if _is_utf8(name) and name.encode("utf-8").lower().endswith(b".json") and (agent_dir / name).is_file()
    ]
    return sorted(out)


def read_text(path: str) -> str:
    """``tokio::fs::read_to_string``: the whole file as UTF-8, or Rust's error text."""
    try:
        with open(path, "rb") as handle:
            raw = handle.read()
    except FileNotFoundError as err:
        raise JobError(io_error_text(err), 404) from err
    except OSError as err:
        raise JobError(io_error_text(err)) from err
    except ValueError as err:  # an embedded NUL
        raise JobError(NUL_IN_PATH) from err
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError as err:
        raise JobError(NOT_UTF8) from err


def _under(path: Path, root: Path) -> bool:
    return path == root or root in path.parents


def _refuse_agent() -> None:
    raise JobError(AGENT_JAIL)


def _walk_no_symlinks(start: Path, parts: list[str]) -> Path:
    """Join ``parts`` onto ``start``, refusing ``..``, empty names, and symlink components."""
    acc = start
    for name in parts:
        if name in ("", ".", ".."):
            _refuse_agent()
        acc = acc / name
        try:
            mode = os.lstat(acc).st_mode
        except FileNotFoundError:
            continue
        except OSError as err:
            raise JobError(io_error_text(err)) from err
        if stat.S_ISLNK(mode):
            _refuse_agent()
    return acc


def get_resource_content(work_dir: str, path: str) -> str:
    """Read ``path`` only when it resolves under ``work_dir/.agent`` with no ``..`` or symlink."""
    if "\0" in path or "\0" in work_dir:
        raise JobError(NUL_IN_PATH)
    if path != ".agent" and not path.startswith(".agent/"):
        _refuse_agent()
    parts = path.split("/")
    if any(part in ("", ".", "..") for part in parts):
        _refuse_agent()
    base = Path(work_dir)
    target = _walk_no_symlinks(base, parts)
    try:
        agent_root = (base / ".agent").resolve()
        resolved = target.resolve()
    except OSError as err:
        raise JobError(io_error_text(err)) from err
    if not _under(resolved, agent_root):
        _refuse_agent()
    return read_text(str(resolved))


def _configured_roots() -> list[Path]:
    """Roots an overseer absolute read may touch: home, CA data, and this checkout."""
    roots: list[Path] = []
    home = os.environ.get("HOME", "").strip()
    if home:
        roots.append(Path(home))
    roots.append(data_root())
    roots.append(Path(__file__).resolve().parents[4])
    resolved: list[Path] = []
    for root in roots:
        try:
            resolved.append(root.expanduser().resolve())
        except OSError:
            continue
    return resolved


def read_file_absolute(path: str) -> str:
    """``read_file_absolute``: ``~`` expanded, then a read confined to configured roots."""
    if "\0" in path:
        raise JobError(NUL_IN_PATH)
    expanded = expand_tilde(path)
    try:
        resolved = Path(expanded).expanduser().resolve()
    except (OSError, RuntimeError, ValueError) as err:
        raise JobError(io_error_text(err) if isinstance(err, OSError) else "path is not valid") from err
    if not any(_under(resolved, root) for root in _configured_roots()):
        raise JobError(OUTSIDE_ROOTS, 403)
    # Refuse a final symlink that escaped; resolve() already followed it, and the jail
    # check above used the resolved target.
    return read_text(str(resolved))
