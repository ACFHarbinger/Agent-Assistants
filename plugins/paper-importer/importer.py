"""paper-importer: a DOI or an arXiv id in, a #Paper note out.

Uses only the plugin host API. The app fetches metadata (fetchMetadata) from
api.crossref.org, doi.org or export.arxiv.org. Port of Second-Mind
``plugins/paper-importer/index.js``.
"""

from __future__ import annotations

import json
import re
MAX_AUTHORS = 6
SLOT = "sidebar:bottom"

_DOI = re.compile(
    r"^(?:doi:\s*|https?://(?:dx\.)?doi\.org/)?(10\.\d{4,9}/\S+)$",
    re.IGNORECASE,
)
_ARXIV = re.compile(
    r"^(?:arxiv:\s*|https?://(?:www\.|export\.)?arxiv\.org/(?:abs|pdf)/)?"
    r"(\d{4}\.\d{4,5}(?:v\d+)?|[a-z-]+(?:\.[A-Z]{2})?/\d{7}(?:v\d+)?)"
    r"(?:\.pdf)?$",
    re.IGNORECASE,
)


def clean(text) -> str:
    return re.sub(r"\s+", " ", str(text or "")).strip()


def parse_query(input_text: str) -> dict | None:
    text = clean(input_text)
    doi = _DOI.match(text)
    if doi:
        return {"kind": "doi", "id": re.sub(r"[.,;]+$", "", doi.group(1))}
    arxiv = _ARXIV.match(text)
    if arxiv:
        return {"kind": "arxiv", "id": arxiv.group(1)}
    return None


def crossref_url(doi: str) -> str:
    return "https://api.crossref.org/works/" + "/".join(
        _encode_segment(part) for part in doi.split("/")
    )


def doi_url(doi: str) -> str:
    return "https://doi.org/" + "/".join(_encode_segment(part) for part in doi.split("/"))


def arxiv_url(paper_id: str) -> str:
    from urllib.parse import quote

    return f"https://export.arxiv.org/api/query?id_list={quote(paper_id, safe='')}"


def _encode_segment(part: str) -> str:
    from urllib.parse import quote

    return quote(part, safe="")


def first(value):
    if isinstance(value, list):
        return value[0] if value else None
    return value


_ENTITY = {
    "amp": "&",
    "lt": "<",
    "gt": ">",
    "quot": '"',
    "apos": "'",
}


def decode_entities(text: str) -> str:
    def replace(match: re.Match[str]) -> str:
        code = match.group(1)
        lower = code.lower()
        if lower in _ENTITY:
            return _ENTITY[lower]
        try:
            if lower.startswith("#x"):
                value = int(lower[2:], 16)
            else:
                value = int(lower[1:])
        except ValueError:
            return match.group(0)
        try:
            return chr(value)
        except ValueError:
            return match.group(0)

    return re.sub(r"&(#x[0-9a-f]+|#\d+|amp|lt|gt|quot|apos);", replace, text, flags=re.I)


def strip_tags(text) -> str:
    return re.sub(r"<[^>]*>", " ", decode_entities(str(text or "")))


def author_name(author) -> str:
    if not author:
        return ""
    if author.get("family"):
        given = clean(author.get("given"))
        initials = " ".join(f"{part[0]}." for part in re.split(r"[\s-]+", given) if part)
        family = clean(author.get("family"))
        return f"{family}, {initials}" if initials else family
    return clean(author.get("literal") or author.get("name"))


def name_from_full(full: str) -> str:
    parts = clean(full).split(" ")
    if len(parts) < 2:
        return clean(full)
    family = parts.pop()
    return author_name({"family": family, "given": " ".join(parts)})


def author_list(names: list[str]) -> str:
    kept = [n for n in names if n]
    if not kept:
        return ""
    if len(kept) > MAX_AUTHORS:
        return f"{', '.join(kept[:MAX_AUTHORS])}, et al."
    return ", ".join(kept)


def citation(*, authors, year, title, venue, volume="", pages="", link="") -> str:
    parts = [f"{authors or 'Anonymous'} ({year or 'n.d.'}).", f"{title}."]
    where = ", ".join(p for p in (venue, volume, pages) if p)
    if where:
        parts.append(f"{where}.")
    if link:
        parts.append(link)
    return " ".join(parts)


def from_csl(record: dict, doi: str) -> dict | None:
    title = clean(strip_tags(first(record.get("title"))))
    if not title:
        return None
    issued = record.get("issued") or record.get("published") or record.get("published-print") or {}
    year = first(first(issued.get("date-parts"))) or ""
    authors = author_list([author_name(a) for a in (record.get("author") or [])])
    paper_id = record.get("DOI") or doi
    link = f"https://doi.org/{paper_id}"
    return {
        "title": title,
        "citation": citation(
            authors=authors,
            year=year,
            title=title,
            venue=clean(first(record.get("container-title"))),
            volume=clean(record.get("volume")),
            pages=clean(record.get("page")),
            link=link,
        ),
        "abstract": clean(strip_tags(record.get("abstract"))) or None,
        "source_url": link,
    }


def tag(xml: str, name: str) -> str:
    match = re.search(rf"<{name}(?:\s[^>]*)?>([\s\S]*?)</{name}>", xml)
    return decode_entities(match.group(1)) if match else ""


def from_arxiv(xml: str, paper_id: str) -> dict | None:
    entry = tag(xml, "entry")
    if not entry:
        return None
    title = clean(re.sub(r"<[^>]*>", " ", tag(entry, "title")))
    entry_id = clean(tag(entry, "id"))
    if not title or title == "Error" or re.search(r"api/errors", entry_id):
        return None
    names = []
    for match in re.finditer(r"<author>([\s\S]*?)</author>", entry):
        names.append(name_from_full(tag(match.group(1), "name")))
    year = clean(tag(entry, "published"))[:4]
    bare = re.sub(r"v\d+$", "", paper_id)
    link = f"https://arxiv.org/abs/{bare}"
    doi = clean(tag(entry, "arxiv:doi"))
    venue = clean(tag(entry, "arxiv:journal_ref")) or f"arXiv:{bare}"
    return {
        "title": title,
        "citation": citation(
            authors=author_list(names),
            year=year,
            title=title,
            venue=venue,
            link=f"https://doi.org/{doi}" if doi else link,
        ),
        "abstract": clean(re.sub(r"<[^>]*>", " ", tag(entry, "summary"))) or None,
        "source_url": link,
    }


def look_up(host, query: dict) -> dict:
    if query["kind"] == "arxiv":
        response = host.call("fetchMetadata", {"url": arxiv_url(query["id"])})
        if response["status"] != 200:
            raise RuntimeError(f"arXiv answered {response['status']}")
        draft = from_arxiv(response["body"], query["id"])
        if not draft:
            raise RuntimeError(f"arXiv has no paper {query['id']}")
        return draft
    crossref = host.call("fetchMetadata", {"url": crossref_url(query["id"])})
    if crossref["status"] == 200:
        message = json.loads(crossref["body"]).get("message") or {}
        draft = from_csl(message, query["id"])
        if draft:
            return draft
    csl = host.call("fetchMetadata", {"url": doi_url(query["id"])})
    if csl["status"] == 200 and "json" in (csl.get("content_type") or ""):
        draft = from_csl(json.loads(csl["body"]), query["id"])
        if draft:
            return draft
    raise RuntimeError(f"No metadata found for DOI {query['id']}")


def import_paper(host, input_text: str) -> dict:
    query = parse_query(input_text)
    if not query:
        raise RuntimeError("Enter a DOI (10.xxxx/…) or an arXiv id (2101.00001).")
    draft = look_up(host, query)
    note = host.call("createPaperNote", {"draft": draft})
    try:
        host.call("registerUISlot", {
            "slot": SLOT,
            "html": f"<p>Created #Paper note “{note.get('title', '')}”.</p>",
        })
    except Exception:  # noqa: BLE001 — slot is optional
        pass
    return note


def invoke(host, method: str, params: dict):
    if method == "importPaper":
        query = params.get("query")
        if not isinstance(query, str):
            raise RuntimeError("query must be a string")
        return import_paper(host, query)
    raise RuntimeError(f"unknown method {method}")
