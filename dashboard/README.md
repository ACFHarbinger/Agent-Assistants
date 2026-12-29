# dashboard/

The native dashboard: one Qt 6 Widgets shell (C++17) with two screen groups over one Python
control server (`control/`, default `http://127.0.0.1:8878`).

- **Agents** (Agent-Assistants): `ca-home`, `ca-chat`, `ca-memory`, `ca-graph`, `ca-journal`,
  `ca-topology`, `ca-overview`, `ca-ops`, `ca-tasks`, `ca-board`, `ca-schedule`, `ca-channels`,
  `ca-terminals`, `ca-settings`, `ca-orchestrate`, `whiteboard`. They call the `/ca/` routes
  (ADR 0004, `docs/planning/dashboard-migration.md`). Registration is in
  `dashboard/src/app/main_window_screens.cpp`.
- **Rogue Play** art, atlas, research, review, bench, cast, playtests and pipeline screens (groups
  Command & Telemetry, Art Review, Creation & Pipeline, Dataset & Models). They call Rogue Play's
  control routes.
- The **Server** screen belongs to both: it starts, attaches to and watches the control server.

`UPSTREAM.md` lists every file against Rogue Play's `dashboard/`. C++ keeps the `rp::dashboard`
namespace.

## Build and test

Needs CMake 3.22+, Ninja and Qt 6 (Widgets, Network). The Rogue Play screens use more where it is
installed: Multimedia and libmpv (Extract player), WebEngine (Bench Lab web panel), OpenGLWidgets
and Quick3D (Atlas 3D). A missing optional module leaves that part out.

```bash
cd dashboard
cmake --preset debug && cmake --build --preset debug
QT_QPA_PLATFORM=offscreen ctest --preset debug

# Qt-free core only
cmake --preset core-only && cmake --build --preset core-only
ctest --preset core-only
```

Tests start fake servers on free loopback ports only, never 8877 or 8878. Tests that need Rogue
Play's live data or a running Rogue Play server run against fixtures or skip with a message.
Every test program is also built with `test/support/no_live_control.cpp`, so a client that takes
its server from the environment gets a closed port and never the default control URL.
`BUILD.md` has the just recipes and the CI notes.

The icon set (`resources/icons/dashboard_icons.qrc`) is Rogue Play's `game/art/ui`, which lives in
the host repository. `cmake/DashboardIcons.cmake` finds it (`-DDASHBOARD_UI_ART_DIR`,
`$ROGUE_PLAY_HOST_ROOT/game/art/ui`, or `game/art/ui` above the dashboard) and leaves the icons
out when it is not there.

## Layout

Sources are under `src/` (includes are written from there: `core/...`, `net/...`, `ui/...`,
`screens/...`), tests under `test/`, demo programs under `demo/`.

- `src/core/screen.h`: the `rp::dashboard::Screen` interface for all screens.
- `src/core/`: Qt-free static library (`url_policy`, `auth`, `settings_store`, `server_config`,
  `nav_registry`, `ca_control`).
- `src/net/`: Qt `QNetworkAccessManager` loopback JSON/binary client matching
  `control/src/server/accounts.py`.
- `src/app/`: `MainWindow` (left nav, filter, themes, control health pill, persistent stacked
  screens, task tray, status bar), `ServerLauncher` (`python3 -m src.main serve` child process:
  start/stop/restart with the Server screen's launch options; attaches to a healthy control server
  already on the port instead of launching a second one; stopped on exit only if started by us),
  `LauncherServerControl`, `main.cpp`.
- `src/screens/server_path/`: the picker behind the browse button in path fields. It lists the
  control server's files, not this computer's, and needs an overseer account.
- `src/ui/`: widgets shared by screens: `frame/` (status strip, `LayoutStore`) and `data/`.
- `cmake/DashboardScreen.cmake`: the screen build helpers (`add_screen`, `add_screen_test`,
  `add_screen_demo`). `src/screens/CMakeLists.txt` lists the screens; the `atlas`, `extract` and
  `research` families have their own `CMakeLists.txt`. The Agents screens are at its end.
- `src/screens/server/`: the Server screen: launch form (host, default loopback; port;
  `--cpu-job-cap`; `--session-kind`), attach detection, `/health` state, PID, uptime, live log tail
  and the opt-in auto-start setting (`server.auto_start`, default off).
- `test/` mirrors `src/`. `dashboard_gui_smoke` covers the Rogue Play screens and the shell;
  `dashboard_ca_gui_smoke` covers the Agents group and control health;
  `dashboard_server_launcher_test` starts, attaches to, stops and restarts a fake control server
  (skips without python3).

## Run

```bash
build/debug/ca_dashboard --no-autostart
build/debug/ca_dashboard --screen server
QT_QPA_PLATFORM=offscreen build/debug/ca_dashboard --new-instance --no-autostart \
  --screenshot /path/to/shot.png
```

## Local accounts and References

On a normal launch, pick a name or type a new one and choose **Create Account**.
The password is optional. Only its salt and hash are kept in
`<root>/dashboard/local-accounts.json`. Closing the dialog cancels startup.
The window title shows the local operator. To sign in as another local operator,
close and reopen the dashboard or launch it with `--new-instance`.

The first account inherits the existing preferences, layout and Qt settings.
Subsequent accounts start with defaults. Each operator has a preference file
under `dashboard/preferences/accounts/` and a private `layout.ini` and `qt/`
directory under `dashboard/accounts/<name>/`. The server form and project
configuration remain shared. `--reset-layout` applies to the selected profile.

The first operator controls **Agents → Settings → Dashboard → Reference access**.
Grants are saved immediately. Collaborators start without access. A control
session with a partner role cannot grant or use access. These profiles organize
work on a shared desktop. They do not isolate files from the same OS user.

With access enabled, open **Dataset & Models → References** or launch
`build/debug/ca_dashboard --screen private_catalog`. A separate loopback service
opens the verified catalog once, when the screen is first shown, and keeps it open
while the dashboard runs; there is no lock timer, Relock or Unlock button, and
switching screens leaves drafts alone. If the key is unavailable, check the selected
drive and reopen the screen to retry. The key stays outside the profile.

The normal launch and the host's `just provenance::dashboard` use the same
account root and catalog lookup. `RP_PROVENANCE_HOME` takes precedence over
`~/RoguePlay-Data/provenance` and the mounted datasets drive. Set
`RP_PROVENANCE_PYTHON` to override the Python executable in the catalog's
virtual environment. A personal pilot with `--disposable` discards its
temporary login settings but still uses the selected catalog.

## Synthetic private catalog

In a Project Rogue Play checkout containing the synthetic catalog pilot, run `just provenance::dashboard-pilot` after building the shared dashboard. From this standalone checkout, set `ROGUE_PLAY_HOST_ROOT` to that host and run `python3 dashboard/tools/run_catalog_pilot.py`. Use `--dashboard` to select an existing build. This opens a fresh catalog with a disposable account on a temporary loopback service. Close the pilot to discard its saved edits.

Open **Dataset & Models → References** to review synthetic references and cards.
The general Provenance activity log is still available in its own screen.

On **References**, save comma-separated reviewed tags with the label and note. An italic entry has an unsaved draft. It stays available while you compare references in the same session. Use **Discard draft** to revert it. **Find similar** uses the saved tags and skips copies of the starting image.

On **Discovery**, choose **Add reviewed tag…** to see the vocabulary. Type or select one or more tags to rank matches. The score divides shared tags by all distinct tags across the search and result. For a side-by-side comparison, choose **Frost pattern study** under **Similar to**. Excluding **River Workshop** removes both Indigo entries because they share an image. Choose a card under **Hide passes for** to skip references it passed on and enable **Review on card**. Opening a match for review leaves the decision unchanged until you save.

For optional image comparison, follow the host's discovery setup in `docs/planning/provenance-db.md` and add `--hybrid` to the pilot launcher. The host computes the synthetic previews' features in a separate CPU process before the server starts. Select **Similar to** and enable **Hybrid ranking**. Adjust the relative weights of reviewed tags, DINOv2 and SigLIP. The comparison pane shows each score and its weight. Uncheck the box to compare with the original tag search. Ordinary launches never start the worker.

On **Curator cards → Review queue**, choose a card and filter its references by saved decision. Each row shows the saved reason. **Open review** also works for a passed reference hidden by the candidate filter. Switching cards or saving a different field keeps your unsaved decisions, attributions and pair distinctions in this session. Use **Revert edits** beside a field to restore its saved value. Drafts on every card last until the dashboard closes or the session ends.

## One control server, one port

The Server form sets the CA base URL for both screen groups. Its `server.port` setting
defaults to 8878. To use Rogue Play's old port 8877, set it in the form or environment.
The optional Rogue Play credit tab uses the separate connection described below.

- Data: `CA_HOME`, else `$ROGUE_PLAY_DATA/ca`, as `control/src/agents/paths.py`. The dashboard's
  settings, layout, accounts lookup and server PID file live in `<root>/dashboard/` and
  `<root>/control/`. The Rogue Play screens get `$ROGUE_PLAY_DATA` (default `~/RoguePlay-Data`) as
  their screen context root.
- Preferences (`src/core/settings_store`, typed by `src/core/preference_catalog`):
  `<root>/dashboard/preferences/device.json` for this machine and `preferences/accounts/<name>.json`
  per account (`local` without accounts). The first start after an upgrade copies the old
  `native_settings.json` into them, backs it and `layout.ini` up in `preferences/backup/`, and leaves
  the originals. Splitters and the last route stay in `layout.ini`. Settings > Dashboard edits the
  theme, text size and panels.
- Control: the Server screen runs `python3 -m src.main serve --host H --port P --cpu-job-cap C
  --session-kind K` in `<repo>/control` with `PYTHONPATH=.` and `CA_HOME=<root>`. The dashboard
  attaches only to a server whose `/health` returns `"service": "ca-control"`, or refuses with 401
  and the JSON error `authentication required` (control with accounts, on a network address or in an
  `ssh-forwarded` session: it is running and requires sign-in). Any other reply on the port is
  "port busy".
- Host: loopback by default. Any valid host is allowed; a non-loopback host shows a warning on the
  Server screen (bearer tokens travel over plain HTTP). The server still checks the Host header.
- Auth: once the control server has accounts (`<root>/control/accounts.json`, mode 0600), the
  dashboard also authenticates to control (see "Control server sign-in"). It never reads a token from that file.
- Environment: `CA_CONTROL_URL` (or Rogue Play's older `ROGUE_PLAY_CONTROL_URL`) pins the polled
  URL; the Server form then only controls what gets launched. `CA_REPO` names the repo; without it
  the dashboard looks for `control/src/agents/` above the working directory, then above the
  executable.
- QSettings and the single-instance socket use the `ca-dashboard` names.

## Control server sign-in

If the control server has accounts, it also verifies a token. Choose the server
account and paste its token when prompted. The badge shows the server identity
and role. Its menu switches server accounts or logs out. The local profile
stays active across those changes.

**Upgrading an install that already has accounts.** Earlier builds read the first overseer's
token from `accounts.json` themselves; now you paste it once. It was printed when the account
was created. If you did not keep it, `PYTHONPATH=. python3 -m src.main accounts add <name>`
(run in `control/`) prints a new one. That rotates the token: every other client still holding
the old one is signed out.

- The token is saved in the system keyring (service `agent-assistants-dashboard`, one entry per
  data root, local profile, server and account) and used again at the next start. "Log out" removes it; "Switch
  account" keeps it.
- A wrong token, a rotated one or a disabled account is refused. If it happens while the
  dashboard is open, the window closes and the chooser returns. Editing, enabling or disabling an
  account rotates its token.
- A token is sent only to the server (host and port) it was signed in to. Moving the dashboard to
  another one from the Server screen asks you to sign in there.
- Without a usable keyring the token is kept in memory only, and the chooser says why. There is
  deliberately no file fallback: a token in a plain file could be read by anything running as
  you. Building needs `qtkeychain-qt6-dev`; without it everything else works and nothing is
  saved. `CA_DASHBOARD_KEYRING=off` turns the keyring off.
- `CA_DASHBOARD_TOKEN` signs in without the chooser and is never saved, for automation. If the
  server is not answering yet, it is used as soon as it does. Setting it changes nothing while
  there are no accounts.
- Answers and tasks posted to the agent bus carry the signed-in account's name. Bus questions,
  answers, tasks and the project board need the overseer role; a partner is told so. An account name the bus cannot
  carry (over 32 characters, or starting with `_` or `-`) cannot post.
- Switching or logging out closes every screen (a server the dashboard started keeps running),
  and clears the screens' filters and sorts, cached pictures and the browser pane's storage. So
  does signing in as someone else than the last run, however it ended.
- What a person was working on is set aside under their name and comes back when they sign in
  again: unsaved review drafts and positions, saved search presets and Atlas views, the
  orchestration form, the Extract session and folder, the board and terminal workspaces, and the
  last screen. A local operator keeps the same theme, text size, window and
  panel preferences across control account switches.

## Rogue Play credit

Open **Agents → Operations → Rogue Play credit** to check the balance or plan an image
critique. Set `CA_RP_CREDIT_URL` to the origin of a server that serves Rogue Play's
`/credit/balance` and `/credit/critique` routes (the handlers are in Rogue Play's
`host/src/credit.py`) and `ROGUE_PLAY_DASHBOARD_TOKEN` to an overseer token for it
before launching the app. The other Operations tabs use the regular Agent-Assistants
connection. For a remote RP host, use its trusted HTTPS endpoint or a local tunnel.

Enter an image path **on the RP control machine** and a brief. Planning is free. Sending
the critique requires a separate confirmation and charges the shared RP budget.
Provider keys and usage records stay with the RP service.

## Re-pin

See `UPSTREAM.md`. `python3 tools/check_upstream_drift.py` (ctest `upstream_drift`) checks that the
files still kept verbatim match Rogue Play at the pin; it prints `skipped` and passes when the
Rogue Play repo (`RP_REPO`) or the pinned commit is not available.
