# Agent-Assistants web clipper

Manifest V3 extension (Chrome or Firefox). It posts the current page to the
control service at `http://127.0.0.1:<port>/ca/clipper/clip` (default port **8878**).

1. Load this folder as an unpacked extension.
2. Copy the token from `GET /ca/clipper/status` (overseer) into the extension options.
3. Open the popup on an http(s) page: preview first (`commit: false`), then Save.

A web page cannot call this route (cross-site writes stay refused). The extension
origin is the exception, and only for this path.
