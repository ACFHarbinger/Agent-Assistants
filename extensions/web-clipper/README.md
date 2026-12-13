# Agent-Assistants web clipper

Manifest V3 extension (Chrome or Firefox). It posts the current page to the
control service at `http://127.0.0.1:<port>/ca/clipper/clip` (default port **8878**).

Second-Mind's browser extension (`extensions/web-clipper` at `7cc17f3`) files
reviewed pages as `#WebClip` vault notes (`V1-21`). Destination notes stay
Markdown in the vault; Cozo only indexes them.

1. Load this folder as an unpacked extension.
2. Copy the token from `GET /ca/clipper/status` (overseer) into the extension options.
3. Open the popup on an http(s) page: preview first (`commit: false`), then Save.

A web page cannot call this route (cross-site writes stay refused). The extension
origin is the exception, and only for this path.

- Capability: [`docs/moon/roadmaps/plugins.md`](../../docs/moon/roadmaps/plugins.md), [`docs/moon/roadmaps/editor.md`](../../docs/moon/roadmaps/editor.md)
- Merge map: [`docs/moon/roadmaps/second_mind_merge.md`](../../docs/moon/roadmaps/second_mind_merge.md)
