# Dependencies

Inventory of the live stack: a Qt 6 dashboard (`dashboard/`) over a Python
control service (`control/`), a Rust terminal client (`crates/tui/`), Python
MCP servers (`mcp/`), and the Android companions (`android/`). The Tauri 2 /
React / Rust hub crates were deleted in lane R2 (last at commit `fd1d01ee`).
See [ADR 0004](adr/0004-cpp-python-port.md) and [DEVELOPMENT.md](DEVELOPMENT.md).

Policy for adding or bumping a dependency is in
[DEPENDENCY_POLICY.md](DEPENDENCY_POLICY.md). Exact pins live in the manifests
named below; this page does not freeze versions.

---

## Python

| Manifest | Role |
| --- | --- |
| [`pyproject.toml`](../pyproject.toml) | Repo `uv` environment. `requires-python` is `>=3.11`. Default groups are `migration` and `dev`. |
| [`control/pyproject.toml`](../control/pyproject.toml) | Control package metadata. The HTTP server itself is standard library only. |
| `mcp/<name>/pyproject.toml` | One uv environment per MCP server (`mcp>=1.2,<2`). |

Root `migration` group (worker processes; `uv sync`):

| Package | Purpose |
| --- | --- |
| `keyring` | Credential entries |
| `tomli-w` | Writing `settings.toml` |
| `onnxruntime`, `tokenizers` | MiniLM vectors |
| `sqlite-vec` | `vec0` tables in `hub.db` |
| `pycozo[embedded]` | CozoDB knowledge store |

Root `dev` group: `pytest`, `PyYAML`, `jsonschema`, `pillow`, `hypothesis`,
`google-colab-cli` (on Python 3.12+), and `pycozo[embedded]`.

Control runtime dependencies are `jsonschema` and `PyYAML` (character
statistics run as a subprocess). Optional extras: `graph` (`pydantic`),
`cas` (`sympy`), `knowledge` (`pycozo[embedded]`).

---

## Dashboard (C++ / Qt 6)

`dashboard/` needs CMake 3.22+, Ninja and Qt 6 (Widgets, Network). Optional
modules, used when installed: Multimedia and libmpv, WebEngine, OpenGLWidgets
and Quick3D. See [dashboard/README.md](../dashboard/README.md).

---

## Terminal client (Cargo)

The only Rust crate left is [`crates/tui`](../crates/tui/Cargo.toml):
`ratatui`, `crossterm`, `anyhow`, `serde`, `serde_json`, `chrono`,
`portable-pty`. Dev dependency: `tempfile`.

---

## Android (Gradle)

Two independent projects:

| Companion | Directory | Talks to |
| --- | --- | --- |
| Remote Launcher | [`android/`](../android/README.md) | Control TCP listener on port 5555 |
| Rogue Play Remote | [`android/rogue-play/`](../android/rogue-play/README.md) | Control HTTP JSON on port 8878 |

The launcher (`android/app/build.gradle.kts`) uses Kotlin, Jetpack Compose,
Material 3, Navigation, Coroutines, Kotlin Serialization, Ktor network, and
BouncyCastle for CAS1. `minSdk` is 24; compile and target SDK are 37. JVM
target is 17.

---

## System requirements

| Tool | Purpose | Required |
| --- | --- | --- |
| Python 3.12+ | `control/`, Claude Channel bridge | Yes |
| uv | Worker `.venv` and MCP server environments | Yes |
| CMake, Ninja, Qt 6 | `dashboard/` | Yes, for the desktop app |
| Rust (stable) | `crates/tui` | For the TUI |
| JDK 17+ / Android Studio | `android/` | Optional |
| `ollama` | Local LLM inference | Optional |
| `opencode` | OpenCode CLI | Optional |
| `dsh` | DeepSeek Harness web app | Optional |
| `vibe` | Mistral Vibe CLI | Optional |

On Ubuntu the dashboard packages are in [DEVELOPMENT.md](DEVELOPMENT.md).

---

## Updating

```bash
just update                  # uv lock --upgrade && uv sync; cargo update -p tui
uv lock --upgrade && uv sync
cargo update -p tui
```

The remaining Cargo workspace is `crates/tui` (`Cargo.toml` at the repo root).

---

## License

This repository is AGPL-3.0. New dependencies must use a license compatible
with that, per [DEPENDENCY_POLICY.md](DEPENDENCY_POLICY.md).
