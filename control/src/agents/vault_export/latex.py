"""LaTeX export through pandoc. Port of Second-Mind ``export/latex.rs``."""

from __future__ import annotations

import shutil
import subprocess
from dataclasses import dataclass
from pathlib import Path

from src.agents.store.errors import StoreError, invalid
from src.agents.store.journal import io_error
from src.agents.vault_export.assets import (
    Assets,
    create_unique_dir,
    latex_image,
    safe_file_name,
)
from src.agents.vault_export.notes import Dropped, ExportNote, ExportReport, Resolver
from src.agents.vault_export.syntax import (
    Fence,
    Inline,
    WikiLink,
    block_anchor,
    callout,
    lines_keep_ends,
    rewrite_inlines,
)

PANDOC_MISSING = (
    "LaTeX export needs pandoc, which was not found on PATH. Install pandoc to export "
    "LaTeX; Markdown export still works."
)
MARKER = "%% second-mind-note "
FROM = "markdown-yaml_metadata_block"


@dataclass
class LatexSupport:
    pandoc: str | None

    def as_dict(self) -> dict:
        return {"pandoc": self.pandoc}


def find_on_path(program: str) -> Path | None:
    found = shutil.which(program)
    return Path(found) if found else None


def find_pandoc() -> Path | None:
    return find_on_path("pandoc")


def support() -> LatexSupport:
    path = find_pandoc()
    if path is None:
        return LatexSupport(pandoc=None)
    try:
        output = subprocess.run(
            [str(path), "--version"], capture_output=True, text=True, timeout=10, check=False
        )
    except (OSError, subprocess.TimeoutExpired):
        return LatexSupport(pandoc=None)
    first = output.stdout.splitlines()[0] if output.stdout.splitlines() else None
    return LatexSupport(pandoc=first)


def _note_label(note: ExportNote) -> str:
    compact = note.id.replace("-", "")
    return f"n-{compact}"


def _block_label(note: ExportNote, slug: str) -> str:
    return f"{_note_label(note)}-{slug}"


def _escape_markdown(text: str) -> str:
    out: list[str] = []
    for c in text:
        if c.isascii() and not c.isalnum() and not c.isspace():
            out.append("\\")
        out.append(c)
    return "".join(out)


class _Context:
    def __init__(self, notes: list[ExportNote], vault_root: Path, bulk: bool) -> None:
        self.notes = notes
        self.resolver = Resolver(notes)
        self.assets = Assets(vault_root)
        self.dropped: list[Dropped] = []
        self.bulk = bulk

    def drop(self, note: ExportNote, detail: str) -> None:
        self.dropped.append(Dropped(note=note.title, detail=detail))

    def find(self, note: ExportNote, link: WikiLink) -> int | None:
        if not link.target:
            for i, item in enumerate(self.notes):
                if item.id == note.id:
                    return i
            return None
        return self.resolver.find(link.target)

    def prepare(self, note: ExportNote) -> str:
        body = note.body()
        lines = self._prepare_lines(note, body)
        if self.bulk:
            out = f"# {_escape_markdown(note.title)} {{#{_note_label(note)}}}\n\n"
        else:
            out = f"[]{{#{_note_label(note)}}}\n\n"
        out += rewrite_inlines(lines, lambda inline: self._inline(note, inline))
        if not out.endswith("\n"):
            out += "\n"
        return out

    def _prepare_lines(self, note: ExportNote, body: str) -> str:
        out: list[str] = []
        fence = Fence()
        for line in lines_keep_ends(body):
            text = line.rstrip("\r\n")
            if fence.code_line(text):
                out.append(text + "\n")
                continue
            found = callout(text)
            if found is not None:
                prefix, kind, title = found
                name = kind[:1].upper() + kind[1:]
                heading = f"**{name}.**" if not title else f"**{name}: {title}**"
                out.append(f"{prefix} {heading}\n{prefix}\n")
                continue
            anchor = block_anchor(text)
            if anchor is not None:
                before, slug = anchor
                space = "" if not before else " "
                out.append(f"{before}{space}[]{{#{_block_label(note, slug)}}}\n")
                continue
            if self.bulk and text.startswith("#"):
                level = len(text) - len(text.lstrip("#"))
                rest = text[level:]
                if level <= 6 and (not rest or rest.startswith((" ", "\t"))):
                    if level == 6:
                        self.drop(
                            note,
                            f"heading `{rest.strip()}` is deeper than LaTeX sections; kept at the deepest level",
                        )
                        out.append(text + "\n")
                    else:
                        out.append("#" + text + "\n")
                    continue
            out.append(text + "\n")
        closer = fence.closer()
        if closer is not None:
            out.append(closer + "\n")
        return "".join(out)

    def _inline(self, note: ExportNote, inline: Inline) -> str:
        if inline.image is not None:
            image = inline.image
            if "://" in image.url or image.url.startswith("data:"):
                self.drop(note, f"remote image `{image.url}` is kept as a link")
                return f"[{image.alt}](<{image.url}>)"
            return self._image(note, image.url, image.alt, image.source)
        assert inline.wiki is not None
        link = inline.wiki
        if link.embed:
            return self._embed(note, link)
        return self._link(note, link)

    def _image(self, note: ExportNote, reference: str, alt: str, source: str) -> str:
        if not latex_image(reference):
            self.drop(note, f"`{source}` is not a PNG, JPEG or PDF image; kept as its name")
            return _escape_markdown(reference)
        asset = self.assets.plan(note.folder(), reference)
        if asset is None:
            self.drop(note, f"image `{source}` was not found in the vault")
            return _escape_markdown(alt)
        return f"![{_escape_markdown(alt)}]({asset})"

    def _embed(self, note: ExportNote, link: WikiLink) -> str:
        if self.find(note, link) is not None:
            self.drop(note, f"embedded note {link.source} is kept as a link, not inlined")
            return self._link(
                note,
                WikiLink(
                    embed=False,
                    target=link.target,
                    heading=link.heading,
                    block=link.block,
                    alias=link.alias,
                    source=link.source,
                ),
            )
        alt = ""
        if link.alias and not all(c.isdigit() or c == "x" for c in link.alias):
            alt = link.alias
        return self._image(note, link.target, alt, link.source)

    def _link(self, note: ExportNote, link: WikiLink) -> str:
        label = _escape_markdown(link.label())
        index = self.find(note, link)
        if index is None:
            self.drop(note, f"link {link.source} points outside this export; kept as text")
            return label
        target = self.notes[index]
        if link.block:
            anchor = _block_label(target, link.block)
        elif link.heading:
            self.drop(note, f"link {link.source} now points to the whole note")
            anchor = _note_label(target)
        else:
            anchor = _note_label(target)
        return f"[{label}](#{anchor})"


def _run_pandoc(pandoc: Path, text: str, args: list[str]) -> tuple[str, list[str]]:
    try:
        done = subprocess.run(
            [str(pandoc), "-f", FROM, "-t", "latex", "--wrap=preserve", "--no-highlight", *args],
            input=text,
            capture_output=True,
            text=True,
            timeout=120,
            check=False,
        )
    except FileNotFoundError as exc:
        raise invalid(f"could not start pandoc: {exc}") from exc
    except subprocess.TimeoutExpired as exc:
        raise invalid("pandoc timed out") from exc
    if done.returncode != 0:
        raise invalid(f"pandoc failed: {done.stderr.strip()}")
    warnings = [
        line[len("[WARNING] ") :]
        for line in done.stderr.splitlines()
        if line.startswith("[WARNING] ")
    ]
    return done.stdout, warnings


def _pandoc_args(title: str, toc: bool) -> list[str]:
    args = ["--standalone", "--metadata", f"title={title}"]
    if toc:
        args.append("--toc")
    return args


def _split_project(latex: str, notes: list[ExportNote]) -> list[tuple[str, str]]:
    broken = StoreError("invalid", "pandoc output lost the note markers")
    if MARKER not in latex:
        raise broken
    head, rest = latex.split(MARKER, 1)
    end = rest.rfind("\\end{document}")
    if end == -1:
        raise broken
    body, tail = rest[:end], rest[end:]
    main = head
    files: list[tuple[str, str]] = []
    segments = (MARKER + body).split(MARKER)[1:]
    for position, segment in enumerate(segments):
        if "\n" in segment:
            index_text, text = segment.split("\n", 1)
        else:
            index_text, text = segment, ""
        try:
            index = int(index_text.strip())
        except ValueError as exc:
            raise broken from exc
        if index != position or index >= len(notes):
            raise broken
        stem = f"{index + 1:03d}-{safe_file_name(notes[index].title).lower()[:40]}"
        main += f"\\input{{notes/{stem}}}\n"
        files.append((f"notes/{stem}.tex", text.strip() + "\n"))
    if len(files) != len(notes):
        raise broken
    main += "\n" + tail
    files.insert(0, ("main.tex", main))
    return files


def write_project(
    notes: list[ExportNote],
    title: str,
    vault_root: Path,
    directory: Path,
    name: str,
    bulk: bool,
    pandoc: Path | None | str = "find",
) -> ExportReport:
    if pandoc == "find":
        pandoc = find_pandoc()
    if pandoc is None:
        raise invalid(PANDOC_MISSING)
    if not notes:
        raise invalid("there are no notes to export")
    context = _Context(notes, vault_root, bulk)
    chunks: list[str] = []
    for index, note in enumerate(notes):
        if bulk:
            chunks.append(f"```{{=latex}}\n{MARKER}{index}\n```\n\n")
        chunks.append(context.prepare(note))
        chunks.append("\n")
    latex, warnings = _run_pandoc(Path(pandoc), "".join(chunks), _pandoc_args(title, bulk))
    context.dropped.extend(Dropped(note="", detail=f"pandoc: {w}") for w in warnings)
    if bulk:
        files = _split_project(latex, notes)
    else:
        stem = safe_file_name(notes[0].title)
        files = [(f"{stem}.tex", latex)]
    folder = create_unique_dir(directory, name)
    try:
        for path, text in files:
            destination = folder / path
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(text, encoding="utf-8")
        context.assets.copy_into(folder)
    except OSError as exc:
        shutil.rmtree(folder, ignore_errors=True)
        raise io_error(exc) from exc
    return ExportReport(
        path=str(folder),
        notes=len(notes),
        assets=context.assets.count(),
        dropped=context.dropped,
    )
