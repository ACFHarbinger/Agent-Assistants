# Security Policy

Security notes for the live Agent-Assistants stack: a Qt 6 dashboard over a
Python control service, with a Ratatui TUI, the `ca` CLI and an Android
companion. The architecture is [ADR 0004](adr/0004-cpp-python-port.md). Hosts,
accounts and the request gate are specified in
[control/README.md](../control/README.md). Setup is in
[DEVELOPMENT.md](DEVELOPMENT.md).

The Tauri 2 / React 19 / Rust app was deleted in lane R2 (last at commit
`fd1d01ee`). This page is a short current overview. The detailed request,
account and host rules live in `control/README.md`.

## Scope

This page covers:

- CA control (`control/`) and its HTTP routes
- The Qt dashboard, the TUI and the `ca` CLI as clients
- The port 5555 listener and the Android companion
- The optional A2A listener
- Workspace file tools, OS-tool execution and LLM provider calls

## Control HTTP

Control binds loopback by default on port 8878. A non-loopback host is refused
until an account exists, because with no accounts every caller acts as the
overseer. On a non-loopback host, bearer tokens travel over plain HTTP; the
server prints a warning at startup. TLS is a later option (ADR 0004).

Before any route runs, the request gate checks the `Host` header, same-origin
rules on mutating methods, and JSON body limits. CORS is sent only to origins
listed in `allowed_origins`. Both allow-lists are empty by default.

Roles are `OPEN`, `ANY` and `OVERSEER`. After the first account exists, every
route except `/health` and `POST /ca/clipper/clip` needs
`Authorization: Bearer <token>`. A route that changes state is `OVERSEER`
unless a plan row says otherwise. Access logs record who, when, what and
outcome, never tokens or bodies.

Create the first overseer with
`python3 -m src.main accounts bootstrap <name>` from `control/`. The accounts
store is mode 0600.

## Port 5555 and A2A

The Android companion talks to control's TCP listener on port 5555. A
connection starts unauthenticated. `Authenticate` checks the pairing token
(`tool.tcp.auth_token` in the vault, else `CA_TCP_AUTH_TOKEN`). An unset or
wrong token is rejected, the socket is closed, and the audit row
`tcp.auth_rejected` records peer and reason only. The token is never logged.
Traffic on this listener is plaintext JSON.

The A2A listener is off until `orchestration.a2a_enabled` is set and someone
starts it. It binds loopback unless told otherwise. Every JSON-RPC call needs
the same pairing token as a Bearer header. The public agent card carries only
agent names, descriptions and skill tags.

## Process and file controls

- LLM providers and OS tools are started with an explicit argument list.
  Control does not invoke a shell.
- Workspace file tools resolve every path against `work_dir`. Absolute paths,
  `..` and symlinks are refused. Model-directed appends and line edits are
  capped at 1 MiB. The written file is not executed.
- Resource reads stay under `.agent/`.
- API keys for cloud providers belong in `env/.env`, copied from
  `env/vars.env`, or in the secret vault. `env/.env` is not listed in
  `.gitignore`; do not commit it.

Agent replies may contain `[[ASK_USER]]`, `[[ASK_AGENT:RoleName]]` or
write-bridge markers. Those markers are control flow. Write-bridge paths
cannot leave the selected workspace. Inter-agent calls need user
authorization. Users can cancel a running task.

## Reporting vulnerabilities

1. Do not open a public GitHub issue for a security vulnerability.
2. Contact the maintainers privately through GitHub's security advisory
   feature.
3. Include a description and steps to reproduce.
4. Allow reasonable time for a fix before public disclosure.

## Contributor checklist

- [ ] No shell invocations (`sh -c`, `bash -c`, `cmd /c`)
- [ ] File paths are validated and stay inside the workspace
- [ ] User input is not interpolated into command arguments
- [ ] Tokens, API keys and request bodies are not logged
- [ ] New or changed routes declare the right role (`OPEN`, `ANY`, `OVERSEER`)
- [ ] Tests bind `127.0.0.1` port 0, never 8877, 8878 or 5555
