# Second-Mind merge

Agent-Assistants is the daily driver. Second-Mind capabilities land as Qt screens
and Python control-service features. CozoDB stays the knowledge store; this file
tracks each merge lane.

## Plugins and web clipper

**Lane:** plugin loader, reference plugins, Manifest V3 web clipper.

### Ported

| Second-Mind | Agent-Assistants |
| --- | --- |
| `frontend/src-tauri/src/plugins.rs` (discover, grants, read-only Datalog, paper notes) | `control/src/agents/plugins/` (`manifest.py`, `grants.py`, `datalog.py`, `paper.py`, `host.py`, `loader.py`) |
| `frontend/src-tauri/src/plugins/metadata.rs` | `control/src/agents/plugins/metadata.py` (https allow-list, recorded transport in tests) |
| `frontend/src-tauri/src/commands/plugins.rs` | `control/src/agents/routes/plugins.py` (`/ca/plugins`) |
| `frontend/src/plugins/permissions.ts` | `control/src/agents/plugins/permissions.py` |
| `plugins/paper-importer/` (JS worker) | `plugins/paper-importer/` (Python `importer.py` + the same recorded fixtures) |
| `plugins/data-viz/` | `plugins/data-viz/viz.py` |
| `plugins/example-data-viz/` | `plugins/example-data-viz/viz.py` |
| `frontend/src-tauri/src/clip_server.rs`, `vault/clip.rs`, `commands/clipper.rs` | `control/src/agents/clipper/` + `control/src/agents/routes/clipper.py` (`POST /ca/clipper/clip`) |
| `extensions/web-clipper/` | `extensions/web-clipper/` (posts to the control service, default port **8878**, path `/ca/clipper/clip`) |
| `schemas/029_web_clip.cozo` | `schemas/029_web_clip.cozo` (for the knowledge lane's Cozo migrator) |

User-installable plugins live in `<CA_HOME>/plugins/<name>/`. Bundled reference plugins
are discovered from the repo `plugins/` tree when they have a `plugin.json` (Blender /
Krita / … bridges do not, so they stay out of this loader). Grants default to none
and are stored in `<CA_HOME>/plugins/grants.json`.

The clipper is an **OPEN** control route: the extension is not a dashboard account.
It sends the bearer token in `<CA_HOME>/clipper.token`. Preview (`commit: false`)
does not write; `commit: true` files a `#WebClip` markdown note under
`<CA_HOME>/vault/clips/`.

Shared registration points touched additively:

- `control/src/agents/routes/plugins.py` and `clipper.py` (new families; auto-discovered)
- `control/src/server/handler.py` (clipper extension Origin/CORS exception; `Request.authorization`)
- `control/src/shared/request.py` (`authorization` field, default empty)
- `control/test/test_route_table.py` (OPEN set is `/health` and `/ca/clipper/clip`)

### Left

- **Cozo / vault lane:** `queryDatalog` and the live `web_clip` relation. This lane
  stubs notes as markdown under `<CA_HOME>/vault` and writes `web_clips.json` as a
  stand-in for schema 029. Swap `knowledge.FileVault` for pycozo in a worker.
- **Dashboard settings UI:** plugin grants and clipper token/port belong on the
  existing Settings screen (`dashboard/src/screens/ca_settings`), not a new screen.
  Control already serves `GET /ca/plugins`, `PUT /ca/plugins/{name}/grants`, and
  `GET /ca/clipper/status`.
- **UI slots in Qt:** `registerUISlot` stores HTML on the host. The research /
  editor screens should render `sidebar:bottom` (paper importer) and
  `experiment-panel:data-viz` when those lanes take it.
- **JS Web Worker sandbox:** plugins are Python modules loaded by the control
  service (native port). There is no Blob-URL worker.
- **Paper PDF intake / PaperShelf:** owned by the papers/library lane; this lane
  only creates `#Paper` notes from DOI/arXiv metadata.

### Tests

- `control/test/test_plugins_loader.py`
- `control/test/test_plugins_datalog.py`
- `control/test/test_plugins_metadata.py`
- `control/test/test_plugins_paper_importer.py`
- `control/test/test_plugins_data_viz.py`
- `control/test/test_plugins_routes.py`
- `control/test/test_clipper_extract.py`
- `control/test/test_clipper_routes.py`
- `control/test/test_request_gate.py` (extension Origin on `/ca/clipper/clip`)
