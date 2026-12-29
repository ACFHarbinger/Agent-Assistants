"""Vault-relative path checks, atomic writes, and Markdown walks.

Port of Second-Mind ``frontend/src-tauri/src/vault/mod.rs`` path helpers and
``sync.rs`` ``markdown_files``. Symlinks are refused so note IO cannot leave the root.
"""

from __future__ import annotations

import hashlib
import os
import secrets
from pathlib import Path

from src.agents.vault.errors import VaultError, invalid, io_error

HEX = "0123456789abcdef"


def sha256_hex(data: bytes) -> str:
    digest = hashlib.sha256(data).digest()
    return "".join(HEX[b >> 4] + HEX[b & 0xF] for b in digest)


def validate_relative_path(relative: str) -> list[str]:
    if not relative or any(ch in relative for ch in "\\:\0") or Path(relative).is_absolute():
        raise invalid(f"path `{relative}` is not vault-relative")
    parts = relative.split("/")
    if any(part in ("", ".", "..") for part in parts):
        raise invalid(f"path `{relative}` escapes the vault")
    return parts


def checked_vault_path(root: Path, relative: str) -> Path:
    """Resolve ``relative`` under ``root``, refusing ``..`` and every symlink component."""
    parts = validate_relative_path(relative)
    try:
        root = root.resolve()
    except OSError as exc:
        raise io_error(exc) from exc
    current = root
    for index, part in enumerate(parts):
        current = current / part
        try:
            if current.is_symlink():
                raise invalid(f"path `{relative}` traverses a symlink")
            if current.exists():
                if index + 1 < len(parts) and not current.is_dir():
                    raise invalid(f"path parent in `{relative}` is not a directory")
                if not _is_under(current.resolve(), root):
                    raise invalid(f"path `{relative}` escapes the vault")
        except VaultError:
            raise
        except OSError as exc:
            if exc.errno != 2:  # ENOENT
                raise io_error(exc) from exc
    return current


def _is_under(path: Path, root: Path) -> bool:
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False


def _temp_open_flags() -> int:
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    nofollow = getattr(os, "O_NOFOLLOW", 0)
    if nofollow:
        flags |= nofollow
    return flags


def _create_unique_temp(path: Path) -> tuple[Path, int]:
    """Create a unique sibling temp.

    ``O_EXCL`` refuses a planted name; ``O_NOFOLLOW`` is set when the platform has it.
    """
    flags = _temp_open_flags()
    for _ in range(128):
        temporary = path.with_name(f".{path.name}.{secrets.token_hex(8)}.tmp")
        try:
            return temporary, os.open(temporary, flags, 0o666)
        except FileExistsError:
            continue
    raise OSError("could not create a unique temporary file")


def write_atomic(path: Path, contents: str) -> None:
    """Write a unique sibling temp, fsync, then rename, so a crash keeps the previous file."""
    name = path.name
    if not name:
        raise invalid("note path has no filename")
    data = contents.encode("utf-8")
    temporary: Path | None = None
    fd: int | None = None
    try:
        temporary, fd = _create_unique_temp(path)
        view = memoryview(data)
        while view:
            written = os.write(fd, view)
            if written <= 0:
                raise OSError("short write")
            view = view[written:]
        os.fsync(fd)
        os.close(fd)
        fd = None
        if path.is_symlink():
            raise invalid(f"path `{name}` is a symlink")
        os.replace(temporary, path)
        temporary = None
    except OSError as exc:
        raise io_error(exc) from exc
    finally:
        if fd is not None:
            try:
                os.close(fd)
            except OSError:
                pass
        if temporary is not None:
            try:
                temporary.unlink(missing_ok=True)
            except OSError:
                pass


def markdown_files(root: Path) -> list[str]:
    found: list[str] = []
    _walk(root, root, found)
    found.sort()
    return found


def _walk(root: Path, directory: Path, found: list[str]) -> None:
    try:
        entries = list(directory.iterdir())
    except FileNotFoundError:
        return
    except OSError as exc:
        raise io_error(exc) from exc
    for entry in entries:
        name = entry.name
        if name.startswith("."):
            continue
        try:
            if entry.is_symlink():
                continue
            if entry.is_dir():
                _walk(root, entry, found)
                continue
        except OSError as exc:
            raise io_error(exc) from exc
        if not name.endswith(".md"):
            continue
        try:
            relative = entry.relative_to(root).as_posix()
        except ValueError:
            continue
        found.append(relative)


def file_stem(title: str) -> str:
    stem = "".join("-" if ch in "/\\\0:" else ch for ch in title)
    stem = stem.strip().strip(".")
    return stem if stem else "note"


def unique_filename(root: Path, directory: str, title: str, current: str | None = None) -> str:
    stem = file_stem(title)
    for n in range(1000):
        filename = f"{stem}.md" if n == 0 else f"{stem}-{n}.md"
        relative = join_relative(directory, filename)
        if current == relative or not (root / relative).exists():
            return filename
    raise invalid(f"no free filename for `{title}`")


def unique_path(root: Path, relative: str) -> Path:
    candidate = checked_vault_path(root, relative)
    if not candidate.exists():
        return candidate
    path = Path(relative)
    stem = path.stem or "note"
    parent = path.parent.as_posix()
    if parent == ".":
        parent = ""
    for n in range(1, 1000):
        next_rel = join_relative(parent, f"{stem}-{n}.md")
        absolute = checked_vault_path(root, next_rel)
        if not absolute.exists():
            return absolute
    raise invalid(f"`{relative}` has no free destination")


def join_relative(directory: str, filename: str) -> str:
    return filename if not directory else f"{directory}/{filename}"


def parent_dir(relative: str) -> str:
    index = relative.rfind("/")
    return relative[:index] if index >= 0 else ""


def normalize_dir(directory: str) -> str:
    directory = directory.strip().strip("/")
    if directory:
        validate_relative_path(directory)
    return directory


def relative_to(root: Path, absolute: Path) -> str:
    try:
        root = root.resolve()
        return absolute.resolve().relative_to(root).as_posix()
    except (OSError, ValueError) as exc:
        if isinstance(exc, ValueError):
            raise invalid("path escaped the vault") from exc
        raise io_error(exc) from exc
