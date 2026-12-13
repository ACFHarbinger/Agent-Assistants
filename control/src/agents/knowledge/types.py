"""Records the vault indexes through the knowledge-store interface (lane m2)."""

from __future__ import annotations

from dataclasses import dataclass, field


@dataclass
class NoteIndex:
    """Identity and derived fields. The Markdown file remains the body authority."""

    id: str
    title: str
    path: str
    node_type: str = "note"
    supertags: list[str] = field(default_factory=list)
    links: list[str] = field(default_factory=list)
    created_at: float = 0.0
    updated_at: float = 0.0
    search_text: str = ""

    def summary(self) -> dict:
        return {
            "id": self.id,
            "title": self.title,
            "path": self.path,
            "node_type": self.node_type,
            "supertags": list(self.supertags),
            "links": list(self.links),
            "created_at": self.created_at,
            "updated_at": self.updated_at,
        }


@dataclass
class NoteHit:
    id: str
    title: str
    path: str
    score: float


@dataclass
class VaultConflict:
    id: str
    path: str
    mine: str
    theirs: str

    def to_dict(self) -> dict:
        return {"id": self.id, "path": self.path, "mine": self.mine, "theirs": self.theirs}


@dataclass
class IndexedAnchor:
    slug: str
    kind: str
    excerpt: str
    starred: bool = False
    offset: int = 0
    text: str = ""

    def to_dict(self) -> dict:
        return {
            "slug": self.slug,
            "kind": self.kind,
            "excerpt": self.excerpt,
            "starred": self.starred,
            "offset": self.offset,
        }


@dataclass
class CardSource:
    """A starred anchor's snapshot. FSRS schedule belongs to the review lane."""

    id: str
    note_id: str
    slug: str
    title: str
    text: str
    status: str = "in_sync"  # in_sync | changed | unresolved
    starred: bool = True
    renamed: bool = False
    edited: bool = False
    previous_slug: str = ""
    previous_title: str = ""
    previous_text: str = ""

    def to_dict(self) -> dict:
        return {
            "id": self.id,
            "note_id": self.note_id,
            "slug": self.slug,
            "title": self.title,
            "text": self.text,
            "status": self.status,
            "starred": self.starred,
            "renamed": self.renamed,
            "edited": self.edited,
            "previous_slug": self.previous_slug,
            "previous_title": self.previous_title,
            "previous_text": self.previous_text,
        }
