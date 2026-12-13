"""Host-mediated metadata fetch for plugins (``fetch_metadata``).

A plugin has no network. A plugin granted ``fetch_metadata`` may ask the host to
GET one URL on a short allow-list. Tests replace the transport with recorded
responses; the default transport is stdlib ``http.client`` and is never used in
the test suite.
"""

from __future__ import annotations

import http.client
from dataclasses import dataclass
from urllib.parse import urljoin, urlparse, urlunparse

from src.agents.plugins.permissions import METADATA_HOSTS
from src.shared.errors import JobError

MAX_METADATA_BYTES = 2 * 1024 * 1024
MAX_URL_CHARS = 2048
MAX_REDIRECTS = 5
TIMEOUT = 20
USER_AGENT = "AgentAssistants-metadata/1"
ACCEPT = (
    "application/vnd.citationstyles.csl+json, application/json;q=0.9, "
    "application/atom+xml;q=0.9, */*;q=0.1"
)


@dataclass
class FetchedMetadata:
    url: str
    status: int
    content_type: str
    body: str

    def to_json(self) -> dict:
        return {
            "url": self.url,
            "status": self.status,
            "content_type": self.content_type,
            "body": self.body,
        }


@dataclass
class RawResponse:
    status: int
    content_type: str = "text/plain"
    location: str | None = None
    body: bytes = b""


class MetadataTransport:
    def get(self, url: str, limit: int) -> RawResponse:
        raise NotImplementedError


_transport: MetadataTransport | None = None


def set_transport(transport: MetadataTransport | None) -> None:
    """Tests inject recorded responses. ``None`` restores the HTTP transport."""
    global _transport
    _transport = transport


def current_transport() -> MetadataTransport:
    return _transport if _transport is not None else HttpFetcher()


def check_metadata_url(raw: str) -> str:
    def refuse(why: str) -> JobError:
        return JobError(f"metadata fetch refused: {why}")
    if len(raw) > MAX_URL_CHARS:
        raise refuse("the URL is too long")
    parsed = urlparse(raw.strip())
    if parsed.scheme != "https":
        raise refuse("only https URLs")
    if parsed.username or parsed.password:
        raise refuse("credentials in the URL")
    if parsed.port not in (None, 443):
        raise refuse("an explicit port")
    host = (parsed.hostname or "").lower()
    if host not in METADATA_HOSTS:
        raise refuse(f"the host must be one of {', '.join(METADATA_HOSTS)}")
    # Drop the fragment; keep a default :443 out of the netloc.
    netloc = host
    if parsed.port and parsed.port != 443:
        netloc = f"{host}:{parsed.port}"
    return urlunparse(("https", netloc, parsed.path or "/", parsed.params, parsed.query, ""))


def fetch(url: str, transport: MetadataTransport | None = None) -> FetchedMetadata:
    carrier = transport if transport is not None else current_transport()
    current = check_metadata_url(url)
    for _ in range(MAX_REDIRECTS + 1):
        response = carrier.get(current, MAX_METADATA_BYTES)
        if 300 <= response.status < 400:
            if not response.location:
                raise JobError("metadata fetch: a redirect without a location")
            nxt = urljoin(current, response.location)
            current = check_metadata_url(nxt)
            continue
        if len(response.body) > MAX_METADATA_BYTES:
            raise JobError(
                f"metadata fetch: the response is larger than {MAX_METADATA_BYTES // (1024 * 1024)} MiB"
            )
        return FetchedMetadata(
            url=current,
            status=response.status,
            content_type=response.content_type,
            body=response.body.decode("utf-8", errors="replace"),
        )
    raise JobError("metadata fetch: too many redirects")


class HttpFetcher(MetadataTransport):
    """Real HTTPS GET. Redirects are not followed here: ``fetch`` checks each hop."""

    def get(self, url: str, limit: int) -> RawResponse:
        parsed = urlparse(url)
        host = parsed.hostname
        if not host:
            raise JobError("metadata fetch refused: not a URL")
        path = parsed.path or "/"
        if parsed.query:
            path = f"{path}?{parsed.query}"
        try:
            conn = http.client.HTTPSConnection(host, timeout=TIMEOUT)
            try:
                conn.request(
                    "GET",
                    path,
                    headers={"Accept": ACCEPT, "User-Agent": USER_AGENT},
                )
                resp = conn.getresponse()
                content_type = (resp.getheader("Content-Type") or "text/plain").split(";")[0].strip()
                location = resp.getheader("Location")
                body = resp.read(limit + 1)
            finally:
                conn.close()
        except OSError as exc:
            raise JobError(f"metadata fetch failed: {exc}") from exc
        return RawResponse(
            status=resp.status,
            content_type=content_type or "text/plain",
            location=location,
            body=body,
        )
