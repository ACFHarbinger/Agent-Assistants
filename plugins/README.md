# Plugins

Two kinds of folder live here:

- **Creative-tool bridges** (Blender, Krita, …) have no `plugin.json`. MCP servers talk to them.
- **Knowledge plugins** (this table) have a `plugin.json` whose `entry` is a Python module. The
  control service loads them (`control/src/agents/plugins/`). Bundled ones are discovered from
  this tree; user-installable copies live in `<CA_HOME>/plugins/<name>/`. Grants default to none.

| Plugin | Description |
| ------ | ----------- |
| [paper-importer](paper-importer/) | DOI or arXiv id → `#Paper` note. Metadata is fetched by the host from `api.crossref.org`, `doi.org` or `export.arxiv.org`. |
| [data-viz](data-viz/) | Charts CSV/JSON files attached to an `#Experiment` note (SVG + preview table) in `experiment-panel:data-viz`. |
| [example-data-viz](example-data-viz/) | Placeholder; superseded by `data-viz`. |

Grant permissions through `PUT /ca/plugins/{name}/grants`. Invoke with
`POST /ca/plugins/{name}/invoke`. Paper import also has
`POST /ca/plugins/paper-importer/import-paper`. See
[docs/moon/roadmaps/second_mind_merge.md](../docs/moon/roadmaps/second_mind_merge.md).
