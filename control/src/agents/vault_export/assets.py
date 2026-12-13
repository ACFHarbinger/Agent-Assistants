"""Asset copy and path helpers. Port of Second-Mind ``export/mod.rs`` (Assets, names)."""

from __future__ import annotations

import unicodedata
from pathlib import Path

from src.agents.store.errors import StoreError, invalid
from src.agents.store.journal import io_error


def latex_image(name: str) -> bool:
    lower = name.lower()
    return any(lower.endswith(ext) for ext in (".png", ".jpg", ".jpeg", ".pdf"))


def percent_decode(text: str) -> str:
    bytes_ = text.encode("latin-1", errors="replace")
    out = bytearray()
    index = 0
    while index < len(bytes_):
        if bytes_[index] == ord("%") and index + 2 < len(bytes_):
            try:
                out.append(int(text[index + 1 : index + 3], 16))
                index += 3
                continue
            except ValueError:
                pass
        out.append(bytes_[index])
        index += 1
    try:
        return out.decode("utf-8")
    except UnicodeDecodeError:
        return text


def safe_file_name(name: str) -> str:
    cleaned: list[str] = []
    for c in name:
        c = c if c.isalnum() and c.isascii() or c in "._-" else "-"
        if not (c == "-" and cleaned and cleaned[-1] == "-"):
            cleaned.append(c)
    trimmed = "".join(cleaned).strip("-.")
    return trimmed or "file"


def create_unique_dir(parent: Path, base: str) -> Path:
    try:
        parent.mkdir(parents=True, exist_ok=True)
    except OSError as exc:
        raise io_error(exc) from exc
    for suffix in range(1000):
        name = base if suffix == 0 else f"{base} ({suffix})"
        candidate = parent / name
        try:
            candidate.mkdir()
            return candidate
        except FileExistsError:
            continue
        except OSError as exc:
            raise io_error(exc) from exc
    raise StoreError("invalid", "too many exports with this name")


def folder_name(title: str) -> str:
    cleaned = "".join(
        "-" if (unicodedata.category(c) == "Cc" or c in '/\\:*?"<>|') else c for c in title
    )
    trimmed = cleaned.strip().strip(".")
    if not trimmed:
        return "Export"
    return trimmed[:80]


def relative_link(from_path: str, to_path: str) -> str:
    from_dirs = from_path.split("/")[:-1]
    to_parts = to_path.split("/")
    common = 0
    for a, b in zip(from_dirs, to_parts):
        if a != b or common >= len(to_parts) - 1:
            break
        common += 1
    parts = [".."] * (len(from_dirs) - common)
    parts.extend(to_parts[common:])
    return "/".join(parts)


def contained(path: str) -> Path:
    candidate = Path(path)
    if candidate.is_absolute() or any(part in ("..", ".") for part in candidate.parts):
        raise invalid(f"note path `{path}` cannot be exported")
    return candidate


def _index_files(root: Path) -> dict[str, Path]:
    found: dict[str, Path] = {}
    stack = [root]
    while stack:
        directory = stack.pop()
        try:
            entries = sorted(directory.iterdir(), key=lambda p: str(p))
        except OSError:
            continue
        for path in entries:
            name = path.name
            if name.startswith("."):
                continue
            if path.is_dir():
                stack.append(path)
            elif not name.endswith(".md"):
                found.setdefault(name.lower(), path)
    return found


class Assets:
    def __init__(self, root: Path) -> None:
        self.root = root
        self.by_name: dict[str, Path] | None = None
        self.planned: dict[Path, str] = {}
        self.names: set[str] = set()

    def count(self) -> int:
        return len(self.planned)

    def plan(self, note_folder: str, reference: str) -> str | None:
        source = self._locate(note_folder, reference)
        if source is None:
            return None
        if source in self.planned:
            return f"assets/{self.planned[source]}"
        original = source.name
        clean = safe_file_name(original)
        if "." in clean:
            stem, ext = clean.rsplit(".", 1)
            ext = f".{ext}"
        else:
            stem, ext = clean, ""
        name = clean
        suffix = 1
        while name in self.names:
            suffix += 1
            name = f"{stem}-{suffix}{ext}"
        self.names.add(name)
        self.planned[source] = name
        return f"assets/{name}"

    def _locate(self, note_folder: str, reference: str) -> Path | None:
        raw = reference.split("#", 1)[0].split("?", 1)[0].strip()
        reference = percent_decode(raw)
        if not reference or "://" in reference or reference.startswith("/"):
            return None
        for candidate in (self.root / note_folder / reference, self.root / reference):
            found = self._inside(candidate)
            if found is not None:
                return found
        if "/" in reference:
            return None
        if self.by_name is None:
            self.by_name = _index_files(self.root)
        return self.by_name.get(reference.lower())

    def _inside(self, candidate: Path) -> Path | None:
        try:
            found = candidate.resolve()
            root = self.root.resolve()
        except OSError:
            return None
        try:
            found.relative_to(root)
        except ValueError:
            return None
        return found if found.is_file() else None

    def copy_into(self, folder: Path) -> None:
        if not self.planned:
            return
        assets = folder / "assets"
        try:
            assets.mkdir(parents=True, exist_ok=True)
            for source, name in self.planned.items():
                dest = assets / name
                dest.write_bytes(source.read_bytes())
        except OSError as exc:
            raise io_error(exc) from exc
