"""Server-Sent Events (SSE) byte-stream decoder matching eventsource_stream::EventStream."""

from __future__ import annotations

import re
from dataclasses import dataclass


@dataclass
class SseEvent:
    event: str = "message"
    data: str = ""
    id: str = ""


class SseUtf8Error(Exception):
    """The stream was not UTF-8 (``EventStreamError::Utf8``); the text is ``FromUtf8Error``'s."""


def utf8_error_text(exc: UnicodeDecodeError) -> str:
    """Rust's ``Utf8Error`` display for Python's decode error on the same bytes."""
    if exc.reason == "unexpected end of data":
        return f"incomplete utf-8 byte sequence from index {exc.start}"
    return f"invalid utf-8 sequence of {exc.end - exc.start} bytes from index {exc.start}"


_LINE_END = re.compile(r"[\r\n]")


class SseReader:
    """``eventsource_stream::EventStream``: feed bytes, take complete events, then ``finish``.

    Bytes are decoded per read as ``Utf8Stream`` does: the valid UTF-8 prefix goes on, the rest
    waits for more bytes. A bad byte therefore holds back everything after it, and only
    ``finish`` (the end of the body) reports it, so the events before it are still delivered.
    A leading BOM is dropped from the first non-empty text. Lines end in CRLF, CR or LF;
    ``field: value`` lines (one space after the colon dropped), ``:comment`` lines, and a blank
    line that dispatches the event when its data is non-empty. An event with no closing blank
    line is never dispatched.
    """

    def __init__(self) -> None:
        self._pending = b""  # bytes not yet valid UTF-8
        self._text = ""
        self._started = False
        self._event = SseEvent(data="", event="")

    def feed(self, data: bytes) -> list[SseEvent]:
        self._pending += data
        try:
            text = self._pending.decode("utf-8")
            self._pending = b""
        except UnicodeDecodeError as exc:
            text = self._pending[:exc.start].decode("utf-8")
            self._pending = self._pending[exc.start:]
        if not text:
            return []
        if not self._started:
            self._started = True
            text = text.removeprefix("\ufeff")
        self._text += text
        out: list[SseEvent] = []
        while True:
            line = self._take_line()
            if line is None:
                return out
            event = self._add(line)
            if event is not None:
                out.append(event)

    def finish(self) -> None:
        """The body ended: raise ``SseUtf8Error`` when bytes that are not UTF-8 are left over."""
        if not self._pending:
            return
        rest, self._pending = self._pending, b""
        try:
            rest.decode("utf-8")
        except UnicodeDecodeError as exc:
            raise SseUtf8Error(utf8_error_text(exc)) from None

    def _take_line(self) -> str | None:
        match = _LINE_END.search(self._text)
        if match is None:
            return None
        index = match.start()
        if self._text[index] == "\r":
            if index + 1 >= len(self._text):
                return None  # a CR at the end may be the first half of CRLF
            end = index + 2 if self._text[index + 1] == "\n" else index + 1
        else:
            end = index + 1
        line, self._text = self._text[:index], self._text[end:]
        return line

    def _add(self, text: str) -> SseEvent | None:
        if text == "":
            return self._dispatch()
        if text.startswith(":"):
            return None
        name, colon, value = text.partition(":")
        if colon and value.startswith(" "):
            value = value[1:]
        if name == "event":
            self._event.event = value
        elif name == "data":
            self._event.data += value + "\n"
        elif name == "id" and "\x00" not in value:
            self._event.id = value
        return None

    def _dispatch(self) -> SseEvent | None:
        event, self._event = self._event, SseEvent(data="", event="", id=self._event.id)
        if not event.data:
            return None
        event.data = event.data.removesuffix("\n")
        if not event.event:
            event.event = "message"
        return event
