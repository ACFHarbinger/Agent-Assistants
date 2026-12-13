"""Metadata URL allow-list and redirect checks. Port of Second-Mind ``metadata.rs`` tests."""

from __future__ import annotations

from src.agents.plugins.metadata import (
    MAX_METADATA_BYTES,
    MAX_URL_CHARS,
    FetchedMetadata,
    RawResponse,
    check_metadata_url,
    fetch,
)
from src.shared.errors import JobError

from support import TempHome


class Recorded:
    def __init__(self, responses: list[tuple[str, RawResponse]]) -> None:
        self.responses = responses
        self.asked: list[str] = []

    def get(self, url: str, limit: int) -> RawResponse:
        del limit
        self.asked.append(url)
        for at, response in self.responses:
            if at == url:
                return response
        raise JobError(f"no recording for {url}", 404)


def ok(body: str) -> RawResponse:
    return RawResponse(status=200, content_type="application/json", body=body.encode())


def redirect(to: str) -> RawResponse:
    return RawResponse(status=302, location=to)


class MetadataTest(TempHome):
    def test_only_plain_https_urls_on_the_allowed_hosts_pass(self) -> None:
        for good in [
            "https://api.crossref.org/works/10.1000/xyz",
            "https://export.arxiv.org/api/query?id_list=2101.00001",
            "https://doi.org/10.1000/xyz",
            "https://DOI.org/10.1000/xyz#frag",
            "https://doi.org:443/10.1000/xyz",
        ]:
            url = check_metadata_url(good)
            self.assertFalse(url.endswith("#frag"))
            self.assertNotIn("#", url)
        for bad in [
            "http://doi.org/10.1000/xyz",
            "https://doi.org.evil.com/x",
            "https://evil.doi.org/x",
            "https://doi.org@evil.com/x",
            "https://user:pw@doi.org/x",
            "https://doi.org./x",
            "https://doi.org:8443/x",
            "https://93.184.216.34/x",
            "https://[::1]/x",
            "file:///etc/passwd",
            "ftp://doi.org/x",
            "not a url",
            "https://arxiv.org/abs/2101.00001",
        ]:
            with self.subTest(bad=bad):
                with self.assertRaises(JobError):
                    check_metadata_url(bad)
        long = f"https://doi.org/{'a' * MAX_URL_CHARS}"
        with self.assertRaises(JobError):
            check_metadata_url(long)

    def test_redirects_are_followed_only_on_the_allow_list(self) -> None:
        transport = Recorded([
            ("https://doi.org/10.1000/xyz", redirect("https://api.crossref.org/v1/works/10.1000/xyz/transform")),
            ("https://api.crossref.org/v1/works/10.1000/xyz/transform", ok('{"title":"X"}')),
            ("https://doi.org/10.5555/out", redirect("https://data.datacite.org/x")),
            ("https://doi.org/10.5555/relative", redirect("/10.1000/xyz")),
            ("https://doi.org/loop", redirect("https://doi.org/loop")),
        ])
        fetched = fetch("https://doi.org/10.1000/xyz", transport)
        self.assertEqual(fetched.status, 200)
        self.assertEqual(fetched.body, '{"title":"X"}')
        self.assertEqual(fetched.url, "https://api.crossref.org/v1/works/10.1000/xyz/transform")
        with self.assertRaises(JobError) as caught:
            fetch("https://doi.org/10.5555/out", transport)
        self.assertIn("refused", str(caught.exception))
        self.assertFalse(any("datacite" in url for url in transport.asked))
        relative = fetch("https://doi.org/10.5555/relative", transport)
        self.assertEqual(relative.status, 200)
        with self.assertRaises(JobError) as caught:
            fetch("https://doi.org/loop", transport)
        self.assertIn("too many redirects", str(caught.exception))

    def test_errors_come_back_as_statuses_and_big_bodies_are_refused(self) -> None:
        transport = Recorded([
            ("https://api.crossref.org/works/10.1000/missing", RawResponse(
                status=404, content_type="text/plain", body=b"Resource not found.",
            )),
            ("https://api.crossref.org/works/10.1000/huge", RawResponse(
                status=200, body=b"a" * (MAX_METADATA_BYTES + 1),
            )),
        ])
        missing = fetch("https://api.crossref.org/works/10.1000/missing", transport)
        self.assertEqual(missing.status, 404)
        with self.assertRaises(JobError):
            fetch("https://api.crossref.org/works/10.1000/huge", transport)
        with self.assertRaises(JobError):
            fetch("https://example.com/", transport)
        self.assertEqual(len(transport.asked), 2)
        self.assertIsInstance(missing, FetchedMetadata)
