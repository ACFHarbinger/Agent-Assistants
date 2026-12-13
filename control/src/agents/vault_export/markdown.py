"""Markdown bundle export. Port of Second-Mind ``export/markdown.rs``."""

from __future__ import annotations

from collections.abc import Callable
from pathlib import Path

from src.agents.store.journal import io_error
from src.agents.vault_export.assets import Assets, contained, create_unique_dir, relative_link
from src.agents.vault_export.notes import Dropped, ExportNote, ExportReport, Resolver
from src.agents.vault_export.syntax import Inline, WikiLink, rewrite_inlines, split_frontmatter


def heading_slug(heading: str) -> str:
    out: list[str] = []
    for c in heading.strip().lower():
        if c.isalnum() or c in "-_":
            out.append(c)
        elif c.isspace():
            out.append("-")
    return "".join(out)


def _link_target(href: str) -> str:
    if any(c in href for c in " ()"):
        return f"<{href}>"
    return href


def _escape_label(label: str) -> str:
    return label.replace("[", "\\[").replace("]", "\\]")


def _target_note(
    link: WikiLink, note: ExportNote, notes: list[ExportNote], resolver: Resolver
) -> ExportNote | None:
    if not link.target:
        return note
    index = resolver.find(link.target)
    return notes[index] if index is not None else None


def _wikilink(
    link: WikiLink,
    note: ExportNote,
    notes: list[ExportNote],
    resolver: Resolver,
    drop: Callable[[str], None],
) -> str:
    label = _escape_label(link.label())
    target = _target_note(link, note, notes, resolver)
    if target is None:
        drop(f"link {link.source} points outside this export; kept as text")
        return label
    href = "" if target.id == note.id else relative_link(note.path, target.path)
    if link.heading:
        href += "#" + heading_slug(link.heading)
    elif link.block:
        drop(f"block reference ^{link.block} in {link.source} now links to the whole note")
        if not href:
            return label
    return f"[{label}]({_link_target(href)})"


def _embed(
    link: WikiLink,
    note: ExportNote,
    notes: list[ExportNote],
    resolver: Resolver,
    assets: Assets,
    drop: Callable[[str], None],
) -> str:
    asset = assets.plan(note.folder(), link.target)
    if asset is not None:
        alt = link.alias or ""
        if all(c.isdigit() or c == "x" for c in alt):
            alt = ""
        else:
            alt = _escape_label(alt)
        return f"![{alt}]({_link_target(relative_link(note.path, asset))})"
    if _target_note(link, note, notes, resolver) is not None:
        drop(f"embedded note {link.source} is kept as a link, not inlined")
        return _wikilink(
            WikiLink(
                embed=False,
                target=link.target,
                heading=link.heading,
                block=link.block,
                alias=link.alias,
                source=link.source,
            ),
            note,
            notes,
            resolver,
            lambda _detail: None,
        )
    drop(f"embedded file {link.source} was not found; kept as written")
    return link.source


def bundle_text(
    note: ExportNote,
    notes: list[ExportNote],
    resolver: Resolver,
    assets: Assets,
    dropped: list[Dropped],
) -> str:
    head, body = split_frontmatter(note.raw)

    def drop(detail: str) -> None:
        dropped.append(Dropped(note=note.title, detail=detail))

    def render(inline: Inline) -> str:
        if inline.image is not None:
            image = inline.image
            if "://" in image.url or image.url.startswith("data:"):
                return image.source
            asset = assets.plan(note.folder(), image.url)
            if asset is None:
                drop(f"image `{image.url}` was not found in the vault")
                return image.source
            return f"![{image.alt}]({_link_target(relative_link(note.path, asset))})"
        assert inline.wiki is not None
        link = inline.wiki
        if link.embed:
            return _embed(link, note, notes, resolver, assets, drop)
        return _wikilink(link, note, notes, resolver, drop)

    return f"{head}{rewrite_inlines(body, render)}"


def write_bundle(
    notes: list[ExportNote],
    vault_root: Path,
    directory: Path,
    name: str,
) -> ExportReport:
    resolver = Resolver(notes)
    assets = Assets(vault_root)
    dropped: list[Dropped] = []
    files: list[tuple[Path, str]] = []
    for note in notes:
        files.append((contained(note.path), bundle_text(note, notes, resolver, assets, dropped)))
    folder = create_unique_dir(directory, name)
    try:
        for path, text in files:
            destination = folder / path
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(text, encoding="utf-8")
        assets.copy_into(folder)
    except OSError as exc:
        try:
            import shutil

            shutil.rmtree(folder, ignore_errors=True)
        except OSError:
            pass
        raise io_error(exc) from exc
    return ExportReport(
        path=str(folder),
        notes=len(notes),
        assets=assets.count(),
        dropped=dropped,
    )
