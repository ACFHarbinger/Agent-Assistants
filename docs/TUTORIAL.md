# Tutorial

How to start the live Agent-Assistants stack and run a first task: the Qt 6
dashboard, CA control, the `ca` CLI, the TUI and the Android companion.
Install and build details are in [DEVELOPMENT.md](DEVELOPMENT.md). The
architecture is [ADR 0004](adr/0004-cpp-python-port.md).

The Tauri 2 / React 19 desktop window was deleted in lane R2. This page
describes the current dashboard and control service.

## 1. Install

```bash
git clone https://github.com/ACFHarbinger/Agent-Assistants.git
cd Agent-Assistants
uv sync
cp env/vars.env env/.env     # optional: API keys
```

You need Python 3.12+, CMake 3.22+, Ninja and Qt 6. Rust is only for the TUI.
See DEVELOPMENT.md for the Ubuntu packages and optional Android tools.

## 2. Start the dashboard and control

```bash
just start                   # build and launch the dashboard
just control                 # control alone on 127.0.0.1:8878
```

The dashboard's Server screen starts, attaches to and watches control. Data
lives in `CA_HOME`, else `$ROGUE_PLAY_DATA/ca`. Port 8877 belongs to Rogue
Play.

On a normal dashboard launch, pick a local operator name. That profile
organizes preferences on this desktop; it is not a control-server account.
Control accounts are created from `control/` as described in
[control/README.md](../control/README.md).

## 3. Use the Agents screens

The dashboard is one Qt 6 Widgets shell. The Agents group talks to control's
`/ca/` routes. Screens include Agents Home, chat, memory, journal, topology,
overview, ops, tasks, board, schedule, channels, terminals, settings and
orchestrate. The Server screen belongs to both Agent-Assistants and Rogue
Play.

Configure a workspace and at least one LLM provider before you launch a task.
Provider CLIs (Ollama, OpenCode, and the others listed in the root README)
must be on `$PATH`, or the matching API key must be in `env/.env`.

Custom prompts, rules and workflows still live in the workspace `.agent/`
tree (`prompts/`, `rules/`, `workflows/`).

## 4. CLI and TUI

```bash
# from control/
PYTHONPATH=. python3 -m src.agents.cli --help
just install-ca              # puts a `ca` launcher on ~/.local/bin

just tui                     # cargo run -p tui --bin ca-tui
```

Both clients call the same control routes as the dashboard.

## 5. Android companion

The Kotlin app in `android/` drives control's port 5555 listener. Set the
pairing token (`tool.tcp.auth_token` or `CA_TCP_AUTH_TOKEN`) before you
connect. Build and usage steps are in [android/README.md](../android/README.md).
If the phone cannot connect, see [TROUBLESHOOTING.md](TROUBLESHOOTING.md).

## 6. MCP servers

Creative-tool MCP servers live under `mcp/`, one folder per tool. The Claude
Channel bridge is `mcp/claude`. DEVELOPMENT.md names the files to change when
you add or edit a server.

## Next steps

- [ARCHITECTURE.md](ARCHITECTURE.md) for the live module boundaries
- [DEVELOPMENT.md](DEVELOPMENT.md) for where to make changes
- [SECURITY.md](SECURITY.md) for control, token and workspace rules
- [TESTING.md](TESTING.md) for the test suites
- [TROUBLESHOOTING.md](TROUBLESHOOTING.md) if a provider, the dashboard or
  port 5555 fails
