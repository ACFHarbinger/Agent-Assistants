# Files copied from Rogue Play

The dashboard is Rogue Play's `dashboard/` (the shell and all its screens) joined with the
Agent-Assistants Agents screens. Every file under `dashboard/` is listed below with one class:

- **verbatim**: byte-identical to RP at the pin. Change it only by re-pinning.
- **adapted**: an RP file that only this tree changed; the note says what and why.
- **merged**: an RP file both trees changed; the note says what each side contributed.
- **ca-only**: absent from RP at the pin.

`tools/check_upstream_drift.py` checks this list (ctest `upstream_drift`). It requires a row for
every file at the top of `dashboard/` and under `src/`, `test/`, `cmake/` and `tools/`; other
top-level directories (build trees, editor caches) are not looked at.

Pinned RP commit: `3f5c24db3c3fdcdf866b19837a9f73037ed10fc3`

The pin moved from `bc8fe2c141b25e55d7570cf352880074c91ecbfc` when the two trees were joined; files RP changed since then and this tree
did not are verbatim at the new pin.

| Path | Class | Notes |
| --- | --- | --- |
| `.clang-tidy` | verbatim | |
| `.gitignore` | verbatim | |
| `BUILD.md` | adapted | Executable is `ca_dashboard`; the just recipes belong to the host repository. |
| `CMakeLists.txt` | merged | Project `ca_dashboard` and executable `ca_dashboard` (RP: `rogue_play_dashboard`); RP's targets and tests, plus `ca_control.cpp`, `ca_control_tests`, `agents_qt`, `dashboard_ca_gui_smoke`, the `upstream_drift` tests, `cmake/DashboardIcons.cmake`; reminder status and taskbar overflow in `dashboard_core`; the launcher test skips with code 77. Qt Test drives the Extract sidebar navigation test. Also `preference_catalog.cpp` and `settings_store_tests`. Account sign-in sources and tests; optional Qt6Keychain. Lists the sibling sources of files split to stay at 500 lines or fewer. Every program built from `test/` also gets `test/support/no_live_control.cpp`, and its tests. Links `figure_lab_qt`. Tells `theme_tests` where the screen sources are. Adds `workflow_recipes.cpp`, the pipeline status strip and six tests (#594, #597, #599, #600). Adds contact-sheet triage and the ApiClient owner test (#612). Adds the ApiClient timeout test. Links `report_card_qt`. Links `bot_arena_qt` (#651). Links `time_log_qt` (#653). |
| `CMakePresets.json` | verbatim | |
| `README.md` | merged | Rewritten for the union: two screen groups, one control server and port, data roots, build and re-pin notes. Documents sign-in and the keyring. |
| `UPSTREAM.md` | ca-only | This list. |
| `cmake/DashboardIcons.cmake` | ca-only | Generates the icon qrc from the host repository's `game/art/ui` and leaves out what is not there. |
| `cmake/DashboardScreen.cmake` | verbatim | |
| `demo/atlas/buildings/demo_main.cpp` | adapted | Opens staged GLBs through the native viewer without loading fixtures or installed models. Waits for import before capturing a screenshot and reports save failures. |
| `src/app/account_badge.cpp` | ca-only | Header badge: who is signed in, switch account, log out. |
| `src/app/account_badge.hpp` | ca-only | |
| `src/app/account_session.cpp` | ca-only | Sign-in gate, switch, log out, rejected token, and what is cleared between accounts. |
| `src/app/account_session.hpp` | ca-only | |
| `src/app/command_palette_dialog.cpp` | adapted | Takes every colour and size from the theme of its window (the global stylesheet, `ui::theme_color`, `ui::theme_px`) in place of its own table for the old Velvet; the row delegate reads them when it paints, and the style draws the row. No theme name in the constructor. Opens larger at a larger text scale. |
| `src/app/command_palette_dialog.hpp` | adapted | The constructor takes no theme name. |
| `src/app/launcher_server_control.cpp` | adapted | Validates and applies launch options before restarting control. |
| `src/app/launcher_server_control.hpp` | adapted | Passes the requested launch options to restart. |
| `src/app/login_dialog.cpp` | ca-only | The account chooser. |
| `src/app/login_dialog.hpp` | ca-only | |
| `src/app/local_login_window.cpp` | ca-only | Machine account chooser: create, sign in, optional password. |
| `src/app/local_login_window.hpp` | ca-only | |
| `src/app/main.cpp` | merged | RP's `--video` and Extract hand-off plus CA app/org names, `--screenshot`, the dashboard root (`CA_HOME`, else `$ROGUE_PLAY_DATA/ca`), and the control URL from the form (default 8878) or `CA_CONTROL_URL` / `ROGUE_PLAY_CONTROL_URL`; drops RP's one-time `desk/` move. Starts control from the app checkout and gives screens the host checkout and art data directory before initial navigation. Signs in before the window exists and rebuilds it after a switch or log out (`app/account_session`). The log handler lives in `app/dashboard_logging`; the log level and log file come from the preferences, and Application Settings can ask for a relaunch, started after the single-instance socket has closed. Raises the image decode limit at startup (`app/image_limits`). |
| `src/app/application_settings.cpp` | ca-only | Opens the Application Settings window (one at a time). |
| `src/app/application_settings_appearance.cpp` | ca-only | Application Settings: the Appearance and Themes page. |
| `src/app/application_settings_dialog.cpp` | ca-only | Application Settings window: drafts, live preview, Update/Reload/Reset/Close, export, import and profiles. |
| `src/app/application_settings_dialog.hpp` | ca-only | |
| `src/app/application_settings_pages.cpp` | ca-only | Application Settings: Startup and Profiles, Screen defaults, Display and Media, Reset. |
| `src/app/application_settings_system.cpp` | ca-only | Application Settings: System and Logging, Shortcuts. |
| `src/app/background_canvas.cpp` | ca-only | The window's central widget: plain colour, or the chosen background image with fit, opacity and dimming. |
| `src/app/background_canvas.hpp` | ca-only | |
| `src/app/dashboard_logging.cpp` | ca-only | Log filters, the stderr handler (moved from `main.cpp`), log level and the optional rotating log file. |
| `src/app/dashboard_logging.hpp` | ca-only | |
| `src/app/image_limits.hpp` | ca-only | Raises Qt's image decode limit from 256 MB so large source art loads. |
| `src/app/main_window.cpp` | merged | RP's screens, status pills, task tray and Extract hand-off, plus the Agents screens (`ca-*`, `whiteboard`) in the `Agents` group; health recognised through `ca::is_control_health`; screen context gets `$ROGUE_PLAY_DATA` as `data_root` and the dashboard root as `ca_data_root`; neutral title and brand; reminder status pill (`GET /ca/reminders/status`, click toggles enabled). Screen context supplies the host checkout and both data roots on first activation. A hidden OpenGL widget keeps the native window stable when Extract first opens. Asks `can_leave()` before switching screens and applies theme, text size, sidebar and task tray changes published by the preference store. One header widget: the account badge. A window closing for another account leaves the owned server running; the bus pill is hidden from a role without the bus. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/app/main_window_activity.cpp` | ca-only | Definitions split out of `main_window.cpp`. |
| `src/app/main_window_commands.cpp` | ca-only | Definitions split out of `main_window.cpp`. |
| `src/app/main_window_desks.cpp` | ca-only | The sidebar's desk selector, the list a desk shows, and the walk over the sidebar's screens. |
| `src/app/main_window_detail.hpp` | ca-only | Helpers and private types split out of `main_window.cpp`. |
| `src/app/main_window_navigation.cpp` | ca-only | Definitions split out of `main_window.cpp`. |
| `src/app/main_window_screens.cpp` | ca-only | Definitions split out of `main_window.cpp`. Registers the report card screen (#553). Registers the Time Log screen (#653). |
| `src/app/main_window_session.cpp` | ca-only | Shutdown session capture and scoped startup restore (`off` / `current_tab` / `current_category` / `whole_app`). |
| `src/app/main_window_settings.cpp` | ca-only | Applies the preference rows Application Settings edits (appearance, background, shortcuts, log level) and its preview and batch hooks; clears Review's thumbnail cache for the Reset page. |
| `src/app/session_state.cpp` | ca-only | Atomic per-account session snapshot file I/O, JSON serialization, and scope helpers. |
| `src/app/session_state.hpp` | ca-only | Session restore scope enum, snapshot structs, and widget-tree capture/restore declarations. |
| `src/app/session_widget_state.cpp` | ca-only | Deterministic Qt widget-tree state capture and restore split out of `session_state.cpp`. |
| `src/app/server_launcher.cpp` | adapted | Sets `PYTHONPATH=.` exactly (an inherited value is dropped); passes `CA_HOME` (not `ROGUE_PLAY_DATA`) to the child; repo-root error text. The status line says when the server requires sign-in. The R1 options (`--cpu-job-cap`, `--session-kind`) are kept. |
| `src/app/main_window_status.cpp` | ca-only | Definitions split out of `main_window.cpp`. Refreshes global `PipelineStatusStrip` inside `refresh_status_bar()` (#600). |
| `src/app/main_window_ui.cpp` | ca-only | Definitions split out of `main_window.cpp`. Places `PipelineStatusStrip` above persistent status bar (#600). |
| `src/app/main_window.hpp` | adapted | The window constructor accepts the art data directory so the first screen receives it during construction (replaces main's `set_screen_data_root()`). `apply_theme` and `set_font_scale` take a `persist` flag. Application Settings hooks: theme preview and revert, settings batches, the background canvas, rebindable shortcuts and relaunch. Wires global `PipelineStatusStrip` accessor and member (#600). |
| `src/app/server_launcher.hpp` | merged | Default port 8878; comment describes the control server and its attach rule. |
| `src/app/shortcut_help_dialog.cpp` | adapted | Takes every colour and size from the theme of its window in place of its own table for the old Velvet: cards, key caps and headings are rules of the global stylesheet. No theme name in the constructor. Opens larger at a larger text scale. |
| `src/app/shortcut_help_dialog.hpp` | adapted | The constructor takes no theme name. |
| `src/app/single_instance.cpp` | adapted | Socket prefix `ca-dashboard-` so it never collides with an RP dashboard. |
| `src/app/single_instance.hpp` | verbatim | |
| `src/app/task_tray_widget.cpp` | adapted | Initializes panel child visibility from `collapsed_` and clamps `reposition()` top offset (UI-UPGRADE Phase 1). `move_header_to()` puts the toggle in the header bar and decides again whether the panel shows, so an empty tray is not left over the screen. |
| `src/app/task_tray_widget.hpp` | adapted | Defaults `collapsed_` to `true` so the Open Tasks tray starts collapsed (UI-UPGRADE Phase 1). |
| `src/core/account.cpp` | ca-only | Qt-free account helpers: `/health` identity, profile names, keyring keys. |
| `src/core/account.hpp` | ca-only | |
| `src/core/agent_colors.cpp` | verbatim | |
| `src/core/agent_colors.hpp` | verbatim | |
| `src/core/auth.cpp` | adapted | Reads the control server's store `<root>/control/accounts.json` (lane P2) and the `CA_DASHBOARD_TOKEN` override, not RP's `accounts/accounts.json` or `ROGUE_PLAY_DASHBOARD_TOKEN`: the merged control server has one store. No token is read from the store (a mode check only): the person signs in (`app/account_session`). |
| `src/core/auth.hpp` | adapted | Comment names the CA store path and `CA_DASHBOARD_TOKEN`. Adds `role`, filled from the server's answer after sign-in. |
| `src/core/ca_control.cpp` | ca-only | CA data root, the `/health` recogniser, HTTP reply framing for the port probe, and the control-URL choice that refuses port 8877. |
| `src/core/ca_control.hpp` | ca-only | CA port, service name, app/QSettings names, `CA_CONTROL_URL`, accounts store and token env var, home screen id. |
| `src/core/command_palette.cpp` | adapted | Adds Ctrl+, for Application Settings to the global shortcuts. Parses research runs and art sets into palette rows. |
| `src/core/command_palette.hpp` | adapted | Adds entity palette rows for a named run or set. |
| `src/core/contact_sheet_triage.cpp` | ca-only | Keyboard-first Keep/Hide/Uncertain/Bridge triage with a 20-step undo (#612). |
| `src/core/contact_sheet_triage.hpp` | ca-only | |
| `src/core/json/json.hpp` | verbatim | |
| `src/core/json/json_lite.hpp` | verbatim | |
| `src/core/json/json_util.cpp` | verbatim | |
| `src/core/json/json_util.hpp` | verbatim | |
| `src/core/layout_keys.cpp` | verbatim | |
| `src/core/layout_keys.hpp` | verbatim | |
| `src/core/local_account.cpp` | ca-only | Local account file, catalog key size check, per-account layout path. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/core/local_account_catalog.cpp` | ca-only | Definitions split out of `local_account.cpp`. |
| `src/core/local_account_detail.hpp` | ca-only | Helpers and private types split out of `local_account.cpp`. |
| `src/core/local_account.hpp` | ca-only | |
| `src/core/job_list.cpp` | ca-only | Rows for pipeline jobs, workbench runs and the generation queue, their order and the strip's one line. |
| `src/core/job_list.hpp` | ca-only | The list behind the job strip: what a row says, how it is stopped and which screen it opens. |
| `src/core/nav_desks.cpp` | ca-only | The six desks, the three screens pinned on top of each, and which desk shows after a screen is opened. Game Desk includes Time Log (#653). |
| `src/core/nav_desks.hpp` | ca-only | The sidebar's desks: the screens one kind of work needs, in working order. |
| `src/core/nav_registry.cpp` | merged | RP's four groups and descriptors plus the `Agents` group (`ca-home`) and the Server descriptor; `agents` alias opens `ca-home`; `home` stays `overview`. Adds the `figure_lab` descriptor (Figure Lab). Adds the `report_card` descriptor (#553). Adds the `time-log` descriptor (#653). |
| `src/core/nav_registry.hpp` | adapted | Alias comment. |
| `src/core/preference_catalog.cpp` | ca-only | The typed catalog of the dashboard's preferences: keys, scopes, types, defaults, validators. |
| `src/core/preference_catalog.hpp` | ca-only |  |
| `src/core/global_shortcuts.cpp` | ca-only | The rebindable global shortcuts and their default keys. |
| `src/core/global_shortcuts.hpp` | ca-only | |
| `src/core/settings_transfer.cpp` | ca-only | Settings export/import file: allowlist, all-or-none validation. |
| `src/core/settings_transfer.hpp` | ca-only | |
| `src/core/screen.h` | adapted | `ca_data_root` identifies the dashboard's own files, `data_root` identifies the art data, and `repo_root` identifies the host project for artwork, workflows and workspace defaults. `Screen::can_leave()` lets a screen with unsaved edits veto navigation. `ShortcutHint` may carry a rebind id. |
| `src/core/server_config.cpp` | merged | Keeps RP's R1 launch options and host rules. Finds the app via `CA_REPO` or the CA routes marker. Project files come from `ROGUE_PLAY_HOST_ROOT`, then an enclosing checkout with `game/project.godot` and `pipeline/`, then the standalone app checkout. The probe checks for `ca-control`, or control's 401 that asks for sign-in, and reads the framed HTTP body. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/core/selection_manifest.hpp` | ca-only | Canonical `rp.selection_manifest.v1` reader/writer mirrored from RP `pipeline/src/core/contracts/selection.hpp` (#589). Replaces C++20 defaulted `operator==` with explicit C++17 `operator==` so dashboard builds cleanly in C++17. |
| `src/core/server_config_hosts.cpp` | ca-only | Definitions split out of `server_config.cpp`. |
| `src/core/server_config.hpp` | merged | Declares host-project resolution alongside app checkout discovery. Exposes RP's R1 CPU cap, session kind and bind-host options with CA's default control port 8878. The probe result says when the server requires sign-in. |
| `src/core/settings_store.cpp` | adapted | Typed, scoped preferences: `preferences/device.json` and `preferences/accounts/<key>.json`, migration from the flat `native_settings.json`, merge on save for two instances, account switching and subscribers. RP's public API is unchanged. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/core/settings_store_values.cpp` | ca-only | Definitions split out of `settings_store.cpp`. |
| `src/core/settings_store.hpp` | adapted | See `settings_store.cpp`. |
| `src/core/reminder_status.cpp` | ca-only | Second-Mind ReminderStatus: parse GET /ca/reminders/status and format the status-bar pill. |
| `src/core/reminder_status.hpp` | ca-only |  |
| `src/core/status_bar_model.cpp` | adapted | Include held accelerator indices when deriving device status. |
| `src/core/status_bar_model.hpp` | adapted | Include held accelerator indices when deriving device status. |
| `src/core/taskbar_overflow.cpp` | ca-only | Second-Mind taskbar overflow math for strips. |
| `src/core/taskbar_overflow.hpp` | ca-only |  |
| `src/core/theme.cpp` | merged | RP's theme plus `QCheckBox` and `QCheckBox::indicator` rules (without them an unchecked box is invisible on Velvet and Obsidian). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/core/theme_detail.hpp` | ca-only | Helpers and private types split out of `theme.cpp`. |
| `src/core/theme_metrics.cpp` | ca-only | `resolved_metrics()`: text sizes, spacing, control padding, corners and the focus width for one set of theme options. |
| `src/core/theme_metrics.hpp` | ca-only | The size names and what each follows (text scale, density, corner choice). |
| `src/core/theme_palette.cpp` | ca-only | `resolved_palette()`: a theme's colours after a person's choices. Split out of `theme_stylesheet.cpp`. |
| `src/core/theme_qss_controls.cpp` | ca-only | First half of the application stylesheet's text. Split out of `theme_stylesheet.cpp`. |
| `src/core/theme_qss_shell.cpp` | ca-only | Second half of the application stylesheet's text. Split out of `theme_stylesheet.cpp`. |
| `src/core/theme_stylesheet.cpp` | ca-only | `stylesheet_for_theme()`: sizes, the two halves of the text and the rules for a person's own choices. Split out of `theme.cpp`. |
| `src/core/theme_settings.cpp` | ca-only | ThemeOptions to and from the `ui.*` preference rows. |
| `src/core/theme_settings.hpp` | ca-only | |
| `src/core/theme.hpp` | adapted | Theme options include accent, density and contrast controls, per-theme colour overrides, corner radius, font family and a background image; the default theme is `velvet` (the catalog default). Also the strength of a status colour washed behind a table row. |
| `src/core/url_policy.cpp` | merged | RP's R1 URL policy (any valid host); default control URL is port 8878; `CA_CONTROL_URL` is read before `ROGUE_PLAY_CONTROL_URL`. |
| `src/core/url_policy.hpp` | merged | Default control URL and port 8878 (RP: 8877); comments. |
| `src/net/account_probe.cpp` | ca-only | Asks `/health` whose a token is, on a client of its own. |
| `src/net/account_probe.hpp` | ca-only | |
| `src/net/api_client.cpp` | adapted | Private provenance requests bypass and evict disk cache entries, disable cookies and omit private details from errors. A signed-in session replaces the resolved one; a rejected token, or a move to another server, raises `session_rejected` (the token is dropped before anything is sent there); a partner's refused `/bus/` or `/board/` call says why. `get_json` and `post_json` accept an owner so a closed screen drops the reply. Default requests and `get_to_device` use a 30 s transfer timeout. |
| `src/net/api_client.hpp` | adapted | Documents port 8878 and gives the network manager the client lifetime. Adds `set_session`, `watch_session` and `session_rejected`. Adds owner overloads for `get_json` and `post_json`. `ApiRequest::timeout_ms` defaults to 30000; 0 remains an explicit no-timeout for held routes. |
| `src/net/api_link.hpp` | adapted | A widget's own client (none shared, as in tests) honours `CA_CONTROL_URL` instead of always dialling the default port. |
| `src/net/token_store.cpp` | ca-only | System keyring through QtKeychain, else memory; never a file. |
| `src/net/token_store.hpp` | ca-only | |
| `src/screens/CMakeLists.txt` | merged | RP's screens, then the Agents screens (`agents`, `ca_*`, `whiteboard`) and their shell links; the icon qrc is generated by `cmake/DashboardIcons.cmake`. Lists the sibling sources of files split to stay at 500 lines or fewer. The Agents screens are in `agents_screens.cmake`. Includes `figure_lab/`. Registers the stitch pan labeler sources and tests. Registers the Agent Traces sources and tests on the telemetry screen. Registers Dataset findings, verdict and review-timer sources (#60). Registers Review bulk sources (#541). Registers the report card screen (#553). Registers the bot arena screen and tests (#651). Registers the hand-written lore editor screen and tests (#649). Registers the daily sketch screen and tests (#655). Registers the Time Log screen and tests (#653). |
| `src/screens/agents_screens.cmake` | ca-only | Targets of the Agents screens, split out of `CMakeLists.txt`; included in its scope. |
| `src/screens/agents/ca_home_core.cpp` | ca-only | Planned Agents screens and `/health` description. |
| `src/screens/agents/ca_home_core.hpp` | ca-only |  |
| `src/screens/agents/ca_home_screen.cpp` | ca-only | Agents Home: CA control health and the live Agents screens. |
| `src/screens/agents/ca_home_screen.hpp` | ca-only |  |
| `src/screens/agents/register.cpp` | ca-only |  |
| `src/screens/agents/register.hpp` | ca-only |  |
| `src/screens/atlas/CMakeLists.txt` | adapted | Finds the host repository holding `game/data` (`-DRP_ATLAS_REPO_ROOT`, `$ROGUE_PLAY_HOST_ROOT`, or a parent directory) instead of assuming it is the parent of `dashboard/`; the tests that read it skip (77) when it is missing. Adds scene_plots to atlas_scene_core, atlas_scene_plots_core_tests, and the repo define for the scene GUI smoke test. Supplies the host path to the Atlas shell map test. The lore index fixture comes from this repository's `control/`, not the host's. Lists the sibling sources of files split to stay at 500 lines or fewer. Adds `scene_lod` to atlas_scene_core and links the scene viewport to atlas_shell_core for `host_repo_root`. |
| `src/screens/atlas/buildings/README.md` | adapted | Adds the Plots section. Takes RP `4e26919ed`'s note on the six procedural landmarks. The LOD section describes the rule shared with the game. |
| `src/screens/atlas/buildings/atlas_building_mesh.cpp` | adapted | Reads quantized positions and optionally decodes compressed cast meshes with the local meshoptimizer library. |
| `src/screens/atlas/buildings/atlas_building_mesh_info.cpp` | ca-only | Definitions split out of `atlas_building_mesh.cpp`. |
| `src/screens/atlas/buildings/atlas_building_mesh.hpp` | adapted | Declares `lod_start_distances`, the switch distances as numbers. |
| `src/screens/atlas/buildings/atlas_building_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/buildings/atlas_building_model_camera.cpp` | ca-only | Definitions split out of `atlas_building_model.cpp`. |
| `src/screens/atlas/buildings/atlas_building_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_building_model.cpp`. |
| `src/screens/atlas/buildings/atlas_building_model_gltf.cpp` | ca-only | Definitions split out of `atlas_building_model.cpp`. |
| `src/screens/atlas/buildings/atlas_building_model_test_glb.cpp` | ca-only | Definitions split out of `atlas_building_model.cpp`. |
| `src/screens/atlas/buildings/atlas_building_model.hpp` | verbatim | |
| `src/screens/atlas/buildings/atlas_building_viewer.cpp` | adapted | Split into sibling files. Interrupt camera motion on input and preserve model state on reselection. |
| `src/screens/atlas/buildings/atlas_building_viewer_detail.hpp` | ca-only | Helpers and private types split out of `atlas_building_viewer.cpp`. |
| `src/screens/atlas/buildings/atlas_building_viewer_panels.cpp` | ca-only | Split from the viewer. Shows draft source names and accessible card text. Uses the full triangle count and lets the runtime frame large scenes when the CPU preview covers only part of the mesh. |
| `src/screens/atlas/buildings/atlas_building_viewer_ui.cpp` | ca-only | Split from the viewer. Lists manifest folders under RP_ATLAS_MODELS_DIR so unplaced collections can be opened on demand. |
| `src/screens/atlas/buildings/atlas_building_viewer_window.cpp` | ca-only | Split from the viewer. Keeps the collection selector in sync with the override root and active catalog. |
| `src/screens/atlas/buildings/atlas_building_viewer.hpp` | adapted | Declares the staged collection selector and refresh helper for browsing models without a world-map entry. |
| `src/screens/atlas/buildings/atlas_buildings.qrc` | verbatim | |
| `src/screens/atlas/buildings/qml/AtlasBuildingViewer3D.qml` | verbatim | |
| `src/screens/atlas/common/atlas_data_colors.hpp` | ca-only | The colours that carry the Atlas's data, in one Qt-free table. First in it: the three sets of confidence colours (chips, avatar rims, map pins), as they were. |
| `src/screens/atlas/common/atlas_data_colors_qt.hpp` | ca-only | The same colours as a `QColor` or the text a stylesheet takes. |
| `src/screens/atlas/common/atlas_style.hpp` | ca-only | Resolve palette and size tokens in Atlas controls when the window theme changes. |
| `src/screens/atlas/common/atlas_json.hpp` | verbatim | |
| `src/screens/atlas/common/atlas_today.hpp` | ca-only | The day the Atlas takes for today; a test or a capture sets it so day counts, date buttons and dated export names do not move with the clock. |
| `src/screens/atlas/graph/atlas_graph_model.cpp` | verbatim | |
| `src/screens/atlas/graph/atlas_graph_model.hpp` | verbatim | |
| `src/screens/atlas/graph/atlas_graph_path.cpp` | verbatim | |
| `src/screens/atlas/graph/atlas_graph_path.hpp` | verbatim | |
| `src/screens/atlas/graph/atlas_graph_widget.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/graph/atlas_graph_widget_paint.cpp` | ca-only | Definitions split out of `atlas_graph_widget.cpp`. |
| `src/screens/atlas/graph/atlas_graph_widget.hpp` | verbatim | |
| `src/screens/atlas/graph3d/atlas_graph_3d.qrc` | verbatim | |
| `src/screens/atlas/graph3d/atlas_graph_3d_geometry.cpp` | verbatim | |
| `src/screens/atlas/graph3d/atlas_graph_3d_geometry.hpp` | verbatim | |
| `src/screens/atlas/graph3d/atlas_graph_3d_model.cpp` | adapted | Split the camera into a sibling file. Space the relationship nodes for larger rosters and resolve valid map links. |
| `src/screens/atlas/graph3d/atlas_graph_3d_model_camera.cpp` | ca-only | Definitions split out of `atlas_graph_3d_model.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_graph_3d_model.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_model.hpp` | verbatim | |
| `src/screens/atlas/graph3d/atlas_graph_3d_window.cpp` | adapted | Split into sibling files. Sync Atlas controls and show the selected portrait and map destination availability. |
| `src/screens/atlas/graph3d/atlas_graph_3d_window_controller.cpp` | ca-only | Definitions split out of `atlas_graph_3d_window.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_window_detail.hpp` | ca-only | Helpers and private types split out of `atlas_graph_3d_window.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_window_portraits.cpp` | ca-only | Definitions split out of `atlas_graph_3d_window.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_window_ui.cpp` | ca-only | Definitions split out of `atlas_graph_3d_window.cpp`. |
| `src/screens/atlas/graph3d/atlas_graph_3d_window.hpp` | adapted | Holds the search field shared with the Atlas filter. |
| `src/screens/atlas/graph3d/qml/AtlasGraph3D.qml` | adapted | Use the Atlas palette for the graph background and overlays. |
| `src/screens/atlas/map/atlas_change_highlight.cpp` | verbatim | |
| `src/screens/atlas/map/atlas_change_highlight.hpp` | verbatim | |
| `src/screens/atlas/map/atlas_map_widget.cpp` | adapted | Building icons fall back to the bare landmark PNGs: models override root, repo game/art/models/atlas, then the data dir (@2x first). Shows a waiting state until plate metadata arrives. A missing plate invalidates pending loads and displays the cause with any known dimensions and hash. Split into sibling files to keep each .cpp at 500 lines or fewer; the building-layer and legend statements of `render_export_snapshot` moved into private static members. |
| `src/screens/atlas/map/atlas_map_widget_assets.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_camera.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_detail.hpp` | ca-only | Helpers and private types split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_export.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_export_layers.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_input.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_paint.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_paint_hover.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_paint_pins.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget_state.cpp` | ca-only | Definitions split out of `atlas_map_widget.cpp`. |
| `src/screens/atlas/map/atlas_map_widget.hpp` | adapted | Header comment names the icon lookup order. Adds a way to report an unavailable plate and excludes in-progress loads from the valid image state. Declares the private parts of `render_export_snapshot`. |
| `src/screens/atlas/map/atlas_model.cpp` | adapted | Adds building_sprite_rel_path_repo / _repo_2x. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/map/atlas_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_model.cpp`. |
| `src/screens/atlas/map/atlas_model_layout.cpp` | ca-only | Definitions split out of `atlas_model.cpp`. |
| `src/screens/atlas/map/atlas_model_parse.cpp` | ca-only | Definitions split out of `atlas_model.cpp`. |
| `src/screens/atlas/map/atlas_model_view.cpp` | ca-only | Definitions split out of `atlas_model.cpp`. |
| `src/screens/atlas/map/atlas_model.hpp` | adapted | Declares the repo icon paths and their lookup order. |
| `src/screens/atlas/scene/scene_lod.cpp` | ca-only | The building LOD rule shared with the game: reads the host's `building_lod.json`, applies the return band, zoom floor and missing-file fallback. |
| `src/screens/atlas/scene/scene_lod.hpp` | ca-only | Declares the shared building LOD rule and the level kept per building. |
| `src/screens/atlas/scene/scene_models.cpp` | adapted | The alignment tolerance and buried part come from the LOD rule shared with the game. |
| `src/screens/atlas/scene/scene_models.hpp` | adapted | `resolve_site_model` and `lod_bounds_line_up` take the LOD rule shared with the game; the tolerance constants moved to `scene_lod.hpp`. |
| `src/screens/atlas/scene/scene_nav_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/scene/scene_nav_model_camera.cpp` | ca-only | Definitions split out of `scene_nav_model.cpp`. |
| `src/screens/atlas/scene/scene_nav_model_detail.hpp` | ca-only | Helpers and private types split out of `scene_nav_model.cpp`. |
| `src/screens/atlas/scene/scene_nav_model.hpp` | verbatim | |
| `src/screens/atlas/scene/scene_placement.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. The LOD choice moved to `scene_lod.cpp`; the ground helpers take `max_buried_frac`. |
| `src/screens/atlas/scene/scene_placement_detail.hpp` | ca-only | Helpers and private types split out of `scene_placement.cpp`. |
| `src/screens/atlas/scene/scene_placement_framing.cpp` | ca-only | Definitions split out of `scene_placement.cpp`. |
| `src/screens/atlas/scene/scene_placement_surroundings.cpp` | ca-only | Definitions split out of `scene_placement.cpp`. |
| `src/screens/atlas/scene/scene_placement.hpp` | adapted | The LOD choice moved to `scene_lod.hpp`; the ground helpers take `max_buried_frac`. |
| `src/screens/atlas/scene/scene_plots.cpp` | ca-only | |
| `src/screens/atlas/scene/scene_plots.hpp` | ca-only | |
| `src/screens/atlas/scene/scene_viewport.cpp` | adapted | Codex plots: discovery per relayout, ground fallback, plot-ground layout, Billboard/Landmark/Plot tiers, streaming within the triangle budget, HUD plot line. Split into sibling files to keep each .cpp at 500 lines or fewer; the sky, grid and horizon statements of `paintEvent` moved into the private member `paint_backdrop`. A deep link starts without kept building levels. |
| `src/screens/atlas/scene/scene_viewport_detail.hpp` | ca-only | Helpers and private types split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_hud.cpp` | ca-only | Definitions split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_input.cpp` | ca-only | Definitions split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_layout.cpp` | ca-only | Definitions split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_overlays.cpp` | ca-only | Definitions split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_paint.cpp` | ca-only | Definitions split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport_paint_detail.hpp` | ca-only | Helpers and private types split out of `scene_viewport.cpp`. |
| `src/screens/atlas/scene/scene_viewport.hpp` | adapted | Plot accessors, plots override root, plot and billboard state. Declares the private `paint_backdrop`. Keeps the LOD rule shared with the game and each building's level. |
| `src/screens/atlas/shell/atlas_cast_export.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_cast_export_dialog.cpp` | ca-only | Definitions split out of `atlas_cast_export.cpp`. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_cast_export_render.cpp` | ca-only | Definitions split out of `atlas_cast_export.cpp`. |
| `src/screens/atlas/shell/atlas_cast_export.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_cast_export_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_cast_export_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_changes_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_changes_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_changes_model.cpp`. |
| `src/screens/atlas/shell/atlas_changes_model_format.cpp` | ca-only | Definitions split out of `atlas_changes_model.cpp`. |
| `src/screens/atlas/shell/atlas_changes_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_changes_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_changes_panel_cards.cpp` | ca-only | Definitions split out of `atlas_changes_panel.cpp`. |
| `src/screens/atlas/shell/atlas_changes_panel_detail.hpp` | ca-only | Helpers and private types split out of `atlas_changes_panel.cpp`. |
| `src/screens/atlas/shell/atlas_changes_panel_filters.cpp` | ca-only | Definitions split out of `atlas_changes_panel.cpp`. |
| `src/screens/atlas/shell/atlas_changes_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_char_sheet_export.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_char_sheet_export_detail.hpp` | ca-only | Helpers and private types split out of `atlas_char_sheet_export.cpp`. |
| `src/screens/atlas/shell/atlas_char_sheet_export_render.cpp` | ca-only | Definitions split out of `atlas_char_sheet_export.cpp`. |
| `src/screens/atlas/shell/atlas_char_sheet_export.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_char_sheet_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_char_sheet_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_commit_diff_dialog.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_commit_diff_dialog_files.cpp` | ca-only | Definitions split out of `atlas_commit_diff_dialog.cpp`. |
| `src/screens/atlas/shell/atlas_commit_diff_dialog.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_commit_diff_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_commit_diff_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_completeness_card.cpp` | adapted | Follow the active window theme and text size. |
| `src/screens/atlas/shell/atlas_completeness_card.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_completeness_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_completeness_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_completeness_model.cpp`. |
| `src/screens/atlas/shell/atlas_completeness_model_ranking.cpp` | ca-only | Definitions split out of `atlas_completeness_model.cpp`. |
| `src/screens/atlas/shell/atlas_completeness_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_concordance_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_concordance_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_connection_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_connection_panel_detail.hpp` | ca-only | Helpers and private types split out of `atlas_connection_panel.cpp`. |
| `src/screens/atlas/shell/atlas_connection_panel_render.cpp` | ca-only | Definitions split out of `atlas_connection_panel.cpp`. |
| `src/screens/atlas/shell/atlas_connection_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_decisions_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_decisions_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_decisions_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_decisions_panel_cards.cpp` | ca-only | Definitions split out of `atlas_decisions_panel.cpp`. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_decisions_panel_detail.hpp` | ca-only | Helpers and private types split out of `atlas_decisions_panel.cpp`. |
| `src/screens/atlas/shell/atlas_decisions_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_docs_health_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_docs_health_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_docs_health_panel.cpp` | adapted | Follow the active window theme and text size. |
| `src/screens/atlas/shell/atlas_docs_health_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_index_model.cpp` | adapted | Find the host world map from a nested dashboard submodule or an explicit host checkout. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/shell/atlas_index_model_detail.hpp` | ca-only | Helpers and private types split out of `atlas_index_model.cpp`. |
| `src/screens/atlas/shell/atlas_index_model_display.cpp` | ca-only | Definitions split out of `atlas_index_model.cpp`. |
| `src/screens/atlas/shell/atlas_index_model_queries.cpp` | ca-only | Definitions split out of `atlas_index_model.cpp`. |
| `src/screens/atlas/shell/atlas_index_model.hpp` | adapted | Declare host_repo_root for host-relative Atlas data access. |
| `src/screens/atlas/shell/atlas_mentions_section.cpp` | adapted | Follow the active window theme and text size. |
| `src/screens/atlas/shell/atlas_mentions_section.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_open_questions_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_open_questions_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_open_questions_panel.cpp` | adapted | Its reference day comes from `atlas::today()` (`common/atlas_today.hpp`), not the system clock directly. |
| `src/screens/atlas/shell/atlas_open_questions_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_retired_names_model.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_retired_names_model.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_retired_names_panel.cpp` | adapted | Follow the active window theme and text size. |
| `src/screens/atlas/shell/atlas_retired_names_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_saved_views.cpp` | verbatim | |
| `src/screens/atlas/shell/atlas_saved_views.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_saved_views_panel.cpp` | adapted | Follow the active window theme and text size. |
| `src/screens/atlas/shell/atlas_saved_views_panel.hpp` | verbatim | |
| `src/screens/atlas/shell/atlas_screen.cpp` | adapted | Loads the indexed plate from the host checkout, reports missing or invalid paths, and clears stale map data when the index cannot supply a model. Split into sibling files to keep each .cpp at 500 lines or fewer; `build_ui` and `refresh_inspector` are divided into private member functions that hold their statements unchanged. |
| `src/screens/atlas/shell/atlas_screen_build.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_build_header.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_build_inspector.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_build_tabs.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_commands.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_detail.hpp` | ca-only | Helpers and private types split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_feeds.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_index.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_inspector.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_inspector_character.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_lists.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_screen_navigation.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_saved_views.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_sources.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. |
| `src/screens/atlas/shell/atlas_screen_tools.cpp` | ca-only | Definitions split out of `atlas_screen.cpp`. Today comes from `atlas::today()`. |
| `src/screens/atlas/shell/atlas_screen.hpp` | adapted | Adds the Timeline drawer tab. Declares the private parts of `build_ui` and `refresh_inspector`. |
| `src/screens/atlas/shell/atlas_timeline_model.cpp` | ca-only | Backstory timeline tab: parser and search for `/lore/timeline`. |
| `src/screens/atlas/shell/atlas_timeline_model.hpp` | ca-only | |
| `src/screens/atlas/shell/atlas_timeline_panel.cpp` | ca-only | Backstory timeline tab in the Atlas drawer. |
| `src/screens/atlas/shell/atlas_timeline_panel.hpp` | ca-only | |
| `src/screens/atlas/shell/register.cpp` | verbatim | |
| `src/screens/atlas/shell/register.hpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_poster_export.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/tiles/atlas_poster_export_dialog.cpp` | ca-only | Definitions split out of `atlas_poster_export.cpp`. Today comes from `atlas::today()`. |
| `src/screens/atlas/tiles/atlas_poster_export.hpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_poster_model.cpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_poster_model.hpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_tiles_model.cpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_tiles_model.hpp` | verbatim | |
| `src/screens/atlas/tiles/atlas_tiles_widget.cpp` | adapted | Invalidating the plate also invalidates pending tile builds so an older image cannot repopulate the overlay. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/atlas/tiles/atlas_tiles_widget_pyramid.cpp` | ca-only | Definitions split out of `atlas_tiles_widget.cpp`. |
| `src/screens/atlas/tiles/atlas_tiles_widget.hpp` | verbatim | |
| `src/screens/bench_review/bench_review_model.cpp` | adapted | Parses unified diffs and locks the selected line before revealing a drill answer (#646). |
| `src/screens/bench_review/bench_review_model.hpp` | adapted | Defines drill lines, attempts and scores. |
| `src/screens/bench_review/bench_review_screen.cpp` | adapted | Displays the diff, accepts a guess and reveals the planted issue. |
| `src/screens/bench_review/bench_review_screen.hpp` | adapted | Declares drill controls and state. |
| `src/screens/bench_review/register.cpp` | verbatim | |
| `src/screens/bench_review/register.hpp` | verbatim | |
| `src/screens/bot_arena/bot_arena_model.cpp` | ca-only | HITL bot arena (#651): catalog and match parsing. |
| `src/screens/bot_arena/bot_arena_model.hpp` | ca-only | HITL bot arena (#651). |
| `src/screens/bot_arena/bot_arena_screen.cpp` | ca-only | HITL bot arena (#651): load Cross's player file and show the match. |
| `src/screens/bot_arena/bot_arena_screen.hpp` | ca-only | HITL bot arena (#651). |
| `src/screens/bot_arena/register.cpp` | ca-only | HITL bot arena (#651). |
| `src/screens/bot_arena/register.hpp` | ca-only | HITL bot arena (#651). |
| `src/screens/blind/README.md` | verbatim | |
| `src/screens/blind/best_of_four_compare.cpp` | ca-only | Best-of-four compare view: blink, swipe, difference, linked zoom and pan, native-pixel loupe. |
| `src/screens/blind/best_of_four_compare.hpp` | ca-only |  |
| `src/screens/blind/best_of_four_model.cpp` | adapted | Parses the win reasons a logged pick offers and builds the `POST /blind4/reasons` body. |
| `src/screens/blind/best_of_four_model.hpp` | adapted | Declares the win-reason parser and request body. |
| `src/screens/blind/best_of_four_widget.cpp` | adapted | View box for the compare modes, pick keys 1 to 4 and 0, and optional win-reason chips after a logged pick. |
| `src/screens/blind/best_of_four_widget.hpp` | adapted | Members for the compare view, pick keys and win-reason chips. |
| `src/screens/blind/blind_model.cpp` | adapted | Bind review choices to the displayed image digest and track character fit separately. |
| `src/screens/blind/blind_model.hpp` | adapted | Bind review choices to the displayed image digest and track character fit separately. |
| `src/screens/blind/blind_screen.cpp` | adapted | Binds choices to the displayed digest and tracks character fit. Adds native-size inspection, cursor zoom and panning. Confluence pairs offer optional identity, wardrobe, cel edge and pose or placement comparisons after the overall choice. |
| `src/screens/blind/blind_screen.hpp` | adapted | Separates session and image request state so navigating pairs preserves saves. Holds draft recovery, the inspection canvas, target hint and optional comparison controls. |
| `src/screens/blind/register.cpp` | verbatim | |
| `src/screens/blind/register.hpp` | verbatim | |
| `src/screens/bus/bus_model.cpp` | adapted | Resolve question recipients, count unanswered requests for Cross and pick the newest. |
| `src/screens/bus/bus_model.hpp` | adapted | Expose the question recipient flag and waiting-question helpers. |
| `src/screens/bus/bus_row_style.cpp` | verbatim | |
| `src/screens/bus/bus_row_style.hpp` | verbatim | |
| `src/screens/bus/bus_screen.cpp` | adapted | A 403 on the claims read shows the reason without the "start the server" hint or Retry. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/bus/bus_screen_views.cpp` | ca-only | Definitions split out of `bus_screen.cpp`. |
| `src/screens/bus/bus_screen.hpp` | adapted | Expose question focus, push refresh and waiting-count signals to the shell. |
| `src/screens/bus/kanban_board.cpp` | adapted | Its gaps follow the density. |
| `src/screens/bus/kanban_board.hpp` | verbatim | |
| `src/screens/bus/kanban_model.cpp` | verbatim | |
| `src/screens/bus/kanban_model.hpp` | verbatim | |
| `src/screens/bus/register.cpp` | verbatim | |
| `src/screens/bus/register.hpp` | verbatim | |
| `src/screens/ca_board/ca_board_core.cpp` | ca-only | ProjectBoard and BranchList parsing, counts, filters, request bodies. |
| `src/screens/ca_board/ca_board_core.hpp` | ca-only |  |
| `src/screens/ca_board/ca_board_screen.cpp` | ca-only | The `ca-board` screen (lane S2): Board and Branches tabs. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_board/ca_board_screen_detail.hpp` | ca-only | Helpers and private types split out of `ca_board_screen.cpp`. |
| `src/screens/ca_board/ca_board_screen_ui.cpp` | ca-only | Definitions split out of `ca_board_screen.cpp`. |
| `src/screens/ca_board/ca_board_screen.hpp` | ca-only |  |
| `src/screens/ca_board/register.cpp` | ca-only |  |
| `src/screens/ca_board/register.hpp` | ca-only |  |
| `src/screens/ca_channels/ca_channels_core.cpp` | ca-only | Channel and post parsing, thread replies, paths and the create body. |
| `src/screens/ca_channels/ca_channels_core.hpp` | ca-only |  |
| `src/screens/ca_channels/ca_channels_screen.cpp` | ca-only | The `ca-channels` screen (lane S2). |
| `src/screens/ca_channels/ca_channels_screen.hpp` | ca-only |  |
| `src/screens/ca_channels/register.cpp` | ca-only |  |
| `src/screens/ca_channels/register.hpp` | ca-only |  |
| `src/screens/ca_chat/ca_chat_core.cpp` | ca-only | Lane S1: channel filtering, dedupe, unread counts, chat request bodies. |
| `src/screens/ca_chat/ca_chat_core.hpp` | ca-only |  |
| `src/screens/ca_chat/ca_chat_screen.cpp` | ca-only | Lane S1: the `ca-chat` screen. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_chat/ca_chat_screen_ui.cpp` | ca-only | Definitions split out of `ca_chat_screen.cpp`. |
| `src/screens/ca_chat/ca_chat_screen.hpp` | ca-only |  |
| `src/screens/ca_chat/register.cpp` | ca-only |  |
| `src/screens/ca_chat/register.hpp` | ca-only |  |
| `src/screens/ca_graph/ca_graph_core.cpp` | ca-only | Second-Mind knowledge graph: parse `/ca/knowledge` replies, map onto MemoryGraphView. |
| `src/screens/ca_graph/ca_graph_core.hpp` | ca-only |  |
| `src/screens/ca_graph/ca_graph_screen.cpp` | ca-only | The `ca-graph` screen. |
| `src/screens/ca_graph/ca_graph_screen.hpp` | ca-only |  |
| `src/screens/ca_graph/register.cpp` | ca-only |  |
| `src/screens/ca_graph/register.hpp` | ca-only |  |
| `src/screens/ca_journal/ca_journal_core.cpp` | ca-only | Lane S1: audit event parsing and review rules, journal append body. |
| `src/screens/ca_journal/ca_journal_core.hpp` | ca-only |  |
| `src/screens/ca_journal/ca_journal_screen.cpp` | ca-only | Lane S1: the `ca-journal` screen. |
| `src/screens/ca_journal/ca_journal_screen.hpp` | ca-only |  |
| `src/screens/ca_journal/register.cpp` | ca-only |  |
| `src/screens/ca_journal/register.hpp` | ca-only |  |
| `src/screens/ca_memory/ca_memory_core.cpp` | ca-only | Lane S1: memory parsing, search paths, graph layout. |
| `src/screens/ca_memory/ca_memory_core.hpp` | ca-only |  |
| `src/screens/ca_memory/ca_memory_screen.cpp` | ca-only | Lane S1: the `ca-memory` screen. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_memory/ca_memory_screen_detail.hpp` | ca-only | Helpers and private types split out of `ca_memory_screen.cpp`. |
| `src/screens/ca_memory/ca_memory_screen_ui.cpp` | ca-only | Definitions split out of `ca_memory_screen.cpp`. |
| `src/screens/ca_memory/ca_memory_screen.hpp` | ca-only |  |
| `src/screens/ca_memory/memory_graph_view.cpp` | ca-only | Lane S1: the QGraphicsView memory graph. |
| `src/screens/ca_memory/memory_graph_view.hpp` | ca-only |  |
| `src/screens/ca_memory/register.cpp` | ca-only |  |
| `src/screens/ca_memory/register.hpp` | ca-only |  |
| `src/screens/ca_ops/ca_ops_core.cpp` | ca-only | Lane S2: `ca-ops` parsers, tones, bodies and paths (System, Usage, Tools, Wakes, Scorecard). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_ops/ca_ops_core_detail.hpp` | ca-only | Helpers and private types split out of `ca_ops_core.cpp`. |
| `src/screens/ca_ops/ca_ops_core_wakes_scorecard.cpp` | ca-only | Definitions split out of `ca_ops_core.cpp`. |
| `src/screens/ca_ops/ca_ops_core.hpp` | ca-only |  |
| `src/screens/ca_ops/ca_ops_scorecard.cpp` | ca-only | Scorecard tab. |
| `src/screens/ca_ops/ca_ops_screen.cpp` | ca-only | The `ca-ops` screen and its tab switching. |
| `src/screens/ca_ops/ca_ops_screen.hpp` | ca-only |  |
| `src/screens/ca_ops/ca_ops_system.cpp` | ca-only | Tab base and System tab. |
| `src/screens/ca_ops/ca_ops_tabs.hpp` | ca-only |  |
| `src/screens/ca_ops/ca_ops_tools.cpp` | ca-only | Tools tab (creative tools, external MCP, MCP client). |
| `src/screens/ca_ops/ca_ops_usage.cpp` | ca-only | Usage tab (budgets, quotas, health). |
| `src/screens/ca_ops/ca_ops_wakes.cpp` | ca-only | Wakes tab. |
| `src/screens/ca_ops/register.cpp` | ca-only |  |
| `src/screens/ca_ops/register.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/ca_orchestrate_approvals.cpp` | ca-only | OS tool proposals (port of `osToolProposal.ts`), gated tasks and wakes, oversight roles. |
| `src/screens/ca_orchestrate/ca_orchestrate_approvals.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/ca_orchestrate_core.cpp` | ca-only | Run form and body, `/ca/events` cursor, run session, harness and llama.cpp parsing. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_orchestrate/ca_orchestrate_core_detail.hpp` | ca-only | Helpers and private types split out of `ca_orchestrate_core.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_core_harness.cpp` | ca-only | Definitions split out of `ca_orchestrate_core.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_core.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/ca_orchestrate_dialogs.cpp` | ca-only | TaskTab, ApprovalPanel and OsToolApprovalModal as non-modal dialogs. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_orchestrate/ca_orchestrate_dialogs_approval.cpp` | ca-only | Definitions split out of `ca_orchestrate_dialogs.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_dialogs_detail.hpp` | ca-only | Helpers and private types split out of `ca_orchestrate_dialogs.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_dialogs.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/ca_orchestrate_remote.cpp` | ca-only | Listener, endpoint link/health and Telegram/Discord remote routes and parsing. |
| `src/screens/ca_orchestrate/ca_orchestrate_remote.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/ca_orchestrate_screen.cpp` | ca-only | The `ca-orchestrate` screen (lane S3): React Orchestrate -> Setup & Config and Remote. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen_approvals.cpp` | ca-only | Definitions split out of `ca_orchestrate_screen.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen_detail.hpp` | ca-only | Helpers and private types split out of `ca_orchestrate_screen.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen_layout.cpp` | ca-only | Definitions split out of `ca_orchestrate_screen.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen_remote.cpp` | ca-only | Definitions split out of `ca_orchestrate_screen.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen_runs.cpp` | ca-only | Definitions split out of `ca_orchestrate_screen.cpp`. |
| `src/screens/ca_orchestrate/ca_orchestrate_screen.hpp` | ca-only |  |
| `src/screens/ca_orchestrate/register.cpp` | ca-only |  |
| `src/screens/ca_orchestrate/register.hpp` | ca-only |  |
| `src/screens/ca_overview/ca_api_transport.hpp` | ca-only | Lane S2: the CA screens' transport over `ApiClient`. |
| `src/screens/ca_overview/ca_common.cpp` | ca-only | Lane S2: shared reply, JSON and number helpers. |
| `src/screens/ca_overview/ca_common.hpp` | ca-only |  |
| `src/screens/ca_overview/ca_overview_core.cpp` | ca-only | Lane S2: `ca-overview` parsers and view model. |
| `src/screens/ca_overview/ca_overview_core.hpp` | ca-only |  |
| `src/screens/ca_overview/ca_overview_screen.cpp` | ca-only | The `ca-overview` screen (overview, timeline, activity). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_overview/ca_overview_screen_layout.cpp` | ca-only | Definitions split out of `ca_overview_screen.cpp`. |
| `src/screens/ca_overview/ca_overview_screen_visuals.cpp` | ca-only | Definitions split out of `ca_overview_screen.cpp`. |
| `src/screens/ca_overview/ca_overview_screen.hpp` | ca-only |  |
| `src/screens/ca_overview/ca_tone.hpp` | ca-only | Tone to theme colour. |
| `src/screens/ca_overview/ca_widgets.hpp` | ca-only | Shared card and table builders. |
| `src/screens/ca_overview/register.cpp` | ca-only |  |
| `src/screens/ca_overview/register.hpp` | ca-only |  |
| `src/screens/ca_schedule/ca_schedule_core.cpp` | ca-only | Scheduled goal, trigger and tick parsing, labels, create and install bodies. |
| `src/screens/ca_schedule/ca_schedule_core.hpp` | ca-only |  |
| `src/screens/ca_schedule/ca_schedule_screen.cpp` | ca-only | The `ca-schedule` screen (lane S2). |
| `src/screens/ca_schedule/ca_schedule_screen.hpp` | ca-only |  |
| `src/screens/ca_schedule/planner_calendar.cpp` | ca-only | Second-Mind calendar window parser for GET `/ca/planner/calendar` on ca-schedule. |
| `src/screens/ca_schedule/planner_calendar.hpp` | ca-only |  |
| `src/screens/ca_schedule/register.cpp` | ca-only |  |
| `src/screens/ca_schedule/register.hpp` | ca-only |  |
| `src/screens/ca_settings/ca_settings_agents.cpp` | ca-only | Agents & harnesses tab. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_settings/ca_settings_agents_detail.hpp` | ca-only | Helpers and private types split out of `ca_settings_agents.cpp`. |
| `src/screens/ca_settings/ca_settings_agents_harnesses.cpp` | ca-only | Definitions split out of `ca_settings_agents.cpp`. |
| `src/screens/ca_settings/ca_settings_base.cpp` | ca-only | Tab base; General, Workspace, Memory and Diagnostics tabs. |
| `src/screens/ca_settings/ca_settings_core.cpp` | ca-only | Lane S3: `ca-settings` parsers, request bodies, React checks and texts (React's 11 tabs and Dashboard). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_settings/ca_settings_core_admin.cpp` | ca-only | Definitions split out of `ca_settings_core.cpp`. |
| `src/screens/ca_settings/ca_settings_core_detail.hpp` | ca-only | Helpers and private types split out of `ca_settings_core.cpp`. |
| `src/screens/ca_settings/ca_settings_core_orchestration.cpp` | ca-only | Definitions split out of `ca_settings_core.cpp`. |
| `src/screens/ca_settings/ca_settings_core.hpp` | ca-only |  |
| `src/screens/ca_settings/ca_settings_credentials.cpp` | ca-only | Credentials tab (write-only values). |
| `src/screens/ca_settings/ca_settings_dashboard.cpp` | ca-only | Dashboard tab: the dashboard's own preferences with save, discard, reset to default and reload. |
| `src/screens/ca_settings/ca_settings_danger.cpp` | ca-only | Danger zone (typed confirmation). |
| `src/screens/ca_settings/ca_settings_mcp.cpp` | ca-only | Creative Tools and External MCP tabs. |
| `src/screens/ca_settings/ca_settings_orchestration.cpp` | ca-only | Orchestration tab. |
| `src/screens/ca_settings/ca_settings_screen.cpp` | ca-only | The `ca-settings` screen: header, scope, tab list, audit drawer. |
| `src/screens/ca_settings/ca_settings_screen.hpp` | ca-only |  |
| `src/screens/ca_settings/ca_settings_sync.cpp` | ca-only | Sync tab. |
| `src/screens/ca_settings/ca_settings_tabs.hpp` | ca-only |  |
| `src/screens/ca_settings/ca_settings_widgets.hpp` | ca-only | Theme pills, segments and field rows for the settings tabs. |
| `src/screens/ca_settings/register.cpp` | ca-only |  |
| `src/screens/ca_settings/register.hpp` | ca-only |  |
| `src/screens/ca_tasks/ca_reply.cpp` | ca-only | Failed-reply text (403 names the overseer) and JSON field reads, shared by the S2 screens. |
| `src/screens/ca_tasks/ca_reply.hpp` | ca-only |  |
| `src/screens/ca_tasks/ca_tasks_core.cpp` | ca-only | Task and timeline parsing, stages, allowed actions, request bodies. |
| `src/screens/ca_tasks/ca_tasks_core.hpp` | ca-only |  |
| `src/screens/ca_tasks/ca_tasks_screen.cpp` | ca-only | The `ca-tasks` screen (lane S2). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_tasks/ca_tasks_screen_detail.hpp` | ca-only | Helpers and private types split out of `ca_tasks_screen.cpp`. |
| `src/screens/ca_tasks/ca_tasks_screen_ui.cpp` | ca-only | Definitions split out of `ca_tasks_screen.cpp`. |
| `src/screens/ca_tasks/ca_tasks_screen.hpp` | ca-only |  |
| `src/screens/ca_tasks/ca_widgets.hpp` | ca-only | Banner, status pill and stat tile shared by the S2 screens. |
| `src/screens/ca_tasks/planner_items.cpp` | ca-only | Second-Mind work-item parser for GET `/ca/planner/items` on ca-tasks. |
| `src/screens/ca_tasks/planner_items.hpp` | ca-only |  |
| `src/screens/ca_tasks/register.cpp` | ca-only |  |
| `src/screens/ca_tasks/register.hpp` | ca-only |  |
| `src/screens/ca_terminals/browser_pane.cpp` | ca-only | The grid's browser pane as a QWebEngineView (port of `src-tauri/src/browser_pane.rs`). |
| `src/screens/ca_terminals/browser_pane.hpp` | ca-only |  |
| `src/screens/ca_terminals/browser_policy.cpp` | ca-only | Browser pane URL rules (port of `browser_pane.rs`: public https only), injectable. |
| `src/screens/ca_terminals/browser_policy.hpp` | ca-only |  |
| `src/screens/ca_terminals/ca_terminals_screen.cpp` | ca-only | The `ca-terminals` screen (lane S4): React Orchestrate -> Terminal Grid. |
| `src/screens/ca_terminals/ca_terminals_screen.hpp` | ca-only |  |
| `src/screens/ca_terminals/grid_layout.cpp` | ca-only | Port of React `layoutTree.ts`, `gridConstants.ts` and `browserUrl.ts`. |
| `src/screens/ca_terminals/grid_layout.hpp` | ca-only |  |
| `src/screens/ca_terminals/grid_panes.cpp` | ca-only | Grid canvas: panes placed from the layout tree, splitters, drag to move or swap. |
| `src/screens/ca_terminals/grid_panes.hpp` | ca-only |  |
| `src/screens/ca_terminals/pty_hub.cpp` | ca-only | QSocketNotifier and exit polling over `pty_session`. |
| `src/screens/ca_terminals/pty_hub.hpp` | ca-only |  |
| `src/screens/ca_terminals/pty_session.cpp` | ca-only | Qt-free PTY sessions (port of `src-tauri/src/pty.rs`): openpty/fork, resize, kill, exit status. |
| `src/screens/ca_terminals/pty_session.hpp` | ca-only |  |
| `src/screens/ca_terminals/register.cpp` | ca-only |  |
| `src/screens/ca_terminals/register.hpp` | ca-only |  |
| `src/screens/ca_terminals/terminal_grid_model.cpp` | ca-only | Grid state and the CA control calls (relaunch, presence, layouts, llama.cpp). Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_terminals/terminal_grid_model_panes.cpp` | ca-only | Definitions split out of `terminal_grid_model.cpp`. |
| `src/screens/ca_terminals/terminal_grid_model.hpp` | ca-only |  |
| `src/screens/ca_terminals/terminal_screen.cpp` | ca-only | libvterm (MIT) screen wrapper: cells, scrollback, keys. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_terminals/terminal_screen_style.cpp` | ca-only | Definitions split out of `terminal_screen.cpp`. |
| `src/screens/ca_terminals/terminal_screen.hpp` | ca-only |  |
| `src/screens/ca_terminals/terminal_view.cpp` | ca-only | Paints a terminal pane with QPainter; keys to the PTY. |
| `src/screens/ca_terminals/terminal_view.hpp` | ca-only |  |
| `src/screens/ca_terminals/web_harness.cpp` | ca-only | Official `dsh` web-app start/stop bodies and session parse (`/ca/harness/web/*`). |
| `src/screens/ca_terminals/web_harness.hpp` | ca-only |  |
| `src/screens/ca_topology/ca_topology_screen.cpp` | ca-only | The `ca-topology` screen (lane S5): the React Orion 3D collaboration view. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_topology/ca_topology_screen_canvas.cpp` | ca-only | Definitions split out of `ca_topology_screen.cpp`. |
| `src/screens/ca_topology/ca_topology_screen_detail.hpp` | ca-only | Helpers and private types split out of `ca_topology_screen.cpp`. |
| `src/screens/ca_topology/ca_topology_screen.hpp` | ca-only |  |
| `src/screens/ca_topology/register.cpp` | ca-only |  |
| `src/screens/ca_topology/register.hpp` | ca-only |  |
| `src/screens/ca_topology/topology_canvas.cpp` | ca-only | One QPainter routine; a QOpenGLWidget host when the platform renders it, else a QWidget host. |
| `src/screens/ca_topology/topology_canvas.hpp` | ca-only |  |
| `src/screens/ca_topology/topology_core.cpp` | ca-only | Qt-free graph, ring layout, camera and picking. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/ca_topology/topology_core_camera.cpp` | ca-only | Definitions split out of `topology_core.cpp`. |
| `src/screens/ca_topology/topology_core_detail.hpp` | ca-only | Helpers and private types split out of `topology_core.cpp`. |
| `src/screens/ca_topology/topology_core_graph.cpp` | ca-only | Definitions split out of `topology_core.cpp`. |
| `src/screens/ca_topology/topology_core.hpp` | ca-only |  |
| `src/screens/ballots/ballots_model.cpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). |
| `src/screens/ballots/ballots_model.hpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). |
| `src/screens/ballots/ballots_screen.cpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). Adds answer-first ballots and side-by-side comparison (#642). |
| `src/screens/ballots/ballots_screen.hpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). |
| `src/screens/ballots/register.cpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). |
| `src/screens/ballots/register.hpp` | ca-only | Native Ballot & Review Hub (UI-OVERHAUL-02 / #637). |
| `src/screens/caption_review/caption_review_editor.cpp` | ca-only | Native caption review. |
| `src/screens/caption_review/caption_review_model.cpp` | ca-only | Native caption review. |
| `src/screens/caption_review/caption_review_model.hpp` | ca-only | Native caption review. |
| `src/screens/caption_review/caption_review_screen.cpp` | ca-only | Native caption review. |
| `src/screens/caption_review/caption_review_screen.hpp` | ca-only | Native caption review. |
| `src/screens/caption_review/member_gallery.cpp` | ca-only | Native caption review. |
| `src/screens/caption_review/member_gallery.hpp` | ca-only | Native caption review. |
| `src/screens/caption_review/register.cpp` | ca-only | Native caption review. |
| `src/screens/caption_review/register.hpp` | ca-only | Native caption review. |
| `src/screens/cast/cast_bar_chart.cpp` | verbatim | |
| `src/screens/cast/cast_card_editor_view.cpp` | ca-only | Card Editor tab: schema-driven form over one character card. |
| `src/screens/cast/cast_card_editor_view.hpp` | ca-only | |
| `src/screens/cast/cast_characters_view.cpp` | adapted | Apparent-age and true-age views, taken from RP dd4a8cef0 (after the pin) unchanged. |
| `src/screens/cast/cast_characters_view.hpp` | verbatim | |
| `src/screens/cast/cast_chart.cpp` | verbatim | |
| `src/screens/cast/cast_chart.hpp` | verbatim | |
| `src/screens/cast/cast_charts.hpp` | verbatim | |
| `src/screens/cast/cast_designer_view.cpp` | adapted | Brief matcher lists, session pairwise picks, and M4 notes. |
| `src/screens/cast/cast_designer_view.hpp` | adapted | Brief matcher lists, session pairwise picks, and M4 notes. |
| `src/screens/cast/cast_detail_parse.cpp` | adapted | Reads radar and card-change drift from `/cast` replies. |
| `src/screens/cast/cast_fetch.cpp` | adapted | Requests for the Card Editor tab (list, document, diff, save). |
| `src/screens/cast/cast_health_view.cpp` | adapted | Card-change drift table and M4 notes. |
| `src/screens/cast/cast_health_view.hpp` | adapted | Card-change drift table and M4 notes. |
| `src/screens/cast/cast_lookalikes_view.cpp` | adapted | Radar overlay tab. |
| `src/screens/cast/cast_lookalikes_view.hpp` | adapted | Radar overlay tab. |
| `src/screens/cast/cast_matrix_chart.cpp` | verbatim | |
| `src/screens/cast/cast_model.cpp` | adapted | Apparent-age and true-age views, plus M4 library notes. |
| `src/screens/cast/cast_model.hpp` | adapted | Parsers for trait map, representation, radar and drift. |
| `src/screens/cast/cast_overview_view.cpp` | adapted | Trait map date control, explore dial, and catalog count note. |
| `src/screens/cast/cast_overview_view.hpp` | adapted | Trait map date control, explore dial, and catalog count note. |
| `src/screens/cast/cast_parse_common.hpp` | verbatim | |
| `src/screens/cast/cast_profile_panel.cpp` | adapted | Opens the selected character in Studio. |
| `src/screens/cast/cast_profile_panel.hpp` | adapted | Opens the profile's character in Figure Lab. |
| `src/screens/cast/cast_radar.cpp` | ca-only | Cast radar overlay of a character and her look-alikes. |
| `src/screens/cast/cast_radar.hpp` | ca-only | |
| `src/screens/cast/cast_relations_view.cpp` | verbatim | |
| `src/screens/cast/cast_relations_view.hpp` | verbatim | |
| `src/screens/cast/cast_reply.cpp` | verbatim | |
| `src/screens/cast/cast_reply.hpp` | verbatim | |
| `src/screens/cast/cast_scatter_chart.cpp` | verbatim | |
| `src/screens/cast/cast_screen.cpp` | adapted | Card Editor tab. Opens the profile's character in Figure Lab. Restores the selected Cast view. |
| `src/screens/cast/cast_screen.hpp` | adapted | Card Editor tab. Opens the profile's character in Figure Lab. |
| `src/screens/cast/cast_squads_view.cpp` | verbatim | |
| `src/screens/cast/cast_squads_view.hpp` | verbatim | |
| `src/screens/cast/cast_theme.cpp` | verbatim | |
| `src/screens/cast/cast_theme.hpp` | verbatim | |
| `src/screens/cast/cast_trait_map.cpp` | ca-only | Trait map with hollow rings for partial cards. |
| `src/screens/cast/cast_trait_map.hpp` | ca-only | |
| `src/screens/cast/cast_types.hpp` | adapted | Apparent-age and true-age views, plus M4 library types. |
| `src/screens/cast/cast_view_base.hpp` | verbatim | |
| `src/screens/cast/cast_widgets.cpp` | adapted | LastColumnWrap shrinks earlier columns (even mid-word) so the last column stays on screen when wrapping spare is not enough, and uses table width when the offscreen viewport is 0. |
| `src/screens/cast/cast_widgets.hpp` | verbatim | |
| `src/screens/cast/register.cpp` | adapted | Card Editor tab and Studio links for a selected character or lineup. |
| `src/screens/cast/register.hpp` | verbatim | |
| `src/screens/crawl/README.md` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `src/screens/crawl/crawl_model.cpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `src/screens/crawl/crawl_model.hpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `src/screens/crawl/crawl_screen.cpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `src/screens/crawl/crawl_screen_preview.cpp` | ca-only | The query preview: locked rules, local catalog count and the effective query. |
| `src/screens/crawl/crawl_screen.hpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `src/screens/crawl/register.cpp` | verbatim | |
| `src/screens/crawl/register.hpp` | verbatim | |
| `src/screens/credit/credit_panel.cpp` | ca-only | Absent at the pin. Imported verbatim from RP `393ef3e9c` for API-1; CA supplies the RP connection. |
| `src/screens/credit/credit_panel.hpp` | ca-only | Absent at the pin. Imported verbatim from RP `393ef3e9c` alongside its implementation. |
| `src/screens/curate/README.md` | adapted | Describes the widget files and what a reload keeps. |
| `src/screens/curate/curate_model.cpp` | adapted | Reads per-area coverage (kept, rejected, unreviewed) and prints one summary line per area. |
| `src/screens/curate/curate_model.hpp` | adapted | Per-area coverage fields of the diversity reply. |
| `src/screens/curate/curate_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Every return to the screen reloads; a preview on its way is not requested again; a late reply does not reopen a set that was left. Main buttons have object names; Export keeps the width of its text. |
| `src/screens/curate/curate_screen_actions.cpp` | ca-only | Definitions split out of `curate_screen.cpp`. |
| `src/screens/curate/curate_screen_drafts.cpp` | ca-only | Keeps the selected image, scroll position and unsaved caption, tags and rating across reloads. |
| `src/screens/curate/curate_screen.hpp` | adapted | Expose linked art selection in the Curate editor. Per-image drafts of unsaved text. |
| `src/screens/curate/register.cpp` | verbatim | |
| `src/screens/curate/register.hpp` | verbatim | |
| `src/screens/daily_sketch/daily_sketch_model.cpp` | ca-only | Daily sketch store parser, timer text, and saved-image path (#655). |
| `src/screens/daily_sketch/daily_sketch_model.hpp` | ca-only | |
| `src/screens/daily_sketch/daily_sketch_screen.cpp` | ca-only | Timed prompt, canvas, and gallery of drawings Cross saved (#655). |
| `src/screens/daily_sketch/daily_sketch_screen.hpp` | ca-only | |
| `src/screens/daily_sketch/register.cpp` | ca-only | |
| `src/screens/daily_sketch/register.hpp` | ca-only | |
| `src/screens/dataset/README.md` | verbatim | |
| `src/screens/dataset/dataset_aids.cpp` | ca-only | Findings cards from set warnings, verdict history and review-time store (#60). |
| `src/screens/dataset/dataset_aids.hpp` | ca-only | |
| `src/screens/dataset/dataset_model.cpp` | adapted | Parses exact dataset version `id` alongside `dataset` (#599). |
| `src/screens/dataset/dataset_model.hpp` | adapted | Adds `CatalogStats::id` for exact dataset version binding (#599). |
| `src/screens/dataset/dataset_screen.cpp` | adapted | Adds monotonic request sequence + exact `id` binding to drop stale out-of-order completions and handles `on_activated` params (#599). Loads set findings and the edit-verdict loop (#60). |
| `src/screens/dataset/dataset_screen.hpp` | adapted | Declares `begin_stats_request` / `apply_stats_json_for_request` and dataset id helpers (#599). Declares findings, verdict and review-timer helpers (#60). |
| `src/screens/dataset/dataset_screen_aids.cpp` | ca-only | Dataset findings cards, verdict buttons and passive review timer (#60). |
| `src/screens/dataset/register.cpp` | verbatim | |
| `src/screens/dataset/register.hpp` | verbatim | |
| `src/screens/drafts/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/drafts/drafts_model.cpp` | verbatim | |
| `src/screens/drafts/drafts_model.hpp` | verbatim | |
| `src/screens/drafts/drafts_screen.cpp` | verbatim | |
| `src/screens/drafts/drafts_screen.hpp` | verbatim | |
| `src/screens/economy/README.md` | verbatim | |
| `src/screens/economy/economy_model.cpp` | adapted | Builds draft and evaluation requests and computes a local card balance preview (#643). |
| `src/screens/economy/economy_model.hpp` | adapted | Defines draft, catalogue and balance result types. |
| `src/screens/economy/economy_screen.cpp` | adapted | Adds the card designer with balance feedback and draft saving. |
| `src/screens/economy/economy_screen.hpp` | adapted | Declares designer controls and draft state. |
| `src/screens/economy/register.cpp` | verbatim | |
| `src/screens/economy/register.hpp` | verbatim | |
| `src/screens/editor/README.md` | adapted | Document the Notes tab and the vault routes used by the shared editor. |
| `src/screens/editor/editor_model.cpp` | adapted | Parse vault notes, wiki links, math spans and backlinks and construct vault requests. |
| `src/screens/editor/editor_model.hpp` | adapted | Expose note, link and math types and the vault request helpers. |
| `src/screens/editor/editor_screen.cpp` | adapted | Add a Markdown notes editor with link navigation, math preview and backlinks alongside Images. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). Main buttons have object names. |
| `src/screens/editor/editor_screen_notes.cpp` | ca-only | Definitions split out of `editor_screen.cpp`. |
| `src/screens/editor/editor_screen.hpp` | adapted | Declare the Notes tab controls, selection state and vault operations. |
| `src/screens/editor/register.cpp` | verbatim | |
| `src/screens/editor/register.hpp` | verbatim | |
| `src/screens/extract/CMakeLists.txt` | adapted | Register exit code 77 as a CTest skip for the mpv live test. Lists the sibling sources of files split to stay at 500 lines or fewer. Extract-tab parity with Image-Toolkit (2026-12-16): adds the cut-marks, flow-layout and screen-layout sources and `extract_screen_gui_test`. Adds `image_cutter/auto_panels.{hpp,cpp}` and `image_cutter/image_cutter_auto.cpp` (#594). Adds Extract gallery off-thread thumbnail sources. Adds `export/ffmpeg_job.hpp`, the image cutter job sources, `extract_freeze_gui_test` and `image_cutter_corners_gui_test`. |
| `src/screens/extract/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/extract/export/export_model.cpp` | adapted | Per-run folders inside a shared Output folder (2026-12-17): each extract job gets its own folder keyed by its payload. |
| `src/screens/extract/export/export_model.hpp` | verbatim | |
| `src/screens/extract/export/export_panel.cpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): handlers are public slots, enable getters and `actions_refreshed` feed the action strip under the player; the instant button reads "Quick Snapshot". |
| `src/screens/extract/export/export_panel.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): see `export_panel.cpp`. |
| `src/screens/extract/export/frame_picker_dialog.cpp` | adapted | The preview runs as a background job, so moving the slider or closing never waits for ffmpeg. |
| `src/screens/extract/export/frame_picker_dialog.hpp` | adapted | See `frame_picker_dialog.cpp`. |
| `src/screens/extract/export/ffmpeg_job.hpp` | ca-only | ffmpeg for a background job, killed when the job is cancelled. |
| `src/screens/extract/extract_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Extract-tab parity with Image-Toolkit (2026-12-16): Output folder row, full-width output gallery pane, action strip, one Extraction Settings tab, Video/Image subtab names; opening a video keeps the scanned folder. Wires `send_existing_frames_manifest_requested` and `run_and_stitch_requested` (#597). |
| `src/screens/extract/extract_screen_detail.hpp` | ca-only | Helpers and private types split out of `extract_screen.cpp`. |
| `src/screens/extract/extract_screen_layout.cpp` | ca-only | Extract-tab parity with Image-Toolkit (2026-12-16): Output folder row, action strip, Extraction Settings page and their wiring. Adds player-direct `Stitch this pan` button in action strip (#597). |
| `src/screens/extract/extract_screen_on_export_job_requested.cpp` | ca-only | Definitions split out of `extract_screen.cpp`. Extract-tab parity with Image-Toolkit (2026-12-16): no forced tab switches, queue-run job tracking, run frames appended to the gallery. Emits `SelectionManifest` on finished pan-stitch run and wires manifest navigation (#597). Lists gallery triage shortcuts (#612). |
| `src/screens/extract/extract_screen_restore_session.cpp` | ca-only | Definitions split out of `extract_screen.cpp`. Extract-tab parity with Image-Toolkit (2026-12-16): clamps old `right_tab_index`, syncs the output row, loads the output folder at start. Adds `trigger_stitch_this_pan()` proposing bounded player range into Stitch (#597). |
| `src/screens/extract/extract_screen_sources.cpp` | ca-only | Extract tab fixes (2026-12-17): which source is extracted, the open video or the loaded folder. |
| `src/screens/extract/extract_screen.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): accessors and members for the output row, action strip, run status and recents combo. Declares `Stitch this pan` button/slot and `send_stitch_manifest_requested` (#597). |
| `src/screens/extract/extract_screen_session.cpp` | adapted | Extract tab fixes (2026-12-17): the loaded folder is saved separately from the source. |
| `src/screens/extract/extract_screen_session.hpp` | adapted | Extract tab fixes (2026-12-17): the loaded folder is saved separately from the source. |
| `src/screens/extract/folder/folder_media_grid.cpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): tiles of videos open in a tab get a border; the context menu shows Open Video or Close Video Tab. Cached thumbnails load, and new ones are made, in a background job that stops ffmpeg when the folder changes; decoded ones stay in memory. |
| `src/screens/extract/folder/folder_media_grid.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): see `folder_media_grid.cpp`. |
| `src/screens/extract/folder/folder_thumb_cache.cpp` | adapted | Per-run folders inside a shared Output folder (2026-12-17): `<stem>__*` run folders mark a video as extracted. |
| `src/screens/extract/folder/folder_thumb_cache.hpp` | verbatim | |
| `src/screens/extract/gallery/gallery_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Reads `shot_id` for contact-sheet grouping (#612). |
| `src/screens/extract/gallery/gallery_model_detail.hpp` | ca-only | Helpers and private types split out of `gallery_model.cpp`. |
| `src/screens/extract/gallery/gallery_model_open.cpp` | ca-only | Definitions split out of `gallery_model.cpp`. |
| `src/screens/extract/gallery/gallery_model.hpp` | adapted | Adds `shot_id` so the gallery can group frames by shot (#612). |
| `src/screens/extract/gallery/gallery_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Exposes explicit `Send existing frames` and `Run current settings → Stitch` verbs (#597). Keyboard triage groups rows by shot (#612). Gallery cells start as placeholders; scaled thumbs decode off the GUI thread. |
| `src/screens/extract/gallery/gallery_panel_on_delete_selected.cpp` | ca-only | Definitions split out of `gallery_panel.cpp`. Extract-tab parity with Image-Toolkit (2026-12-16): `append_items`. Emits `rp.selection_manifest.v1` for existing frames and `run_and_stitch_requested` (#597). |
| `src/screens/extract/gallery/gallery_panel.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): `append_items` adds new outputs without a reload. Adds `send_existing_frames_manifest_requested` and `run_and_stitch_requested` (#597). Holds the shared contact-sheet triage state (#612). Owns the gallery thumbnail loader. |
| `src/screens/extract/gallery/gallery_panel_thumbs.cpp` | ca-only | Visible-cell thumbnail requests and placeholder application for the Extract gallery. |
| `src/screens/extract/gallery/gallery_thumb_loader.cpp` | ca-only | Off-GUI-thread scaled decode and a 32 MiB memory cache for Extract gallery frames. Queued delivery checks an alive flag so a destroyed loader is not touched. |
| `src/screens/extract/gallery/gallery_thumb_loader.hpp` | ca-only | |
| `src/screens/extract/gallery/lightbox_dialog.cpp` | adapted | Frame decode runs on a worker; the dialog shows a loading placeholder until the pixmap arrives. Queued delivery checks an alive flag so a destroyed dialog is not touched. |
| `src/screens/extract/gallery/lightbox_dialog.hpp` | adapted | Holds the lightbox decode pool and generation token. |
| `src/screens/extract/image_cutter/image_cutter_model.cpp` | adapted | Adds `AutoPanels` arrangement and `reading_order` serialization (#594). |
| `src/screens/extract/image_cutter/image_cutter_model.hpp` | adapted | Adds `SheetArrangement::AutoPanels` and `reading_order` field (#594). |
| `src/screens/extract/image_cutter/image_cutter_panel.cpp` | adapted | Wires `Auto Panels`, `LTR`/`RTL` combo, polygon overlay cutting, and `Batch Folder` button (#594). Loading, finding panels, cutting and batch export run in the background (`image_cutter_jobs.cpp`). Keeps the corners the user moved, page by page; `Find Panels Again` drops them. |
| `src/screens/extract/image_cutter/image_cutter_panel.hpp` | adapted | Adds polygon overlay drag-handle API and batch folder export declarations (#594). Loading, finding panels, cutting and batch export run in the background (`image_cutter_jobs.cpp`). Keeps the corners the user moved, page by page; `Find Panels Again` drops them. |
| `src/screens/extract/image_cutter/panel_export.cpp` | ca-only | Cutting detected panels out of pages, split from `image_cutter_auto.cpp`; can stop between pages and continue later. Records each page's panels in the output folder and reads them back. |
| `src/screens/extract/image_cutter/image_cutter_jobs.cpp` | ca-only | The Image Sheet work that runs off the GUI thread, with progress and Cancel. |
| `src/screens/extract/options/options_model.cpp` | adapted | Output folders under Rogue-Play-Datasets are allowed except Outfits and Provenance. |
| `src/screens/extract/options/options_model.hpp` | adapted | Comment on the narrowed dataset-folder refusal. |
| `src/screens/extract/options/options_panel.cpp` | adapted | Extract tab fixes (2026-12-17): the Player output size says it is the same as Native. |
| `src/screens/extract/options/options_panel.hpp` | adapted | Frame filename prefix and suffix fields (2026-12-17). |
| `src/screens/extract/player/README.md` | verbatim | |
| `src/screens/extract/player/extract_player_widget.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Extract-tab parity with Image-Toolkit (2026-12-16): Set Cut Start/End and Add Cut separate from the range, A/B loop in a Loop menu, wrapping transport and range rows. |
| `src/screens/extract/player/extract_player_widget_open_video.cpp` | ca-only | Definitions split out of `extract_player_widget.cpp`. Extract-tab parity with Image-Toolkit (2026-12-16): loop button text and cut-mark refresh. |
| `src/screens/extract/player/extract_player_widget_rebuild_chips_bar.cpp` | ca-only | Definitions split out of `extract_player_widget.cpp`. Extract-tab parity with Image-Toolkit (2026-12-16): context menu adds "Add Cut from Range"; snapshot item reads "Quick Snapshot". |
| `src/screens/extract/player/extract_player_widget_cut_marks.cpp` | ca-only | Extract-tab parity with Image-Toolkit (2026-12-16): Set Cut Start/End and Add Cut. |
| `src/screens/extract/player/flow_layout.cpp` | ca-only | Extract-tab parity with Image-Toolkit (2026-12-16): wrapping row layout for the player controls. |
| `src/screens/extract/player/flow_layout.hpp` | ca-only | Extract-tab parity with Image-Toolkit (2026-12-16): see `flow_layout.cpp`. |
| `src/screens/extract/player/extract_player_widget.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): cut-mark slots and accessors, Loop menu actions. |
| `src/screens/extract/player/mpv_capi.hpp` | verbatim | |
| `src/screens/extract/player/mpv_engine.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/extract/player/mpv_engine_detail.hpp` | ca-only | Helpers and private types split out of `mpv_engine.cpp`. |
| `src/screens/extract/player/mpv_engine_subtitle_tracks.cpp` | ca-only | Definitions split out of `mpv_engine.cpp`. |
| `src/screens/extract/player/mpv_engine.hpp` | adapted | Extract tab fixes (2026-12-17): playback resolution filter. |
| `src/screens/extract/player/mpv_loader.cpp` | verbatim | |
| `src/screens/extract/player/mpv_loader.hpp` | verbatim | |
| `src/screens/extract/player/mpv_widget.cpp` | adapted | MpvWidget is a QWidget; nested QOpenGLWidget only on desktop QPA (xcb/wayland/windows/cocoa). Offscreen GUI smoke no longer constructs QOpenGLWidget. |
| `src/screens/extract/player/mpv_widget.hpp` | adapted | Inherits QWidget instead of QOpenGLWidget; OpenGL surface is nested and optional. |
| `src/screens/extract/player/player_session.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/extract/player/player_session_detail.hpp` | ca-only | Helpers and private types split out of `player_session.cpp`. |
| `src/screens/extract/player/player_session.hpp` | adapted | Extract tab fixes (2026-12-17): playback resolution preference. |
| `src/screens/extract/player/scrub_bar_widget.cpp` | adapted | Its gaps follow the density. |
| `src/screens/extract/player/scrub_bar_widget.hpp` | adapted | Exposes hover time, visibility and the thumbnail for preview tests. |
| `src/screens/extract/player/shortcuts.cpp` | adapted | Configurable mouse-wheel seek step range 10..60000 ms (ui.extract_wheel_seek_ms). |
| `src/screens/extract/player/shortcuts.hpp` | adapted | Configurable mouse-wheel seek step range 10..60000 ms (ui.extract_wheel_seek_ms). |
| `src/screens/extract/player/time_format.cpp` | verbatim | |
| `src/screens/extract/player/time_format.hpp` | verbatim | |
| `src/screens/extract/player/time_input_widget.cpp` | verbatim | |
| `src/screens/extract/player/time_input_widget.hpp` | verbatim | |
| `src/screens/extract/player/video_tabs_widget.cpp` | verbatim | |
| `src/screens/extract/player/video_tabs_widget.hpp` | verbatim | |
| `src/screens/extract/queue/queue_model.cpp` | adapted | Per-run folders inside a shared Output folder (2026-12-17): a finished job records whether it only reused an existing run. |
| `src/screens/extract/queue/queue_model.hpp` | adapted | Per-run folders inside a shared Output folder (2026-12-17): a finished job records whether it only reused an existing run. |
| `src/screens/extract/queue/queue_panel.cpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): Process Queue / Cancel Queue toggle with done/total, boxes side by side when wide. |
| `src/screens/extract/queue/queue_panel.hpp` | adapted | Extract-tab parity with Image-Toolkit (2026-12-16): see `queue_panel.cpp`. |
| `src/screens/extract/recents/recents_model.cpp` | adapted | Distinguish Frames Only and stitch runs in the labels and duplicate check. |
| `src/screens/extract/recents/recents_model.hpp` | verbatim | |
| `src/screens/extract/recents/recents_panel.cpp` | verbatim | |
| `src/screens/extract/recents/recents_panel.hpp` | verbatim | |
| `src/screens/figure_lab/CMakeLists.txt` | ca-only | Figure Lab (VIZ-STUDIO): includes the core, canvas2d, view3d and screen parts. |
| `src/screens/figure_lab/README.md` | ca-only | The Figure Lab contract: parts, `/figure-lab/*` JSON shapes, scale basis and confidence rules. |
| `src/screens/figure_lab/canvas2d.cmake` | ca-only | Targets `figure_lab_canvas2d_core`, `figure_lab_canvas2d_qt` and their tests. |
| `src/screens/figure_lab/canvas2d/canvas2d_json.cpp` | ca-only | Landmark JSON for the 2D canvas. |
| `src/screens/figure_lab/canvas2d/art_comparison.cpp` | ca-only | Guide placement, head units, card tolerance and common-scale image alignment. |
| `src/screens/figure_lab/canvas2d/art_comparison.hpp` | ca-only | |
| `src/screens/figure_lab/canvas2d/canvas2d_model.cpp` | ca-only | 2D landmarks, band readings, confidence, scale basis and the frozen ruler. Qt-free. |
| `src/screens/figure_lab/canvas2d/canvas2d_model.hpp` | ca-only | |
| `src/screens/figure_lab/canvas2d/canvas2d_warp.cpp` | ca-only | Row warp of the concept image by a `FigureProfile`. |
| `src/screens/figure_lab/canvas2d/canvas2d_warp.hpp` | ca-only | |
| `src/screens/figure_lab/canvas2d/figure_canvas2d.cpp` | ca-only | `FigureCanvas2D` widget: state, readings and the throttled warp preview. |
| `src/screens/figure_lab/canvas2d/figure_canvas2d.hpp` | ca-only | |
| `src/screens/figure_lab/canvas2d/figure_canvas2d_input.cpp` | ca-only | `FigureCanvas2D` mouse, wheel, keys and context menu. |
| `src/screens/figure_lab/canvas2d/figure_canvas2d_paint.cpp` | ca-only | `FigureCanvas2D` painting. |
| `src/screens/figure_lab/core.cmake` | ca-only | Target `figure_lab_core` and its test. |
| `src/screens/figure_lab/core/figure_profile.cpp` | ca-only | `FigureProfile`: the proportion model both views apply. Qt-free. |
| `src/screens/figure_lab/core/figure_profile.hpp` | ca-only | |
| `src/screens/figure_lab/core/honest.cpp` | ca-only | M2 honest-number rules: groups, hashes, flip test, corridor, proportions. Qt-free. |
| `src/screens/figure_lab/core/honest.hpp` | ca-only | |
| `src/screens/figure_lab/core/m3.cpp` | ca-only | M3 adjust, compare, lineup, versions and readings. Qt-free. |
| `src/screens/figure_lab/core/m3.hpp` | ca-only | |
| `src/screens/figure_lab/core/m4.cpp` | ca-only | M4 proxy notes, blend, handoff, held-out angle, ghost, ripple and plates. Qt-free. |
| `src/screens/figure_lab/core/m4.hpp` | ca-only | |
| `src/screens/figure_lab/screen.cmake` | ca-only | Target `figure_lab_qt` (the screen) and its tests. |
| `src/screens/figure_lab/screen/art_inspector.cpp` | ca-only | Read-only card comparison and orthographic mesh overlay for 2D measurements. |
| `src/screens/figure_lab/screen/art_inspector.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_api.cpp` | ca-only | Request paths, reply reading and request bodies for `/figure-lab/*`. |
| `src/screens/figure_lab/screen/figure_lab_api.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_fetch.cpp` | ca-only | Every request the screen makes. |
| `src/screens/figure_lab/screen/figure_lab_m3.cpp` | ca-only | M3 panel: adjust, compare, lineup and versions. |
| `src/screens/figure_lab/screen/figure_lab_m3.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_m4.cpp` | ca-only | M4 panel: proxy, blend, look, cast ripple and plate export. |
| `src/screens/figure_lab/screen/figure_lab_m4.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_pane2d.cpp` | ca-only | Adapter from the screen to the 2D canvas. |
| `src/screens/figure_lab/screen/figure_lab_pane3d.cpp` | ca-only | Adapter from the screen to the 3D view. |
| `src/screens/figure_lab/screen/figure_lab_panes.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_screen.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_traitmap.cpp` | ca-only | Trait map widget: card axes, empty cells and unknowns. |
| `src/screens/figure_lab/screen/figure_lab_traitmap.hpp` | ca-only | |
| `src/screens/figure_lab/screen/figure_lab_widget.cpp` | ca-only | The screen: subject list, sliders, both views and the shared profile. |
| `src/screens/figure_lab/screen/register.cpp` | ca-only | Screen factory `figure_lab::create_figure_lab_screen`. |
| `src/screens/figure_lab/screen/register.hpp` | ca-only | |
| `src/screens/figure_lab/view3d.cmake` | ca-only | Targets `figure_lab_view3d_core`, `figure_lab_view3d_qt` and their tests. |
| `src/screens/figure_lab/view3d/figure_measure.cpp` | ca-only | 3D band readings, confidence and scale basis from mesh slices. Qt-free. |
| `src/screens/figure_lab/view3d/figure_measure.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/anatomy.cpp` | ca-only | Anatomical stations, masked scale and millimetre differences. |
| `src/screens/figure_lab/view3d/anatomy.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/proportion_edit.cpp` | ca-only | Shared deformation in figure and GLB world coordinates, with fixed sole and crown offsets. |
| `src/screens/figure_lab/view3d/proportion_edit.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/section_contours.cpp` | ca-only | Trace closed torso sections and identify unreliable cuts. |
| `src/screens/figure_lab/view3d/figure_bench.cpp` | ca-only | M2 CPU measurement bench v1 from mesh ground truth. |
| `src/screens/figure_lab/view3d/figure_bench.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_proxy.cpp` | ca-only | M4 hand-made procedural proxy body and CPU cage. |
| `src/screens/figure_lab/view3d/figure_proxy.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_mesh.cpp` | ca-only | Character GLB placement for measuring, read through the Atlas GLB reader. |
| `src/screens/figure_lab/view3d/figure_mesh.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_raster.cpp` | ca-only | CPU rasteriser for the 3D view (no OpenGL). |
| `src/screens/figure_lab/view3d/figure_raster.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_slice.cpp` | ca-only | Horizontal mesh slices at the band heights. |
| `src/screens/figure_lab/view3d/figure_slice.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_stations.cpp` | ca-only | M2 mesh stations, perimeter and shoulder/hip facing. |
| `src/screens/figure_lab/view3d/figure_stations.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_view3d.cpp` | ca-only | `FigureView3D` widget: model, profile, readings and the frozen scale. |
| `src/screens/figure_lab/view3d/figure_view3d.hpp` | ca-only | |
| `src/screens/figure_lab/view3d/figure_view3d_paint.cpp` | ca-only | `FigureView3D` painting and overlay. |
| `src/screens/gallery/README.md` | verbatim | |
| `src/screens/gallery/gallery_core_model.cpp` | verbatim | |
| `src/screens/gallery/gallery_core_model.hpp` | verbatim | |
| `src/screens/gallery/gallery_screen.cpp` | adapted | Main buttons have object names. The open image is decoded off the GUI thread, and a late reply for another image is dropped. |
| `src/screens/gallery/gallery_screen.hpp` | adapted | The open image is decoded off the GUI thread. |
| `src/screens/gallery/register.cpp` | verbatim | |
| `src/screens/gallery/register.hpp` | verbatim | |
| `src/screens/hpo/hpo_model.cpp` | verbatim | |
| `src/screens/hpo/hpo_model.hpp` | verbatim | |
| `src/screens/hpo/hpo_screen.cpp` | adapted | Its gaps follow the density. |
| `src/screens/hpo/hpo_screen.hpp` | adapted | Adds a data root and a badge to identify synthetic results. |
| `src/screens/hpo/register.cpp` | verbatim | |
| `src/screens/hpo/register.hpp` | verbatim | |
| `src/screens/hints/hints_model.cpp` | ca-only | Hints store parser and typed payloads (#657). |
| `src/screens/hints/hints_model.hpp` | ca-only | |
| `src/screens/hints/hints_screen.cpp` | ca-only | Cross marks an item and writes the fix; agents hint or review without a patch (#657). |
| `src/screens/hints/hints_screen.hpp` | ca-only | |
| `src/screens/hints/register.cpp` | ca-only | |
| `src/screens/hints/register.hpp` | ca-only | |
| `src/screens/inspect/README.md` | adapted | Describes the widgets, where images are decoded and the GUI test. |
| `src/screens/inspect/inspect_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/inspect/inspect_model_metrics.cpp` | ca-only | Definitions split out of `inspect_model.cpp`. |
| `src/screens/inspect/inspect_model.hpp` | adapted | Support aligned overlays and asynchronous comparison jobs. |
| `src/screens/inspect/inspect_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Local pairs are decoded on a worker. Main buttons have object names. |
| `src/screens/inspect/inspect_screen_canvas.cpp` | ca-only | Definitions split out of `inspect_screen.cpp`. |
| `src/screens/inspect/inspect_screen_refs.cpp` | ca-only | Definitions split out of `inspect_screen.cpp`. Decodes on a worker and drops replies that were replaced. |
| `src/screens/inspect/inspect_screen.hpp` | adapted | Support aligned overlays, asynchronous comparison jobs and decoding on a worker. |
| `src/screens/inspect/register.cpp` | verbatim | |
| `src/screens/inspect/register.hpp` | verbatim | |
| `src/screens/jobs/README.md` | verbatim | |
| `src/screens/jobs/jobs_model.cpp` | adapted | Combines four job sources, reconciles delayed history and estimates resources (#557). |
| `src/screens/jobs/jobs_model.hpp` | adapted | Defines providers, peak samples and resource estimates. |
| `src/screens/jobs/jobs_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. The filter row wraps, and the columns start wide enough for their controls. |
| `src/screens/jobs/jobs_screen_queue.cpp` | ca-only | Definitions split out of `jobs_screen.cpp`. |
| `src/screens/jobs/jobs_screen_workbench.cpp` | ca-only | Definitions split out of `jobs_screen.cpp`. |
| `src/screens/jobs/jobs_screen.hpp` | adapted | Names the widths its columns start with. Tracks unified listings and resource estimates. |
| `src/screens/jobs/register.cpp` | verbatim | |
| `src/screens/jobs/register.hpp` | verbatim | |
| `src/screens/library/README.md` | adapted | Document vault browsing and opening notes in Editor. |
| `src/screens/library/library_model.cpp` | adapted | Parse, group and filter vault notes alongside recipes. |
| `src/screens/library/library_model.hpp` | adapted | Declare vault note summaries, filtering and folder helpers. |
| `src/screens/library/library_screen.cpp` | adapted | Display the vault list and open selected notes in Editor. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/library/library_screen_views.cpp` | ca-only | Definitions split out of `library_screen.cpp`. |
| `src/screens/library/library_screen.hpp` | adapted | Declare controls and state for the vault list and note navigation. |
| `src/screens/library/register.cpp` | verbatim | |
| `src/screens/library/register.hpp` | verbatim | |
| `src/screens/lore_editor/lore_editor_model.cpp` | ca-only | Hand-written atlas store parser and typed payloads (#649). |
| `src/screens/lore_editor/lore_editor_model.hpp` | ca-only | |
| `src/screens/lore_editor/lore_editor_screen.cpp` | ca-only | Cross types entries and manual links; the check only flags contradictions (#649). |
| `src/screens/lore_editor/lore_editor_screen.hpp` | ca-only | |
| `src/screens/lore_editor/register.cpp` | ca-only | |
| `src/screens/lore_editor/register.hpp` | ca-only | |
| `src/screens/media/README.md` | verbatim | |
| `src/screens/media/media_core_model.cpp` | adapted | Bind media review to the displayed bytes and separate character fit. |
| `src/screens/media/media_core_model.hpp` | adapted | Bind media review to the displayed bytes and separate character fit. |
| `src/screens/media/media_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Main buttons have object names. |
| `src/screens/media/media_screen_files.cpp` | ca-only | Definitions split out of `media_screen.cpp`. |
| `src/screens/media/media_screen.hpp` | adapted | Bind media review to the displayed bytes and separate character fit. The preview is decoded off the GUI thread. |
| `src/screens/media/register.cpp` | verbatim | |
| `src/screens/media/register.hpp` | verbatim | |
| `src/screens/overview/README.md` | verbatim | |
| `src/screens/overview/overview_model.cpp` | verbatim | |
| `src/screens/overview/overview_model.hpp` | verbatim | |
| `src/screens/overview/overview_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. The jump buttons use the shared wrapping layout. |
| `src/screens/overview/overview_screen_render.cpp` | ca-only | Definitions split out of `overview_screen.cpp`. |
| `src/screens/overview/overview_screen.hpp` | verbatim | |
| `src/screens/overview/register.cpp` | verbatim | |
| `src/screens/overview/register.hpp` | verbatim | |
| `src/screens/playtests/compare_view.cpp` | verbatim | |
| `src/screens/playtests/compare_view.hpp` | verbatim | |
| `src/screens/playtests/media_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/playtests/media_panel_transfer.cpp` | ca-only | Definitions split out of `media_panel.cpp`. |
| `src/screens/playtests/media_panel.hpp` | verbatim | |
| `src/screens/playtests/playtests_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/playtests/playtests_model_format.cpp` | ca-only | Definitions split out of `playtests_model.cpp`. |
| `src/screens/playtests/playtests_model.hpp` | verbatim | |
| `src/screens/playtests/playtests_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/playtests/playtests_screen_session.cpp` | ca-only | Definitions split out of `playtests_screen.cpp`. |
| `src/screens/playtests/playtests_screen.hpp` | verbatim | |
| `src/screens/playtests/qt_json.hpp` | verbatim | |
| `src/screens/playtests/register.cpp` | verbatim | |
| `src/screens/playtests/register.hpp` | verbatim | |
| `src/screens/playtests/telemetry_panel.cpp` | verbatim | |
| `src/screens/playtests/telemetry_panel.hpp` | verbatim | |
| `src/screens/presets/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/presets/presets_model.cpp` | verbatim | |
| `src/screens/presets/presets_model.hpp` | verbatim | |
| `src/screens/presets/presets_screen.cpp` | verbatim | |
| `src/screens/presets/presets_screen.hpp` | verbatim | |
| `src/screens/practice_drills/practice_drills_model.cpp` | ca-only | HITL practice drills (#650): parse drill lists and check replies. |
| `src/screens/practice_drills/practice_drills_model.hpp` | ca-only | HITL practice drills (#650). |
| `src/screens/practice_drills/practice_drills_screen.cpp` | ca-only | HITL practice drills (#650): Cross writes the attempt; the checker never fills it. |
| `src/screens/practice_drills/practice_drills_screen.hpp` | ca-only | HITL practice drills (#650). |
| `src/screens/practice_drills/register.cpp` | ca-only | HITL practice drills (#650). |
| `src/screens/practice_drills/register.hpp` | ca-only | HITL practice drills (#650). |
| `src/screens/provenance/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/provenance/provenance_model.cpp` | verbatim | |
| `src/screens/provenance/provenance_model.hpp` | verbatim | |
| `src/screens/provenance/provenance_screen.cpp` | adapted | Settles superseded loads and ignores stale provenance replies. |
| `src/screens/private_catalog/library_associations.hpp` | ca-only | Resolve direct and character-derived references for listing views. |
| `src/screens/private_catalog/library_editor.cpp` | ca-only | Source and character details, relationships and images. |
| `src/screens/private_catalog/library_editor.hpp` | ca-only | Session-bound listing editor. |
| `src/screens/private_catalog/library_frame.cpp` | ca-only | Preview an episode frame for an entry cover. |
| `src/screens/private_catalog/library_frame.hpp` | ca-only | Episode frame picker interface. |
| `src/screens/private_catalog/library_mal.cpp` | ca-only | MyAnimeList search and metadata preview. |
| `src/screens/private_catalog/library_mal.hpp` | ca-only | MyAnimeList picker interface. |
| `src/screens/private_catalog/library_tags.cpp` | ca-only | Browse and create reusable catalog tags. |
| `src/screens/private_catalog/library_tags.hpp` | ca-only | Catalog tag browser interface. |
| `src/screens/private_catalog/library_import.cpp` | ca-only | Video directory scan and series selection. |
| `src/screens/private_catalog/library_import.hpp` | ca-only | Directory import dialog entry point. |
| `src/screens/private_catalog/library_grid.cpp` | ca-only | Responsive listing cards and reference thumbnails. |
| `src/screens/private_catalog/library_grid.hpp` | ca-only | Library grid controls and selection. |
| `src/screens/private_catalog/library_viewer.cpp` | ca-only | Full-window preview of References images: browse, zoom, rotate, copy. |
| `src/screens/private_catalog/library_viewer.hpp` | ca-only | References image viewer interface. |
| `src/screens/private_catalog/library_relations.cpp` | ca-only | Character role and typed entity links in the listing editor. |
| `src/screens/private_catalog/library_relations.hpp` | ca-only | Role and link-type draft interface. |
| `src/screens/private_catalog/game_library.cpp` | ca-only | Game library and duplicate review. |
| `src/screens/private_catalog/game_library.hpp` | ca-only | Game library and duplicate review. |
| `src/screens/private_catalog/game_assets.cpp` | ca-only | Game library and duplicate review. |
| `src/screens/private_catalog/game_compare.cpp` | ca-only | Game library and duplicate review. |
| `src/screens/deduplicator/comparison.cpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. |
| `src/screens/deduplicator/comparison.hpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. |
| `src/screens/deduplicator/model.cpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. |
| `src/screens/deduplicator/model.hpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. |
| `src/screens/deduplicator/screen.cpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. Implements `attach`/`on_activated` and outbound keeper handoff emitting `rp.selection_manifest.v1` (#599). Keyboard triage groups copies by duplicate group (#612). |
| `src/screens/deduplicator/screen.hpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. Declares `attach`, `on_activated`, folder setters, and keeper manifest handoff (#599). Declares triage keys and shortcuts (#612). |
| `test/screens/deduplicator/core_test.cpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. |
| `test/screens/deduplicator/gui_smoke_test.cpp` | ca-only | Shared crawl duplicate review, comparison and quarantine. Keyboard Keep/Hide/Undo on the pair list (#612). |
| `src/screens/private_catalog/library_dedup.cpp` | ca-only | Open the shared Deduplicator widget from References. |
| `src/screens/private_catalog/library_dedup.hpp` | ca-only | Game library and duplicate review. |
| `src/screens/private_catalog/library_page.cpp` | ca-only | Listings, gallery and preview navigation. |
| `src/screens/private_catalog/library_page.hpp` | ca-only | Session-local library page. |
| `src/screens/private_catalog/private_catalog_controls.hpp` | ca-only | Session-local controls and preview rendering for the private catalog. |
| `src/screens/private_catalog/private_catalog_discovery.cpp` | ca-only | Reviewed-tag discovery, filtering and preview comparison. |
| `src/screens/private_catalog/private_catalog_discovery.hpp` | ca-only | Session-owned discovery page. |
| `src/screens/private_catalog/private_catalog_screen.cpp` | ca-only | Restricted synthetic catalog screen and session lifecycle. |
| `src/screens/private_catalog/private_catalog_screen.hpp` | ca-only | Catalog screen and navigation adapter. |
| `src/screens/private_catalog/private_catalog_workspace.cpp` | ca-only | Editable curator and evidence views. |
| `src/screens/private_catalog/private_catalog_workspace.hpp` | ca-only | Session-owned curator workspace. |
| `src/screens/provenance/provenance_screen.hpp` | verbatim | |
| `src/screens/provenance_join/provenance_join_model.cpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/provenance_join/provenance_join_model.hpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/provenance_join/provenance_join_screen.cpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/provenance_join/provenance_join_screen.hpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/provenance_join/register.cpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/provenance_join/register.hpp` | ca-only | Join provenance by evidence strength (M-UX-28 / #399 / #405). |
| `src/screens/report/README.md` | verbatim | |
| `src/screens/report/register.cpp` | verbatim | |
| `src/screens/report/register.hpp` | verbatim | |
| `src/screens/report/report_model.cpp` | adapted | Parses surviving mutants, compares sources and tracks verdicts (#647). |
| `src/screens/report/report_model.hpp` | adapted | Defines challenges, test outcomes and hunt progress. |
| `src/screens/report/report_screen.cpp` | adapted | Adds Mutant Hunt for writing and running a test against both versions. |
| `src/screens/report/report_screen.hpp` | adapted | Declares hunt controls and run state. |
| `src/screens/report_card/README.md` | ca-only | Advisory training report card and checkpoint tournament (#553). |
| `src/screens/report_card/register.cpp` | ca-only | |
| `src/screens/report_card/register.hpp` | ca-only | |
| `src/screens/report_card/report_card_model.cpp` | ca-only | |
| `src/screens/report_card/report_card_model.hpp` | ca-only | |
| `src/screens/report_card/report_card_screen.cpp` | ca-only | |
| `src/screens/report_card/report_card_screen.hpp` | ca-only | |
| `src/screens/research/CMakeLists.txt` | adapted | Additive: `research_lab_core` on `research_core`, `research_lab_panel` on `research_qt`, and `research_lab_core_tests`. Lists the sibling sources of files split to stay at 500 lines or fewer. |
| `src/screens/research/README.md` | adapted | Documents the Lab tab (`/ca/lab`) next to Journals, Runs, Graphs and Bench Lab. |
| `src/screens/research/benchlab/README.md` | adapted | Describes the run comparison table: matched cells, keyboard, kept place and missing picks. |
| `src/screens/research/benchlab/bench_annotate.cpp` | adapted | Colours come from the theme (`src/ui/theme/theme_colors.hpp`), except what is drawn over the image. |
| `src/screens/research/benchlab/bench_annotate.hpp` | verbatim | |
| `src/screens/research/benchlab/bench_annotate_model.cpp` | verbatim | |
| `src/screens/research/benchlab/bench_annotate_model.hpp` | verbatim | |
| `src/screens/research/benchlab/bench_inspect.cpp` | adapted | Colours come from the theme (`src/ui/theme/theme_colors.hpp`), except the channel curves and what is drawn over the image. |
| `src/screens/research/benchlab/bench_inspect.hpp` | verbatim | |
| `src/screens/research/benchlab/bench_model.cpp` | verbatim | |
| `src/screens/research/benchlab/bench_model.hpp` | verbatim | |
| `src/screens/research/benchlab/bench_pixels.cpp` | verbatim | |
| `src/screens/research/benchlab/bench_pixels.hpp` | verbatim | |
| `src/screens/research/benchlab/bench_web.cpp` | adapted | `load()` keeps the part of the page address after `#`, where a page stores the reader's place. |
| `src/screens/research/benchlab/bench_web.hpp` | adapted | Default base URL is port 8878 (RP: 8877). The comment on `load()` says what it keeps. |
| `src/screens/research/benchlab/bench_widgets.cpp` | adapted | rebuild_grid unparents tiles before deleteLater so findChildren does not count dying widgets. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/benchlab/bench_widgets_detail.hpp` | ca-only | Helpers and private types split out of `bench_widgets.cpp`. |
| `src/screens/research/benchlab/bench_widgets_refresh_pair_view.cpp` | ca-only | Definitions split out of `bench_widgets.cpp`. |
| `src/screens/research/benchlab/bench_widgets.hpp` | verbatim | |
| `src/screens/research/graphs/research_graph_editor.cpp` | adapted | Opens workflow file dialogs in the host project's ComfyUI workflows directory. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/graphs/research_graph_editor_apply_object_info.cpp` | ca-only | Definitions split out of `research_graph_editor.cpp`. |
| `src/screens/research/graphs/research_graph_editor_detail.hpp` | ca-only | Helpers and private types split out of `research_graph_editor.cpp`. |
| `src/screens/research/graphs/research_graph_editor_open_file.cpp` | ca-only | Definitions split out of `research_graph_editor.cpp`. |
| `src/screens/research/graphs/research_graph_editor.hpp` | verbatim | |
| `src/screens/research/graphs/research_graphs_core.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/research/graphs/research_graphs_core_detail.hpp` | ca-only | Helpers and private types split out of `research_graphs_core.cpp`. |
| `src/screens/research/graphs/research_graphs_core_layout.cpp` | ca-only | Definitions split out of `research_graphs_core.cpp`. |
| `src/screens/research/graphs/research_graphs_core.hpp` | verbatim | |
| `src/screens/research/graphs/research_graphs_json.cpp` | verbatim | |
| `src/screens/research/graphs/research_graphs_json.hpp` | verbatim | |
| `src/screens/research/paper_briefing.cpp` | adapted | Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/paper_briefing.hpp` | verbatim | |
| `src/screens/research/register.cpp` | verbatim | |
| `src/screens/research/register.hpp` | verbatim | |
| `src/screens/research/research_evidence.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Status colours are theme tokens, not hex values. |
| `src/screens/research/research_evidence_detail.hpp` | ca-only | Helpers and private types split out of `research_evidence.cpp`. |
| `src/screens/research/research_evidence_missing.cpp` | ca-only | Definitions split out of `research_evidence.cpp`. |
| `src/screens/research/research_evidence.hpp` | adapted | Status colours are theme tokens, not hex values. |
| `src/screens/research/research_insights.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Status colours are theme tokens, not hex values. |
| `src/screens/research/research_insights_detail.hpp` | ca-only | Helpers and private types split out of `research_insights.cpp`. |
| `src/screens/research/research_insights.hpp` | adapted | Status colours are theme tokens, not hex values. |
| `src/screens/research/research_insights_panels.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/research_insights_panels_detail.hpp` | ca-only | Helpers and private types split out of `research_insights_panels.cpp`. |
| `src/screens/research/research_insights_panels_refresh_slots.cpp` | ca-only | Definitions split out of `research_insights_panels.cpp`. |
| `src/screens/research/research_insights_panels.hpp` | verbatim | |
| `src/screens/research/research_journals_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). Append buttons have object names and keep the width of their text. |
| `src/screens/research/research_journals_panel_detail.hpp` | ca-only | Helpers and private types split out of `research_journals_panel.cpp`. |
| `src/screens/research/research_journals_panel_set_journal_detail.cpp` | ca-only | Definitions split out of `research_journals_panel.cpp`. |
| `src/screens/research/research_journals_panel.hpp` | verbatim | |
| `src/screens/research/research_lab_core.cpp` | ca-only | Second-Mind Research Lab JSON parse (status, claims, goals, proposals). |
| `src/screens/research/research_lab_core.hpp` | ca-only |  |
| `src/screens/research/research_lab_panel.cpp` | ca-only | Lab tab: probes, claim lint, goals, propose-directions. |
| `src/screens/research/research_lab_panel.hpp` | ca-only |  |
| `src/screens/research/research_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/research/research_model_detail.hpp` | ca-only | Helpers and private types split out of `research_model.cpp`. |
| `src/screens/research/research_model_misc.cpp` | ca-only | Definitions split out of `research_model.cpp`. |
| `src/screens/research/research_model_runs.cpp` | ca-only | Definitions split out of `research_model.cpp`. |
| `src/screens/research/research_model.hpp` | adapted | Theme tokens for deltas, highlighted rows and journal status. |
| `src/screens/research/research_net.cpp` | verbatim | |
| `src/screens/research/research_net.hpp` | verbatim | |
| `src/screens/research/research_runs_panel.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/research_runs_panel_build_ui.cpp` | ca-only | Definitions split out of `research_runs_panel.cpp`. |
| `src/screens/research/research_runs_panel_detail.hpp` | ca-only | Helpers and private types split out of `research_runs_panel.cpp`. |
| `src/screens/research/research_runs_panel_open_t1_batch.cpp` | ca-only | Definitions split out of `research_runs_panel.cpp`. |
| `src/screens/research/research_runs_panel_rebuild_metrics.cpp` | ca-only | Definitions split out of `research_runs_panel.cpp`. |
| `src/screens/research/research_runs_panel_set_runs.cpp` | ca-only | Definitions split out of `research_runs_panel.cpp`. |
| `src/screens/research/research_runs_panel.hpp` | verbatim | |
| `src/screens/research/research_screen.cpp` | adapted | Adds the Lab tab (`LabTab = 4`) and `tab=lab` / `goal=` deep links; Journals/Runs/Graphs/Bench indices stay put. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/research/research_screen.hpp` | adapted | `LabTab`, `LabPanel* lab()`. |
| `src/screens/review/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/review/clip_player_widget.cpp` | verbatim | |
| `src/screens/review/clip_player_widget.hpp` | verbatim | |
| `src/screens/review/meta/meta_model.cpp` | verbatim | |
| `src/screens/review/meta/meta_model.hpp` | verbatim | |
| `src/screens/review/meta_panel_widget.cpp` | adapted | Use palette roles, a bounded preview cache and model previews in Review. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). |
| `src/screens/review/meta_panel_widget.hpp` | verbatim | |
| `src/screens/review/review_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/review/review_model_detail.hpp` | ca-only | Helpers and private types split out of `review_model.cpp`. |
| `src/screens/review/review_model_sync.cpp` | ca-only | Definitions split out of `review_model.cpp`. |
| `src/screens/review/review_model_sync_steps.cpp` | ca-only | Definitions split out of `review_model.cpp`. |
| `src/screens/review/review_bulk.cpp` | ca-only | Bulk review pin, preview, per-item outcomes and undo planning (#541). |
| `src/screens/review/review_model.hpp` | adapted | Clarify in the header that the spaced review queue and RP media review use separate routes. |
| `src/screens/review/spaced_review.cpp` | ca-only | Second-Mind FSRS queue parser for GET `/ca/review/queue` on the review screen. |
| `src/screens/review/spaced_review.hpp` | ca-only | |
| `src/screens/review/review_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/review/review_screen_build.cpp` | ca-only | Definitions split out of `review_screen.cpp`. The clip compare row wraps when large text needs the room. |
| `src/screens/review/review_screen_data.cpp` | ca-only | Definitions split out of `review_screen.cpp`. |
| `src/screens/review/review_screen_detail.hpp` | ca-only | Helpers and private types split out of `review_screen.cpp`. |
| `src/screens/review/review_screen_keys.cpp` | ca-only | Definitions split out of `review_screen.cpp`. |
| `src/screens/review/review_screen_bulk.cpp` | ca-only | Review bulk selection, preview, writes and undo (#541). |
| `src/screens/review/review_screen_library.cpp` | ca-only | Definitions split out of `review_screen.cpp`. |
| `src/screens/review/review_screen_origin.cpp` | ca-only | The graph that made the open image, and the way to its character in Figure Lab. |
| `src/screens/review/review_screen_viewer.cpp` | ca-only | Definitions split out of `review_screen.cpp`. |
| `src/screens/review/review_screen.hpp` | adapted | Document the spaced review queue beside the RP media review controls. The open image is decoded off the GUI thread. |
| `src/screens/review/review_thumb_provider.cpp` | adapted | Use palette roles, a bounded preview cache and model previews in Review. |
| `src/screens/review/review_thumb_provider.hpp` | adapted | Use palette roles, a bounded preview cache and model previews in Review. |
| `src/screens/search/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/search/search_model.cpp` | adapted | Includes the next-page cursor and resolves the session role with a partner fallback. |
| `src/screens/search/search_model.hpp` | adapted | Declares the optional cursor and role parser for paginated search. |
| `src/screens/search/search_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/search/search_screen_query.cpp` | ca-only | Definitions split out of `search_screen.cpp`. |
| `src/screens/search/search_screen.hpp` | adapted | Tracks request generations and the session role for preview and paging controls. |
| `src/screens/server/register.cpp` | verbatim | |
| `src/screens/server/register.hpp` | verbatim | |
| `src/screens/server/server_core.cpp` | merged | The pinned-URL warning names both variables. |
| `src/screens/server/server_core.hpp` | merged | Comments name port 8878 and both pin variables. |
| `src/screens/server/server_screen.cpp` | merged | RP's launch form (cpu cap, session kind) and host warning; default port 8878; `CA_CONTROL_URL` or `ROGUE_PLAY_CONTROL_URL` pins the URL. |
| `src/screens/server/server_screen.hpp` | verbatim | |
| `src/screens/server_path/server_path_dialog.cpp` | ca-only | Picker for files and folders on the control server (`/fs/roots`, `/fs/list`). |
| `src/screens/server_path/server_path_dialog.hpp` | ca-only | |
| `src/screens/stats/README.md` | verbatim | |
| `src/screens/stats/register.cpp` | verbatim | |
| `src/screens/stats/register.hpp` | verbatim | |
| `src/screens/stats/stats_model.cpp` | adapted | Extracts a palette, scores blind colour mixes and tracks directional error (#648). |
| `src/screens/stats/stats_model.hpp` | adapted | Defines colour conversions, study trials and bias metrics. |
| `src/screens/stats/stats_screen.cpp` | adapted | Adds the blind mixing exercise and colour difference reveal. |
| `src/screens/stats/stats_screen.hpp` | adapted | Declares Colour Study controls and session state. |
| `src/screens/stage_cursor/register.cpp` | ca-only | #556 first slice: Stage Cursor screen factory. |
| `src/screens/stage_cursor/register.hpp` | ca-only | |
| `src/screens/stage_cursor/stage_cursor_model.cpp` | ca-only | Alignment gate, cached/unsampled marks, one cursor per run. |
| `src/screens/stage_cursor/stage_cursor_model.hpp` | ca-only | |
| `src/screens/stage_cursor/stage_cursor_screen.cpp` | ca-only | Overlay vs two views, shared run cursor. |
| `src/screens/stage_cursor/stage_cursor_screen.hpp` | ca-only | |
| `src/screens/stitch/README.md` | adapted | Document digest-bound graph edits and repair comparisons. |
| `src/screens/stitch/repair_compare.hpp` | ca-only | Inspect aligned original, repaired and residual pixels. |
| `src/screens/stitch/repair_compare.cpp` | ca-only | Linked native-pixel repair views, loupe and source-frame residual (#453). |
| `src/screens/stitch/repair_pixels.hpp` | ca-only | Native loupe crop and centre-based source-frame warp (#453). |
| `src/screens/stitch/stitch_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Explicit `StitchInputItem` initializers; moves `parse_stitch_inputs_param` to `stitch_model_json.cpp` (#597). |
| `src/screens/stitch/stitch_model_detail.hpp` | ca-only | Helpers and private types split out of `stitch_model.cpp`. Adds image extension filter and `append`/`replace` flag parser (#597). |
| `src/screens/stitch/stitch_model_json.cpp` | ca-only | Definitions split out of `stitch_model.cpp`. Parses JSON array payloads, `rp.selection_manifest.v1`, sidecar filter, and `append`/`replace` mode (#597). Job payload carries `frame_metadata` roles, including Bridge (#612). |
| `src/screens/stitch/stitch_model.hpp` | adapted | Adds `shot_id`/role metadata, `append`/manifest fields on `ParsedStitchInputs`, and image extension filter (#597). |
| `src/screens/stitch/stitch_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. Adds ordered member preview banner and delegates `apply_inputs_param` to `apply_navigation_request` (#597). Forwards triage keys from the input list (#612). |
| `src/screens/stitch/stitch_screen_actions.cpp` | ca-only | Definitions split out of `stitch_screen.cpp`. Handles `manifest_path`/`manifest_json`, Replace/Append, Panorama auto-select, and ordered member preview banner (#597). Keyboard triage on stitch inputs (#612). |
| `src/screens/stitch/stitch_screen.hpp` | adapted | Declares `apply_navigation_request`, manifest/banner helpers (#597). Keyboard triage on the input list (#612). |
| `src/screens/stitch/workspace_model.cpp` | adapted | One blank line removed to keep the file at 500 lines. |
| `src/screens/stitch/pan_labeler_model.cpp` | ca-only | Qt-free pan and cut label session and anonymized JSON. |
| `src/screens/stitch/pan_labeler_suggestions.cpp` | ca-only | Candidate suggestion CSV/JSON parser, folder-hash filtering, and triage helpers. |
| `src/screens/stitch/pan_labeler_model.hpp` | ca-only | Pan and cut label types, suggestion load report, and helpers. |
| `src/screens/stitch/pan_labeler_detail.hpp` | ca-only | Internal filmstrip, overview bar, and preview bank declarations for Tab 6. |
| `src/screens/stitch/workspace_model.hpp` | adapted | Includes the pan labeler model for the stitch workspace. |
| `src/screens/stitch/workspace_screen_pan_labeler.cpp` | ca-only | Stitch Workspace tab 6: pan and cut labeler layout and wiring. |
| `src/screens/stitch/workspace_screen_pan_labeler_canvas.cpp` | ca-only | Stitch Workspace tab 6: virtualized filmstrip, overview map, and preview compositors. |
| `src/screens/stitch/workspace_screen_pan_labeler_actions.cpp` | ca-only | Stitch Workspace tab 6: async I/O, suggestion triage, playback, undo, and keyboard actions. |
| `src/screens/stitch/workspace_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/stitch/workspace_screen_apply.cpp` | ca-only | Definitions split out of `workspace_screen.cpp`. |
| `src/screens/stitch/workspace_screen_blind_ab.cpp` | ca-only | Definitions split out of `workspace_screen.cpp`. Forwards blind `pack` ID on navigation to `Blind` (#599). |
| `src/screens/stitch/workspace_screen_hitl.cpp` | ca-only | Definitions split out of `workspace_screen.cpp`. Preserves blind pack ID and frozen displayed A/B side order when opening `Inspect` (#599). |
| `src/screens/stitch/workspace_screen_tabs.cpp` | ca-only | Definitions split out of `workspace_screen.cpp`. Emits `current_blind_pack_id()` from Open Blind Packs button (#599). Adds tab 6 Pan & Cut Labeler. |
| `src/screens/stitch/workspace_screen.hpp` | adapted | Preserve digest-bound edits and restore disabled stitch edges. Passes `pack_id` on `open_blind_packs_requested` and adds blind inspect/pack helpers (#599). Declares the pan labeler tab. |
| `src/screens/studio/README.md` | adapted | Measurement, lineup, keyboard shortcuts and board workflow. |
| `src/screens/studio/register.cpp` | verbatim | |
| `src/screens/studio/register.hpp` | verbatim | |
| `src/screens/studio/studio_model.cpp` | verbatim | |
| `src/screens/studio/studio_model.hpp` | verbatim | |
| `src/screens/studio/art_lineup.cpp` | ca-only | Load visible concept locks and align them on a common floor. |
| `src/screens/studio/art_lineup.hpp` | ca-only | |
| `src/screens/studio/model_lineup.hpp` | ca-only | |
| `src/screens/studio/model_editor.cpp` | ca-only | Draft lifecycle, asynchronous preview and export. |
| `src/screens/studio/model_editor.hpp` | ca-only | |
| `src/screens/studio/model_editor_controls.cpp` | ca-only | Interactive height, width, depth and station controls. |
| `src/screens/studio/studio_glb.cpp` | ca-only | Preserve GLB scenes and verify baked vertices. |
| `src/screens/studio/studio_glb.hpp` | ca-only | |
| `src/screens/studio/blender_transfer.cpp` | ca-only | New-file exports, Blender instructions and return validation. |
| `src/screens/studio/card_review.cpp` | ca-only | Exact target preview, source locks and overseer approval through Cast. |
| `src/screens/studio/card_review.hpp` | ca-only | |
| `src/screens/studio/model_lineup.cpp` | ca-only | Bounded model loading, character selection and measurement table. |
| `src/screens/studio/model_stage.cpp` | ca-only | Shared orthographic camera, millimetre grid and overlay tiles. |
| `src/screens/studio/model_controls.cpp` | ca-only | 3D lineup camera and landmark controls. |
| `src/screens/studio/studio_screen.cpp` | adapted | Host the workspace and keep per-character board drafts across selections. |
| `src/screens/studio/studio_screen.hpp` | adapted | Workspace lifetime and shared character selection for boards. |
| `src/screens/studio/studio_workspace.cpp` | ca-only | Shared navigation for measuring art, lineup, boards, Cast and Figure Lab. |
| `src/screens/studio/studio_workspace.hpp` | ca-only | |
| `src/screens/tasks/README.md` | adapted | Documents task attachments, full-resolution inspection and off-thread decoding. |
| `src/screens/tasks/task_image_loader.cpp` | ca-only | Decodes task images on worker threads and drops results for tasks no longer shown. |
| `src/screens/tasks/task_image_loader.hpp` | ca-only |  |
| `src/screens/tasks/task_image_window.cpp` | ca-only | Independent, zoomable views of source images for cards and notes. |
| `src/screens/tasks/task_image_window.hpp` | ca-only |  |
| `src/screens/tasks/register.cpp` | verbatim | |
| `src/screens/tasks/register.hpp` | verbatim | |
| `src/screens/tasks/tasks_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/tasks/tasks_model_detail.hpp` | ca-only | Helpers and private types split out of `tasks_model.cpp`. |
| `src/screens/tasks/tasks_model.hpp` | adapted | A task carries its stored attachments. |
| `src/screens/tasks/tasks_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Note images load through `TaskImageLoader`. |
| `src/screens/tasks/tasks_screen_build.cpp` | ca-only | Definitions split out of `tasks_screen.cpp`. |
| `src/screens/tasks/tasks_screen_cards.cpp` | ca-only | Definitions split out of `tasks_screen.cpp`. |
| `src/screens/tasks/tasks_screen_detail.hpp` | ca-only | Helpers and private types split out of `tasks_screen.cpp`. |
| `src/screens/tasks/tasks_screen.hpp` | adapted | The widget owns a `TaskImageLoader`; cards show attachment thumbnails. |
| `src/screens/telemetry/agent_traces_classroom.cpp` | ca-only | Classroom room layout, desks and session activation. |
| `src/screens/telemetry/agent_traces_classroom.hpp` | ca-only | Classroom widgets for Agent Traces. |
| `src/screens/telemetry/agent_traces_classroom_model.cpp` | ca-only | Groups sessions by repository and computes activity times. |
| `src/screens/telemetry/agent_traces_classroom_model.hpp` | ca-only | Qt-free Classroom room and desk data. |
| `src/screens/telemetry/agent_traces_inspector.cpp` | ca-only | Agent Traces inspector, artifact thumbnails and lightbox. |
| `src/screens/telemetry/agent_traces_model.cpp` | ca-only | Qt-free Agent Traces parsers and CSV export. |
| `src/screens/telemetry/agent_traces_model.hpp` | ca-only | Qt-free Agent Traces snapshot types. |
| `src/screens/telemetry/agent_traces_tab.cpp` | ca-only | Agent Traces tab widget. |
| `src/screens/telemetry/agent_traces_tab.hpp` | ca-only | Agent Traces tab widget. |
| `src/screens/telemetry/agent_traces_v11_model.cpp` | ca-only | Agent Traces status pills, artifacts and watch tiles. |
| `src/screens/telemetry/agent_traces_watch.cpp` | ca-only | Pinned agent watch strip. |
| `src/screens/telemetry/agent_traces_watch.hpp` | ca-only | Pinned agent watch strip. |
| `src/screens/telemetry/register.cpp` | verbatim | |
| `src/screens/telemetry/register.hpp` | verbatim | |
| `src/screens/telemetry/telemetry_model.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/telemetry/telemetry_model_analysis.cpp` | ca-only | Definitions split out of `telemetry_model.cpp`. |
| `src/screens/telemetry/telemetry_model.hpp` | verbatim | |
| `src/screens/telemetry/telemetry_screen.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer. Its requests name the screen as their owner, so a reply after the window closed is dropped. Mounts the Agent Traces tab and pinned watch strip. |
| `src/screens/telemetry/telemetry_screen_render.cpp` | ca-only | Definitions split out of `telemetry_screen.cpp`. |
| `src/screens/telemetry/telemetry_screen.hpp` | adapted | Owns the Agent Traces tab and pinned watch strip. |
| `src/screens/telemetry/telemetry_theme.hpp` | verbatim | |
| `src/screens/telemetry/telemetry_widgets.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/telemetry/telemetry_widgets_charts.cpp` | ca-only | Definitions split out of `telemetry_widgets.cpp`. |
| `src/screens/telemetry/telemetry_widgets_detail.hpp` | ca-only | Helpers and private types split out of `telemetry_widgets.cpp`. |
| `src/screens/telemetry/telemetry_widgets.hpp` | adapted | Uses theme colours so plots follow dashboard appearance settings. |
| `src/screens/time_log/README.md` | ca-only | Hands-on time log: Cross enters daily hand versus delegated minutes (#653). |
| `src/screens/time_log/register.cpp` | ca-only | |
| `src/screens/time_log/register.hpp` | ca-only | |
| `src/screens/time_log/time_log_model.cpp` | ca-only | Qt-free parse of `/time-log`; empty days stay empty. |
| `src/screens/time_log/time_log_model.hpp` | ca-only | |
| `src/screens/time_log/time_log_screen.cpp` | ca-only | Time Log widgets: blank fields until Cross records a day. |
| `src/screens/time_log/time_log_screen.hpp` | ca-only | |
| `src/screens/training/README.md` | adapted | Control port is 8878 (RP: 8877). |
| `src/screens/training/training_model.cpp` | adapted | Matches saved checkpoint samples across runs for side-by-side comparison. |
| `src/screens/training/training_model.hpp` | adapted | Defines run keys, saved samples and the comparison layout. |
| `src/screens/training/training_sample_rows.hpp` | ca-only | Pair saved samples consistently in the comparison grid and slider. |
| `src/screens/training/training_screen.cpp` | adapted | Chart training runs from the selected local record with an accessible table. Colours come from the theme (`src/ui/theme/theme_colors.hpp`). Main buttons have object names. |
| `src/screens/training/training_screen.hpp` | adapted | Chart training runs from the selected local record with an accessible table. |
| `src/screens/workbench/register.cpp` | verbatim | |
| `src/screens/workbench/register.hpp` | verbatim | |
| `src/screens/workbench/workbench_canvas.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/workbench/workbench_canvas_detail.hpp` | ca-only | Helpers and private types split out of `workbench_canvas.cpp`. |
| `src/screens/workbench/workbench_canvas_input.cpp` | ca-only | Definitions split out of `workbench_canvas.cpp`. |
| `src/screens/workbench/workbench_canvas.hpp` | verbatim | |
| `src/screens/workbench/workbench_graph.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/workbench/workbench_graph_detail.hpp` | ca-only | Helpers and private types split out of `workbench_graph.cpp`. |
| `src/screens/workbench/workbench_graph_layout_json.cpp` | ca-only | Definitions split out of `workbench_graph.cpp`. |
| `src/screens/workbench/workbench_graph_starters.cpp` | ca-only | Definitions split out of `workbench_graph.cpp`. |
| `src/screens/workbench/workbench_graph.hpp` | verbatim | |
| `src/screens/workbench/workbench_json.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/workbench/workbench_json_detail.hpp` | ca-only | Helpers and private types split out of `workbench_json.cpp`. |
| `src/screens/workbench/workbench_json.hpp` | verbatim | |
| `src/screens/workbench/workbench_spec.cpp` | adapted | Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/workbench/workbench_spec_detail.hpp` | ca-only | Helpers and private types split out of `workbench_spec.cpp`. |
| `src/screens/workbench/workbench_spec_json.cpp` | ca-only | Definitions split out of `workbench_spec.cpp`. |
| `src/screens/workbench/workbench_spec.hpp` | verbatim | |
| `src/screens/workbench/workbench_widget.cpp` | adapted | Offline message names the default port 8878 instead of :8877. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/workbench/workbench_widget_detail.hpp` | ca-only | Helpers and private types split out of `workbench_widget.cpp`. |
| `src/screens/workbench/workbench_widget_inspector.cpp` | ca-only | Definitions split out of `workbench_widget.cpp`. |
| `src/screens/workbench/workbench_widget_run.cpp` | ca-only | Definitions split out of `workbench_widget.cpp`. |
| `src/screens/workbench/workbench_widget.hpp` | adapted | Declares prompt editing and comparison controls for past runs (#645). |
| `src/screens/whiteboard/register.cpp` | ca-only |  |
| `src/screens/whiteboard/register.hpp` | ca-only |  |
| `src/screens/whiteboard/whiteboard_canvas.cpp` | ca-only | QGraphicsView canvas: note cards and typed relation arrows. |
| `src/screens/whiteboard/whiteboard_canvas.hpp` | ca-only |  |
| `src/screens/whiteboard/whiteboard_core.cpp` | ca-only | Qt-free port of Second-Mind whiteboard board/layout/relations/card-open. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/screens/whiteboard/whiteboard_core_codec.cpp` | ca-only | Definitions split out of `whiteboard_core.cpp`. |
| `src/screens/whiteboard/whiteboard_core.hpp` | ca-only |  |
| `src/screens/whiteboard/whiteboard_screen.cpp` | ca-only | The `whiteboard` screen: picker, palette, canvas, `/ca/whiteboard`. |
| `src/screens/whiteboard/whiteboard_screen.hpp` | ca-only | |
| `src/ui/charts/hub_charts.cpp` | ca-only | Hub chart widgets and rendering. Split into sibling files to keep each .cpp at 500 lines or fewer; definitions unchanged. |
| `src/ui/charts/hub_charts_detail.hpp` | ca-only | Helpers and private types split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts_handoff.cpp` | ca-only | Definitions split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts_heatmap.cpp` | ca-only | Definitions split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts_orion.cpp` | ca-only | Definitions split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts_orion_paint.cpp` | ca-only | Definitions split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts_scrubber.cpp` | ca-only | Definitions split out of `hub_charts.cpp`. |
| `src/ui/charts/hub_charts.hpp` | ca-only |  |
| `src/ui/data/png_graph.hpp` | ca-only | Read the ComfyUI graph stored in a PNG, for Review. |
| `src/ui/data/query_chips.hpp` | verbatim | |
| `src/ui/data/query_desk.hpp` | verbatim | |
| `src/ui/frame/background_job.cpp` | ca-only | Work off the GUI thread for one widget: replaced on restart, cancelled on destruction, never waited for. |
| `src/ui/frame/background_job.hpp` | ca-only | See `background_job.cpp`. |
| `src/ui/frame/inspector_drawer.cpp` | ca-only | Slide-out inspector for the active workspace. |
| `src/ui/frame/inspector_drawer.hpp` | ca-only |  |
| `src/ui/frame/middle_autoscroll.cpp` | ca-only | Middle-button autoscroll for ordinary scroll areas. |
| `src/ui/frame/middle_autoscroll.hpp` | ca-only | |
| `src/ui/frame/layout_store.cpp` | adapted | QSettings organisation and application names come from `ca_control.hpp` so the dashboard never shares an RP dashboard's settings. Filter loads consult the default provider before their fallback. |
| `src/ui/frame/layout_store.hpp` | adapted | A default provider: a screen with no saved filter falls back to the person's `screen_defaults.*` preference. |
| `src/ui/frame/screen_status_strip.cpp` | adapted | The server-down hint names this app's `just app control`; Rogue Play's server and its recipe are gone. |
| `src/ui/frame/screen_status_strip.hpp` | verbatim | |
| `src/ui/frame/workspace_accent_rail.cpp` | ca-only | Workspace accent rail for the dashboard frame. |
| `src/ui/frame/workspace_accent_rail.hpp` | ca-only |  |
| `src/ui/theme/theme_colors.hpp` | ca-only | Theme colours for screens: label tones, rich text, table rows and painting, repainted when the theme changes. |
| `src/ui/theme/density_style.hpp` | ca-only | The application's style with the layout gaps stretched by the density, for a layout nobody gave gaps. |
| `src/ui/theme/theme_metrics.hpp` | ca-only | The theme's sizes for a widget that lays out or paints with its own numbers, and gaps that follow the density. |
| `src/ui/theme/theme_studio_widget.cpp` | ca-only | Theme Studio controls and saved display options. |
| `src/ui/theme/theme_studio_widget.hpp` | ca-only |  |
| `test/app/account_session_test.cpp` | ca-only | Sign-in flows through the real window, chooser and badge. |
| `test/app/local_login_driver.cpp` | ca-only | Test-only Qt plugin that signs in twice through the real local chooser and observes autostart. |
| `test/app/local_login_driver.json` | ca-only | Qt plugin metadata for the chooser test. |
| `test/app/local_login_gui_test.cpp` | ca-only | Create, sign-in and bad-password checks for the machine chooser. |
| `test/app/run_account_session_test.py` | ca-only | Serves a throwaway control server for it and checks bus senders and headers. |
| `test/app/token_store_test.cpp` | ca-only | No keyring: the token stays in memory and in no file. |
| `test/app/image_limits_test.cpp` | ca-only | An image past 256 MB decoded fails at Qt's default and loads after the raise. |
| `test/core/account_test.cpp` | ca-only | `core/account` checks. |
| `test/core/local_account_test.cpp` | ca-only | Account file, key check and layout migration. |
| `test/core/job_list_test.cpp` | ca-only | Which jobs and runs get a row, what it says, its stop path and screen, the order of the list and the strip's line. |
| `test/core/nav_desks_test.cpp` | ca-only | Each desk's screens in order, the pinned three, the two screens on two desks, and which desk shows after a screen is opened. Game Desk includes Time Log (#653). |
| `test/core/theme_test.cpp` | ca-only | Palette, density and contrast regression checks. Finds literal colours in the screen sources; the allowed ones are listed there with reasons. |
| `test/core/theme_metrics_test.cpp` | ca-only | The size table at each text scale, density and corner choice, and that the stylesheet draws the same sizes. |
| `test/core/theme_stylesheet_pin_test.cpp` | ca-only | Fingerprints of the application stylesheet: the stock themes at every density and accent, and a chosen corner radius, the ends of the text scale, a background image and a colour set of one's own. `THEME_PIN_DUMP=1` prints both tables. |
| `test/screens/atlas/shell/atlas_timeline_core_test.cpp` | ca-only | |
| `test/screens/atlas/shell/atlas_timeline_fixture.hpp` | ca-only | Made-up timeline reply. |
| `test/screens/atlas/shell/atlas_timeline_gui_test.cpp` | ca-only | |
| `test/screens/atlas/shell/atlas_theme_gui_test.cpp` | ca-only | The parts of the Atlas that are on the theme (so far the header and the drawer's tab bar) carry no colours of their own and are painted in the theme's. |
| `test/screens/atlas/shell/atlas_today_gui_test.cpp` | ca-only | Every part of the Atlas that reads the day follows a day that is set. |
| `test/screens/private_catalog/catalog_access_gui_test.cpp` | ca-only | Catalog access on unlocks; access off stays locked. |
| `test/screens/private_catalog/private_catalog_live_test.cpp` | ca-only | Real synthetic curator edits, evidence traces and cross-window relock. |
| `test/screens/private_catalog/library_dedup_test.cpp` | ca-only | Synthetic duplicate review. |
| `test/screens/private_catalog/private_catalog_gui_test.cpp` | ca-only | Relock, pending replies, session expiry and the receipt reader. |
| `test/ui/background_job_test.cpp` | ca-only | Results arrive in order on the GUI thread and never after the job was dropped. |
| `test/ui/image_viewers_async_test.cpp` | ca-only | Review, Media and Gallery while their image is still decoding. |
| `test/ui/middle_autoscroll_gui_test.cpp` | ca-only | Middle-button autoscroll starts, moves the bar, and stops. |
| `test/ui/hub_charts_test.cpp` | ca-only | Hub chart rendering and empty states. |
| `test/ui/hybrid_chrome_test.cpp` | ca-only | Workspace frame, inspector and theme controls. |
| `tools/test_run_catalog_pilot.py` | ca-only | Checks personal storage, key resolution, overrides and disposable launcher sessions. |
| `tools/run_catalog_pilot.py` | ca-only | Launch the synthetic catalog with temporary settings and credentials; injects the host fixture into control. `--serve` keeps a personal catalog up for a normal dashboard launch, and personal mode keeps accounts in `CA_HOME`. Also names that control in `CA_TEST_CONTROL_URL` for the guarded test program. |
| `test/app/private_cache_test.cpp` | ca-only | Exercises private preview cache, relock and client restart over loopback. |
| `test/app/ca_gui_smoke_test.cpp` | ca-only | The Agents group in the union shell: nav, `ca-home`, Server defaults, control health against fake servers, palette, single instance, persistence. |
| `test/app/settings_parity_gui_test.cpp` | ca-only | Application Settings against a real window: preview, discard, background, colours, font, shortcuts, start screen, screen defaults, log file and screenshots. |
| `test/app/session_restore_gui_test.cpp` | ca-only | Offscreen GUI tests for shutdown save & scoped startup restore (`off`, `current_tab`, `current_category`, `whole_app`), lazy unvisited preservation, and password field exclusion. |
| `test/app/extract_navigation_test.cpp` | ca-only | Clicks Extract from Overview and checks that the original window stays visible. Opens a generated clip, revisits Extract, and verifies decoded frames via `grab_current_frame()` on desktop platforms. Checks that the screens' own clients aim at the closed port. |
| `test/app/job_list_gui_test.cpp` | ca-only | The list behind the job strip: rows and buttons, in-place updates, keyboard, theme and placement (#636). |
| `test/app/job_list_stage.hpp` | ca-only | What the job list's tests share: a counted check, an event pump and a themed host with the strip at its bottom edge (#636). |
| `test/app/job_list_window_gui_test.cpp` | ca-only | The job list in the window: fed by the window's request for the runs, Open goes to the screen, the Jobs pill's menu opens it (#636). |
| `test/app/main_window_closed_reply_gui_test.cpp` | ca-only | The window is destroyed with each of its own requests still out (health, the status pills, unread tasks, the reminders switch); the late replies must find nobody to call. |
| `test/app/nav_desks_gui_test.cpp` | ca-only | The sidebar's desks in the window: selector, each desk's list and line, badges, jumps, filter, keys, next screen, the saved choice and the settings row. |
| `test/app/nav_desks_restart_gui_test.cpp` | ca-only | The desk across a restart: the saved desk outlives the reopened screen, a launch request is a jump, folded groups survive a desk, a search and a close. |
| `test/app/navigation_contract_gui_test.cpp` | ca-only | Pins the sidebar (id, label, group, order, no shared label) and where each alias and link form lands, ahead of the workspace change. `NAV_CONTRACT_DUMP=1` prints the table. Includes Time Log (#653). |
| `test/app/screen_capture.cpp` | ca-only | Hand-run: saves a picture of every screen and of the two shell dialogs, offscreen, with no server and an empty data folder, for a before-and-after comparison. Refuses an output folder inside a git checkout. |
| `test/app/screen_capture_atlas.cpp` | ca-only | The Atlas pictures of `screen_capture --atlas`: fills the Atlas from the tests' fixtures and takes its views, tabs, toggles, selections, dialogs and pop-out windows. |
| `test/app/screen_capture_atlas.hpp` | ca-only | Interface of the above. |
| `test/app/screen_capture_looks.cpp` | ca-only | `screen_capture` runs itself once for each look, so no picture shows what an earlier look left in the window. |
| `test/app/screen_capture_looks.hpp` | ca-only | Interface of the above. |
| `test/app/shell_dialogs_theme_gui_test.cpp` | ca-only | The command palette and the shortcut help take their colours and sizes from the theme of their window, also when it changes while they are open. |
| `test/app/task_tray_gui_test.cpp` | ca-only | The open-tasks tray covers nothing until it has a task to show, from the moment the window opens. |
| `test/app/density_gaps_gui_test.cpp` | ca-only | Every gap of every screen follows the density, whoever set it. |
| `test/app/theme_sizes_gui_test.cpp` | ca-only | The main window hands its theme's sizes to the widgets in it and keeps them current. |
| `test/app/gui_smoke_test.cpp` | adapted | Also checks the dedicated private catalog screen. Lane 31 compares the restored Extract gallery splitter as a share, since the output gallery pane now takes part of the page. Back, the sidebar and F5 keep the place and draft in Curate. A theme change recolours rows on an open screen. Checks by name that the main buttons of ten screens can be reached with text at 200%, in Review also while two clips are compared. |
| `test/app/run_sandbox_e2e.py` | adapted | Drops `CA_HOME`, `CA_DASHBOARD_TOKEN` and `CA_CONTROL_URL` from the children's environment; imports control through `test/support/control_gate.py` (skips with 77 while control/ does not import); the repo root joins `PYTHONPATH` for `common`. Resolves the pipeline interpreter through `src.shared.pipeline_python`. Names its server to the GUI test in `CA_TEST_CONTROL_URL` as well. |
| `test/app/run_screen_token_test.py` | adapted | Drops `CA_HOME`, `CA_DASHBOARD_TOKEN` and `CA_CONTROL_URL` so the CA data root is `$ROGUE_PLAY_DATA/ca` on both sides; imports control through `test/support/control_gate.py`; both modes skipped gives 77. Hands the driver its account's token in `CA_DASHBOARD_TOKEN`. |
| `test/app/sandbox_e2e_test.cpp` | adapted | The client finds the CA data root as above (no accounts, so no token). Selects the overall vote by name so optional criteria cannot receive it. |
| `test/app/screen_token_test.cpp` | adapted | The client takes the CA data root (`CA_HOME`, else `$ROGUE_PLAY_DATA/ca`), where the control server keeps its accounts, and the token from `CA_DASHBOARD_TOKEN`. |
| `test/app/server_launcher_test.cpp` | adapted | Fake `src.main` is a `ca-control` server with free ports; checks the argv (`--cpu-job-cap`, `--session-kind` included), cwd, `PYTHONPATH=.`, `CA_HOME`; skips (77) without python3; a foreign `/health` service is port busy; a control server asking for sign-in is running, owned or attached. |
| `test/core/ca_control_test.cpp` | ca-only | Data root, `/health` recogniser, names. |
| `test/core/core_json_test.cpp` | verbatim | |
| `test/core/core_test.cpp` | merged | RP's tests with the CA changes: CA accounts store and token variable, CA repo marker, `ca-control` probe cases, 8878 defaults, nav registry with the Agents group; port 8877 is valid when set. Checks host overrides, mounted and standalone app roots. The corrupt-settings case corrupts the account file too. Auth cases assert that no token or name is read from the store. |
| `test/core/settings_store_test.cpp` | ca-only | Catalog, coercion, migration, reset, corrupt files, accounts and two instances. |
| `test/core/settings_parity_test.cpp` | ca-only | Every preference row round-trips; colour, theme option and export/import checks. |
| `test/core/reminder_status_test.cpp` | ca-only |  |
| `test/core/status_bar_model_test.cpp` | adapted | Check the revised parchment palette. |
| `test/core/taskbar_overflow_test.cpp` | ca-only |  |
| `test/screens/agents/ca_home_core_test.cpp` | ca-only |  |
| `test/screens/agents/ca_home_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/atlas/buildings/atlas_building_core_test.cpp` | adapted | The draft-model and world_map checks use `RP_ATLAS_REPO_ROOT` and are skipped, with a message, when the host data is missing. The draft-model check expects a repo-tracked landmark to win over the data dir. Checks `lod_start_distances`. |
| `test/screens/atlas/buildings/atlas_building_gui_smoke_test.cpp` | adapted | Isolates fixtures from shipped models and preserves optional real-model capture. Checks staged collection visibility, filter reset, active GLB and provenance when switching folders. |
| `test/screens/atlas/common/atlas_confidence_look_gui_test.cpp` | ca-only | The confidence helpers of the shell, the map and the building viewer give the text and colours they gave before they read the table. |
| `test/screens/atlas/common/atlas_data_colors_core_test.cpp` | ca-only | Which word is which confidence level, and every value of the three sets. |
| `test/screens/atlas/graph/atlas_graph_core_test.cpp` | adapted | Check generated section 7 node identifiers and the 25-node, 48-edge graph. |
| `test/screens/atlas/graph/atlas_graph_gui_smoke_test.cpp` | adapted | Verify the generated relationship counts with mechanics shown and hidden. |
| `test/screens/atlas/graph/atlas_graph_path_core_test.cpp` | adapted | Resolve the contract relationship by its endpoints and label because the generated map sorts its edges. |
| `test/screens/atlas/graph3d/atlas_graph_3d_core_test.cpp` | adapted | Exercise minimum spacing on a dense squad as the graph expands. |
| `test/screens/atlas/graph3d/atlas_graph_3d_gui_smoke_test.cpp` | adapted | Exercises two-way Atlas filters, motion, map destinations, portrait masking and late replies after closing the window. |
| `test/screens/atlas/map/atlas_change_highlight_core_test.cpp` | verbatim | |
| `test/screens/atlas/map/atlas_core_test.cpp` | adapted | Skips (77) when the host `game/data/world_map` is missing. Asserts the repo icon paths. |
| `test/screens/atlas/map/atlas_map_gui_smoke_test.cpp` | adapted | Skips (77) when the host `game/data/world_map` is missing. |
| `test/screens/atlas/map/atlas_perf_bench.cpp` | verbatim | |
| `test/screens/atlas/map/world_map_test_support.hpp` | verbatim | |
| `test/screens/atlas/scene/atlas_scene_core_test.cpp` | adapted | The shipped world_map block uses `RP_ATLAS_REPO_ROOT` and is skipped, with a message, when the host data is missing. Replays the host's building LOD fixture (a failure, not a skip, when the host is there) and tests the rule file reader and the return band. Its temporary folders carry the process id. |
| `test/screens/atlas/scene/atlas_scene_gui_smoke_test.cpp` | adapted | test_repo_plots: tiers, budget and ground fallback on the committed plots, with plots_* captures. test_shared_lod_rule: the viewport finds the LOD rule file from a folder inside the host, uses its distances, tolerances and buried part, keeps levels for the return band and reports a wrong file. |
| `test/screens/atlas/scene/atlas_scene_live_models_test.cpp` | adapted | Reads the host root from `RP_ATLAS_REPO_ROOT`; skips (77) when `game/data/world_map` is missing. Uses the host's building LOD rule. |
| `test/screens/atlas/scene/atlas_scene_plots_core_test.cpp` | ca-only | |
| `test/screens/atlas/shell/atlas_cast_export_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_cast_export_gui_smoke_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_changes_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_char_sheet_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_char_sheet_gui_smoke_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_commit_diff_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_completeness_core_test.cpp` | adapted | Check the linked squad 2 lore section and retain coverage for a missing section in the shared fixture. |
| `test/screens/atlas/shell/atlas_concordance_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_decisions_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_docs_health_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_open_questions_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_retired_names_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_saved_views_core_test.cpp` | verbatim | |
| `test/screens/atlas/shell/atlas_shell_core_test.cpp` | adapted | Exercise host world-map discovery from a nested submodule. |
| `test/screens/atlas/shell/atlas_shell_gui_smoke_test.cpp` | adapted | Checks generated relationship counts, unavailable, restored and hash-mismatched map plates, and cleanup after an empty index. Checks the authentic locked artwork when the host supplies it. Takes RP `52eca47f0`'s check that an activation during an in-flight index fetch still loads the index. The mock server waits for readable connections before serving requests. |
| `test/screens/atlas/shell/fixtures/lore_commit_diff_sample.json` | verbatim | |
| `test/screens/atlas/shell/fixtures/lore_concordance_retired_sample.json` | verbatim | |
| `test/screens/atlas/shell/fixtures/lore_concordance_sample.json` | adapted | Matches RP `84a7c2eff`, after the pin: the age line quoted from the boss 1 brief follows the current roster ages. |
| `test/screens/atlas/shell/fixtures/lore_decisions_sample.json` | adapted | Matches RP after the pin: Rin's rename (`615d29790`) and her identity line without the youngest-playable claim (`6f4b71898`). |
| `test/screens/atlas/shell/fixtures/lore_docs_links_sample.json` | verbatim | |
| `test/screens/atlas/shell/fixtures/lore_open_questions_sample.json` | verbatim | |
| `test/screens/atlas/tiles/atlas_poster_core_test.cpp` | verbatim | |
| `test/screens/atlas/tiles/atlas_poster_gui_smoke_test.cpp` | adapted | Skips (77) when the host `game/data/world_map` is missing. Waits for the off-thread landmark icons before exporting. Reads the lore index fixture from this repository's `control/`, not the host's. |
| `test/screens/atlas/tiles/atlas_tiles_core_test.cpp` | adapted | Skips (77) when the host `game/data/world_map` is missing. Takes RP's later comment, which no longer counts the buildings. |
| `test/screens/atlas/tiles/atlas_tiles_gui_smoke_test.cpp` | adapted | Skips (77) when the host `game/data/world_map` is missing. |
| `test/screens/bench_review/bench_review_core_test.cpp` | adapted | Checks diff parsing and attempt scoring. |
| `test/screens/bench_review/bench_review_gui_smoke_test.cpp` | adapted | Exercises the attempt and reveal controls. |
| `test/screens/bot_arena/bot_arena_core_test.cpp` | ca-only | HITL bot arena core tests (#651). |
| `test/screens/bot_arena/bot_arena_gui_smoke_test.cpp` | ca-only | HITL bot arena GUI smoke (#651). |
| `test/screens/blind/blind_core_test.cpp` | adapted | Also tests the win-reason reply and request body. |
| `test/screens/blind/blind_gui_smoke_test.cpp` | adapted | Covers compare modes, loupe, pick keys and win reasons. Checks native zoom, pan and fit reset between pairs, pack-specific hints, skipped criteria, restored edits and draft-to-submit consistency. |
| `test/screens/bus/agent_colors_test.cpp` | verbatim | |
| `test/screens/bus/bus_core_test.cpp` | adapted | Cover peer, overseer and legacy question recipients and newest unanswered selection. |
| `test/screens/bus/bus_gui_smoke_test.cpp` | adapted | Exercise waiting indicators, focus and inline answers in the Questions tab. |
| `test/screens/bus/fixtures/project_board_cache.json` | verbatim | |
| `test/screens/bus/fixtures/project_board_live.json` | verbatim | |
| `test/screens/bus/fixtures/project_board_none.json` | verbatim | |
| `test/screens/bus/kanban_core_test.cpp` | verbatim | |
| `test/screens/bus/kanban_gui_smoke_test.cpp` | adapted | Also checks that every card fits its column at each density. |
| `test/screens/ca_board/ca_board_core_test.cpp` | ca-only |  |
| `test/screens/ca_board/ca_board_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_channels/ca_channels_core_test.cpp` | ca-only |  |
| `test/screens/ca_channels/ca_channels_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_chat/ca_chat_core_test.cpp` | ca-only |  |
| `test/screens/ca_chat/ca_chat_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_graph/ca_graph_core_test.cpp` | ca-only |  |
| `test/screens/ca_graph/ca_graph_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_journal/ca_journal_core_test.cpp` | ca-only |  |
| `test/screens/ca_journal/ca_journal_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_memory/ca_memory_core_test.cpp` | ca-only |  |
| `test/screens/ca_memory/ca_memory_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_ops/ca_ops_core_test.cpp` | ca-only |  |
| `test/screens/ca_ops/ca_ops_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_ops/ca_rp_credit_gui_test.cpp` | ca-only | RP connection setup and authorization isolation using a loopback fixture. Covers the dry plan and a cancelled paid call, from the credit case RP added to its screen token test (the panel is an Operations tab here; RP's `credit_screen.hpp` is not imported). |
| `test/screens/ca_ops/ca_s2_screenshots.cpp` | ca-only | Screenshot program for both S2 screens (not a ctest). |
| `test/screens/ca_ops/seed_s2_screens.py` | ca-only | Seeds a scratch CA control through its routes for the screenshots. |
| `test/screens/ca_ops/test_seed_s2_screens.py` | ca-only | The seed script's URL guard (ctest `ca_s2_seed_guard_test`). |
| `test/screens/ca_orchestrate/ca_orchestrate_core_test.cpp` | ca-only |  |
| `test/screens/ca_orchestrate/ca_orchestrate_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_orchestrate/ca_orchestrate_screenshots.cpp` | ca-only | Screenshot program against a scratch CA control (not a test). |
| `test/screens/ca_orchestrate/temp_home.hpp` | ca-only | RAII temp HOME and XDG dirs for the ca_orchestrate test and screenshot mains, removed on exit and on fatal signals. |
| `test/screens/ca_overview/ca_overview_core_test.cpp` | ca-only |  |
| `test/screens/ca_overview/ca_overview_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_overview/ca_test_support.hpp` | ca-only | Fake transport and golden-fixture reader for the S2 tests. |
| `test/screens/ca_schedule/ca_schedule_core_test.cpp` | ca-only |  |
| `test/screens/ca_schedule/ca_schedule_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_schedule/planner_calendar_test.cpp` | ca-only |  |
| `test/screens/ca_settings/ca_settings_core_test.cpp` | ca-only |  |
| `test/screens/ca_settings/ca_settings_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_settings/ca_settings_screenshots.cpp` | ca-only | Screenshot program against a scratch CA control (not a test). |
| `test/screens/ca_settings/seed_ca_settings.py` | ca-only | Seeds a scratch CA control (fake keyring) for the screenshots. |
| `test/screens/ca_settings/test_seed_ca_settings.py` | ca-only | The seed script's URL guard (ctest `ca_settings_seed_guard_test`). |
| `test/screens/ca_tasks/ca_tasks_core_test.cpp` | ca-only |  |
| `test/screens/ca_tasks/ca_tasks_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_tasks/fake_control.hpp` | ca-only | Canned CA control on 127.0.0.1 port 0 for the S2 smoke tests; a reply can be held back. |
| `test/screens/ca_tasks/golden_output.hpp` | ca-only | Reads fixtures/golden outputs for the S2 core tests. |
| `test/screens/ca_tasks/planner_items_test.cpp` | ca-only |  |
| `test/screens/ca_terminals/ca_terminals_browser_test.cpp` | ca-only |  |
| `test/screens/ca_terminals/ca_terminals_core_test.cpp` | ca-only |  |
| `test/screens/ca_terminals/ca_terminals_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_terminals/ca_terminals_screenshots.cpp` | ca-only | Screenshot program against a scratch CA control (not a test). |
| `test/screens/ca_terminals/pty_session_test.cpp` | ca-only |  |
| `test/screens/ca_terminals/scratch_dir.hpp` | ca-only | RAII temp dir for the ca_terminals test programs. |
| `test/screens/ca_topology/ca_topology_gui_smoke_test.cpp` | ca-only |  |
| `test/screens/ca_topology/topology_core_test.cpp` | ca-only |  |
| `test/screens/ballots/ballots_core_test.cpp` | ca-only | Native Ballot & Review Hub core tests. |
| `test/screens/ballots/ballots_gui_smoke_test.cpp` | ca-only | Native Ballot & Review Hub GUI smoke tests. |
| `test/screens/stitch_repair/stitch_repair_core_test.cpp` | ca-only | Manual stitch repair core tests (#652). |
| `test/screens/stitch_repair/stitch_repair_gui_smoke_test.cpp` | ca-only | Manual stitch repair GUI smoke tests (#652). |
| `test/screens/caption_review/caption_review_core_test.cpp` | ca-only | Native caption review. |
| `test/screens/caption_review/caption_review_gui_smoke_test.cpp` | ca-only | Native caption review. |
| `test/screens/cast/cast_card_editor_gui_test.cpp` | ca-only | |
| `test/screens/cast/cast_core_test.cpp` | adapted | Parses the M2 trait map, representation, radar and drift payloads, M3 library counts, and M4 notes. |
| `test/screens/cast/cast_fake_server.hpp` | adapted | Answers `/cast/cards` for the Card Editor tab. |
| `test/screens/cast/cast_fixtures.hpp` | verbatim | |
| `test/screens/cast/cast_gui_smoke_test.cpp` | adapted | Checks Studio character and lineup navigation. Checks view persistence and accessibility. |
| `test/screens/cast/cast_gui_states_test.cpp` | adapted | Checks that a failed health refresh preserves the last good data. |
| `test/screens/cast/cast_gui_wheel_test.cpp` | verbatim | |
| `test/screens/cast/fixtures/composition.json` | verbatim | |
| `test/screens/cast/fixtures/error_invalid_cards.json` | verbatim | |
| `test/screens/cast/fixtures/error_missing_dependency.json` | verbatim | |
| `test/screens/cast/fixtures/error_unknown.json` | verbatim | |
| `test/screens/cast/fixtures/health.json` | verbatim | |
| `test/screens/cast/fixtures/html.json` | verbatim | |
| `test/screens/cast/fixtures/meta.json` | verbatim | |
| `test/screens/cast/fixtures/profile_alder.json` | verbatim | |
| `test/screens/cast/fixtures/profile_alder_storm.json` | verbatim | |
| `test/screens/cast/fixtures/stub.json` | verbatim | |
| `test/screens/cast/fixtures/stub_picked.json` | verbatim | |
| `test/screens/cast/fixtures/suggest.json` | verbatim | |
| `test/screens/cast/fixtures/view_all.json` | verbatim | |
| `test/screens/cast/fixtures/view_forms.json` | verbatim | |
| `test/screens/cast/fixtures/view_staff.json` | verbatim | |
| `test/screens/cast/fixtures/whatif.json` | verbatim | |
| `test/screens/crawl/crawl_core_test.cpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `test/screens/crawl/crawl_gui_smoke_test.cpp` | adapted | crawl jobs are followed to their result; per-source output folder and post limit; query preview before queueing |
| `test/screens/curate/curate_core_test.cpp` | adapted | Also tests the per-area coverage summary. |
| `test/screens/curate/curate_gui_smoke_test.cpp` | adapted | Expose linked art selection in the Curate editor. Reloads, drafts, moves, uploads and late replies against a loopback fake server. |
| `test/screens/curate/curate_live_test.cpp` | adapted | Inbox tags are asserted in their own area and add no coverage. |
| `test/screens/dataset/dataset_core_test.cpp` | adapted | Also checks findings cards, verdict citation and weekly review-time sums (#60). |
| `test/screens/dataset/dataset_gui_smoke_test.cpp` | adapted | Offscreen smoke for findings cards, Select these, and the Same/Same structural hint (#60). |
| `test/screens/daily_sketch/daily_sketch_core_test.cpp` | ca-only | Parses the daily sketch prompt, timer, and saved-only gallery (#655). |
| `test/screens/daily_sketch/daily_sketch_gui_smoke_test.cpp` | ca-only | Offscreen smoke: prompt, timer, blank canvas, empty gallery (#655). |
| `test/screens/drafts/drafts_core_test.cpp` | verbatim | |
| `test/screens/drafts/drafts_gui_smoke_test.cpp` | verbatim | |
| `test/screens/drafts/drafts_live_test.cpp` | verbatim | |
| `test/screens/economy/economy_core_test.cpp` | adapted | Checks card data, request payloads and local evaluation. |
| `test/screens/economy/economy_gui_smoke_test.cpp` | adapted | Checks the blank designer and draft preservation. |
| `test/screens/editor/editor_core_test.cpp` | adapted | Check note payloads, wiki links, math spans and vault paths. |
| `test/screens/editor/editor_gui_smoke_test.cpp` | adapted | Test both editor tabs and note navigation by title or identifier. |
| `test/screens/extract/extract_side_core_test.cpp` | adapted | Cases for allowed dataset folders and the protected Outfits and Provenance. |
| `test/screens/extract/extract_side_gui_smoke_test.cpp` | adapted | Folder-grid and sheet-cutter smoke use PID-unique temp dirs; clear_folder() and a processEvents retry before remove_all so a thumb worker cannot race the cleanup. Exercises gallery Keep/Hide/Undo (#612). Checks that gallery thumbs and the lightbox decode off the GUI thread, and that destroying them mid-decode does not crash. |
| `test/screens/extract/extract_freeze_gui_test.cpp` | ca-only | The Extract side panels never wait for ffmpeg, page loading or file writing; Cancel reports the files that exist. |
| `test/screens/extract/image_cutter_corners_gui_test.cpp` | ca-only | Panel corners moved in Image Sheet survive the reading order, the arrangement, other pages, exports and a restart; Find Panels Again drops them. |
| `test/screens/extract/extract_screen_gui_test.cpp` | ca-only | Extract-tab parity with Image-Toolkit (2026-12-16): offscreen test of the new layout, cut marks, output row, hold menu, queue toggle and tab clamp. |
| `test/screens/extract/extract_side_live_test.cpp` | verbatim | |
| `test/screens/extract/player/mpv_live_test.cpp` | adapted | Skip fixture generation when ffmpeg is unavailable and no RP_LIVE_TEST_VIDEO is provided. |
| `test/screens/extract/player/player_core_test.cpp` | adapted | Configurable mouse-wheel seek step range 10..60000 ms (ui.extract_wheel_seek_ms). |
| `test/screens/extract/player/player_gui_smoke_test.cpp` | adapted | Shows the player and pumps events so offscreen QPA actually realizes the video surface. |
| `test/screens/figure_lab/canvas2d/canvas2d_core_test.cpp` | ca-only | Qt-free test of the 2D canvas core. |
| `test/screens/figure_lab/canvas2d/canvas2d_gui_smoke_test.cpp` | ca-only | Offscreen smoke test of the 2D canvas. |
| `test/screens/figure_lab/core/figure_profile_test.cpp` | ca-only | Qt-free test of the proportion core. |
| `test/screens/figure_lab/core/honest_test.cpp` | ca-only | Qt-free test of the M2 honest-number rules. |
| `test/screens/figure_lab/core/m3_test.cpp` | ca-only | Qt-free test of the M3 adjust, compare, lineup and versions rules. |
| `test/screens/figure_lab/core/m4_test.cpp` | ca-only | Qt-free test of the M4 proxy, blend, handoff, ghost, ripple and plate rules. |
| `test/screens/figure_lab/screen/figure_lab_screen_gui_smoke_test.cpp` | ca-only | Offscreen smoke test of the screen against a fake transport. |
| `test/screens/figure_lab/screen/figure_lab_screen_logic_test.cpp` | ca-only | Request paths, reply reading, body builders, ratio lock and trait map. |
| `test/screens/figure_lab/view3d/figure_m2_mesh_test.cpp` | ca-only | Qt-free test of M2 mesh stations, perimeter and the CPU bench. |
| `test/screens/figure_lab/view3d/anatomy_test.cpp` | ca-only | Analytic section checks and optional read-only cast survey. |
| `test/screens/figure_lab/view3d/proportion_edit_test.cpp` | ca-only | Fixed-ruler and world-coordinate deformation checks. |
| `test/screens/figure_lab/view3d/figure_m4_proxy_test.cpp` | ca-only | Qt-free test of the M4 proxy body, bench v2, lighting and wire span. |
| `test/screens/figure_lab/view3d/figure_view3d_core_test.cpp` | ca-only | Qt-free test of the 3D core. |
| `test/screens/figure_lab/view3d/figure_view3d_gui_smoke_test.cpp` | ca-only | Offscreen smoke test of the 3D view on a synthetic figure. |
| `test/screens/figure_lab/view3d/figure_view3d_real_glb_test.cpp` | ca-only | Reads the host checkout's character GLBs in place; skips without them. |
| `test/screens/figure_lab/view3d/figure_view3d_real_render_test.cpp` | ca-only | Renders one host character GLB in place; skips without it. |
| `test/screens/figure_lab/view3d/synthetic_figure.hpp` | ca-only | Synthetic mannequin for the 3D tests. |
| `test/screens/gallery/gallery_core_test.cpp` | adapted | Checks parsing of the truncated listing flag. |
| `test/screens/gallery/gallery_gui_smoke_test.cpp` | adapted | Checks truncation feedback and rejects late replies from a previous folder. |
| `test/screens/gallery/gallery_live_test.cpp` | verbatim | |
| `test/screens/hpo/hpo_core_test.cpp` | verbatim | |
| `test/screens/hpo/hpo_gui_smoke_test.cpp` | verbatim | |
| `test/screens/hints/hints_core_test.cpp` | ca-only | Parses the hints store; hint stays hidden until requested (#657). |
| `test/screens/hints/hints_gui_smoke_test.cpp` | ca-only | Offscreen smoke: mark, typed diff, hidden hint, review without a patch (#657). |
| `test/screens/inspect/inspect_core_test.cpp` | adapted | Support aligned overlays and asynchronous comparison jobs. |
| `test/screens/inspect/inspect_gui_smoke_test.cpp` | adapted | Support aligned overlays and asynchronous comparison jobs. Loads 4K pairs, late replies, closing mid-decode and all modes by keyboard. |
| `test/screens/inspect/png_spy.json` | ca-only | Metadata of the image plugin in `inspect_gui_smoke_test.cpp`. |
| `test/screens/jobs/jobs_core_test.cpp` | adapted | Checks provider parsing, delayed history and resource estimates. |
| `test/screens/jobs/jobs_gui_smoke_test.cpp` | adapted | The server-down hint names this app's `just app control`; Rogue Play's server and its recipe are gone. Includes the unified job list. |
| `test/screens/jobs/jobs_live_test.cpp` | verbatim | |
| `test/screens/library/library_core_test.cpp` | adapted | Cover parsing and filtering notes, folder names and the vault endpoint. |
| `test/screens/library/library_gui_smoke_test.cpp` | adapted | Verify the vault list reflects the notes supplied to the widget. |
| `test/screens/library/library_live_test.cpp` | verbatim | |
| `test/screens/lore_editor/lore_editor_core_test.cpp` | ca-only | Parses the hand-written atlas store and typed payloads (#649). |
| `test/screens/lore_editor/lore_editor_gui_smoke_test.cpp` | ca-only | Offscreen smoke: typed entry and link fields, planted mismatch display (#649). |
| `test/screens/media/media_core_test.cpp` | adapted | Bind media review to the displayed bytes and separate character fit. |
| `test/screens/media/media_gui_smoke_test.cpp` | adapted | Checks truncation badges and protects the current folder from stale listings. |
| `test/screens/media/media_live_test.cpp` | verbatim | |
| `test/screens/overview/overview_core_test.cpp` | verbatim | |
| `test/screens/overview/overview_gui_smoke_test.cpp` | adapted | Checks overlapping reloads and decoding of review links. |
| `test/screens/overview/overview_live_test.cpp` | verbatim | |
| `test/screens/playtests/playtests_core_test.cpp` | verbatim | |
| `test/screens/playtests/playtests_gui_smoke_test.cpp` | verbatim | |
| `test/screens/playtests/playtests_live_driver.cpp` | adapted | The client takes the CA data root as above and the token from `CA_DASHBOARD_TOKEN`. |
| `test/screens/playtests/run_playtests_live.py` | adapted | Drops `CA_HOME`, `CA_DASHBOARD_TOKEN` and `CA_CONTROL_URL` (CA data root is `$ROGUE_PLAY_DATA/ca`); imports control through `test/support/control_gate.py` (skips with 77 while control/ does not import). Passes the token in `CA_DASHBOARD_TOKEN`. |
| `test/screens/presets/presets_core_test.cpp` | verbatim | |
| `test/screens/presets/presets_gui_smoke_test.cpp` | verbatim | |
| `test/screens/presets/presets_live_test.cpp` | verbatim | |
| `test/screens/practice_drills/practice_drills_core_test.cpp` | ca-only | HITL practice drills (#650) core parse and submit payload. |
| `test/screens/practice_drills/practice_drills_gui_smoke_test.cpp` | ca-only | HITL practice drills (#650) offscreen smoke; wrong attempt stays as written. |
| `test/screens/provenance/provenance_core_test.cpp` | verbatim | |
| `test/screens/provenance/provenance_gui_smoke_test.cpp` | adapted | Checks that a late reload cannot replace the latest result limit. |
| `test/screens/provenance/provenance_live_test.cpp` | verbatim | |
| `test/screens/provenance_join/provenance_join_core_test.cpp` | ca-only | Provenance join core tests. |
| `test/screens/provenance_join/provenance_join_gui_smoke_test.cpp` | ca-only | Provenance join GUI smoke; IsolatedSettings. |
| `test/screens/report/report_core_test.cpp` | adapted | Checks diffs, challenges and verdicts. |
| `test/screens/report/report_gui_smoke_test.cpp` | adapted | Exercises the Mutant Hunt workspace. |
| `test/screens/report_card/fixtures/lora_complete.json` | ca-only | Hand-read recorded LoRA run card (#553). |
| `test/screens/report_card/fixtures/lora_partial.json` | ca-only | Hand-read partial recorded run card (#553). |
| `test/screens/report_card/fixtures/toy.json` | ca-only | Hand-read toy run card (#553). |
| `test/screens/report_card/report_card_core_test.cpp` | ca-only | |
| `test/screens/report_card/report_card_gui_smoke_test.cpp` | ca-only | |
| `test/screens/stage_cursor/stage_cursor_core_test.cpp` | ca-only | #556 alignment, cached/unsampled, cursor. |
| `test/screens/stage_cursor/stage_cursor_gui_smoke_test.cpp` | ca-only | Offscreen overlay gate and shared cursor. |

| `test/screens/research/benchlab/bench_core_test.cpp` | verbatim | |
| `test/screens/research/benchlab/bench_gui_smoke_test.cpp` | adapted | Waits until findChildren reports exactly two OG tiles after rebuild_grid. |
| `test/screens/research/benchlab/bench_web_smoke_test.cpp` | adapted | Checks the run comparison table on two generated runs: every matched cell, four known answers, keyboard, and the kept place. |
| `test/screens/research/benchlab/fixtures/bench_analytics.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_annotations.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_annotations_empty.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_compare_base.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_compare_child.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_configs.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_embedding.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_jobs.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_lineage.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_runs.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_training_demo.json` | verbatim | |
| `test/screens/research/benchlab/fixtures/bench_training_list.json` | verbatim | |
| `test/screens/research/fixtures/comfy_queue.json` | verbatim | |
| `test/screens/research/fixtures/error_409.json` | verbatim | |
| `test/screens/research/fixtures/error_503.json` | verbatim | |
| `test/screens/research/fixtures/gpu_lock_slots.json` | verbatim | |
| `test/screens/research/fixtures/job_done.json` | verbatim | |
| `test/screens/research/fixtures/job_queued.json` | verbatim | |
| `test/screens/research/fixtures/jobs_slots.json` | verbatim | |
| `test/screens/research/fixtures/journal_comfyui_style_recreation.json` | verbatim | |
| `test/screens/research/fixtures/journals.json` | verbatim | |
| `test/screens/research/fixtures/lab_claims.json` | ca-only | Lab tab fixtures for Qt-free parse tests and GUI smoke. |
| `test/screens/research/fixtures/lab_goals.json` | ca-only |  |
| `test/screens/research/fixtures/lab_proposals.json` | ca-only |  |
| `test/screens/research/fixtures/lab_status.json` | ca-only |  |
| `test/screens/research/fixtures/lineage.json` | verbatim | |
| `test/screens/research/fixtures/lineage_v2.json` | verbatim | |
| `test/screens/research/fixtures/run_c3_deleted_image.json` | verbatim | |
| `test/screens/research/fixtures/run_detail.json` | verbatim | |
| `test/screens/research/fixtures/run_g_cfg30_mixed.json` | verbatim | |
| `test/screens/research/fixtures/run_g_steps36_real.json` | verbatim | |
| `test/screens/research/fixtures/run_other_seeds.json` | verbatim | |
| `test/screens/research/fixtures/run_slot_rebased.json` | verbatim | |
| `test/screens/research/fixtures/run_slot_same.json` | verbatim | |
| `test/screens/research/fixtures/run_slot_warn.json` | verbatim | |
| `test/screens/research/fixtures/runs.json` | verbatim | |
| `test/screens/research/fixtures/runs_v2.json` | verbatim | |
| `test/screens/research/graphs/fixtures/object_info_min.json` | verbatim | |
| `test/screens/research/graphs/fixtures/runner_shape_api.json` | verbatim | |
| `test/screens/research/graphs/fixtures/small_api.json` | verbatim | |
| `test/screens/research/graphs/fixtures/ui_format.json` | verbatim | |
| `test/screens/research/graphs/research_graph_editor_gui_smoke_test.cpp` | adapted | Checks that the graph editor starts its workflow file dialogs in the configured host project. A theme change recolours the canvas and its labels stay readable. |
| `test/screens/research/graphs/research_graphs_core_test.cpp` | verbatim | |
| `test/screens/research/research_core_test.cpp` | verbatim | |
| `test/screens/research/research_evidence_gui_smoke_test.cpp` | verbatim | |
| `test/screens/research/research_evidence_test.cpp` | adapted | Expects theme tokens for the status colours. |
| `test/screens/research/research_gui_smoke_test.cpp` | adapted | Five tabs (Lab last); FakeControl serves `/ca/lab` fixtures. A theme change recolours the open screen. |
| `test/screens/research/research_insights_test.cpp` | adapted | Expects theme tokens for the status colours. |
| `test/screens/research/research_lab_core_test.cpp` | ca-only | Qt-free Lab JSON parse. |
| `test/screens/research/research_offscreen_shots.cpp` | verbatim | |
| `test/screens/review/compare_core_test.cpp` | verbatim | |
| `test/screens/review/meta_core_test.cpp` | verbatim | |
| `test/screens/review/png_fixture.hpp` | ca-only | |
| `test/screens/review/png_graph_core_test.cpp` | ca-only | |
| `test/screens/review/review_core_test.cpp` | adapted | Use palette roles, a bounded preview cache and model previews in Review. |
| `test/screens/review/review_gui_smoke_test.cpp` | adapted | Use palette roles, a bounded preview cache and model previews in Review. |
| `test/screens/review/spaced_review_test.cpp` | ca-only | |
| `test/screens/review/review_live_test.cpp` | verbatim | |
| `test/screens/search/search_core_test.cpp` | adapted | Checks cursor serialization and fallback roles for missing or invalid sessions. |
| `test/screens/search/search_gui_smoke_test.cpp` | adapted | Checks that a late preview cannot replace the current search. |
| `test/screens/search/search_live_test.cpp` | verbatim | |
| `test/screens/server/server_core_test.cpp` | merged | RP's tests with default port 8878; a saved port 8877 is kept (it is a setting). |
| `test/screens/server/server_gui_smoke_test.cpp` | merged | RP's tests with default port 8878. |
| `test/screens/server_path/server_path_dialog_test.cpp` | ca-only | Fake transport. |
| `test/screens/server_path/server_path_fields_test.cpp` | ca-only | Each Agents path field opens the picker. |
| `test/screens/stats/stats_core_test.cpp` | adapted | Checks conversions, palette extraction and trial metrics. |
| `test/screens/stats/stats_gui_smoke_test.cpp` | adapted | Exercises blind mixing and the reveal step. |
| `test/screens/stitch/pan_labeler_core_test.cpp` | ca-only | Cut toggle, pan spans, suggestion import, and anonymized JSON round-trip. |
| `test/screens/stitch/pan_labeler_gui_smoke_test.cpp` | ca-only | Offscreen keyboard labelling and anonymized save on synthetic PNGs. |
| `test/screens/stitch/stitch_core_test.cpp` | adapted | Cases for an allowed dataset folder and the protected Provenance. Updates `StitchInputItem` aggregate initializers for zero `-Wmissing-field-initializers` (#597). |
| `test/screens/stitch/stitch_gui_smoke_test.cpp` | adapted | Preserve digest-bound edits and restore disabled stitch edges. Bridge marks a registration-only input (#612). Expects the pan labeler tab. Covers the repair loupe, linked sliders and source-frame residual (#453). |
| `test/screens/stitch/stitch_live_test.cpp` | adapted | Initialize both optional input identifiers for warning-clean builds. |
| `test/screens/studio/studio_core_test.cpp` | verbatim | |
| `test/screens/studio/studio_gui_smoke_test.cpp` | adapted | Checks that workflow errors remain visible regardless of board reply order. |
| `test/screens/studio/studio_workspace_gui_smoke.cpp` | ca-only | Exercise the Studio workspace with synthetic locks and an in-memory mesh. |
| `test/screens/studio/studio_models_gui_smoke.cpp` | ca-only | Interactive lineup, masking, station and variant checks. |
| `test/screens/studio/studio_edit_gui_smoke.cpp` | ca-only | Synthetic edit and handoff smoke test plus a separate Blender integration test, skipped without STUDIO_TEST_BLENDER. |
| `test/screens/studio/studio_card_gui_smoke.cpp` | ca-only | Target selection, stale replies, exact diffs, roles, hash checks and conflicts. |
| `test/screens/studio/studio_glb_tests.cpp` | ca-only | Transformed, indexed, interleaved geometry and pass-through checks. |
| `test/screens/studio/studio_live_test.cpp` | verbatim | |
| `test/screens/tasks/tasks_attachments_gui_test.cpp` | ca-only | Attachment thumbnails, stale-decode drops and the 4K UI-thread stall limit. |
| `test/screens/tasks/tasks_image_window_gui_test.cpp` | ca-only | Native pixel detail, cursor zoom, panning, note and attachment interactions. |
| `test/screens/tasks/tasks_scroll_gui_test.cpp` | ca-only | Scroll position after task actions, filtering and attachment expansion. |
| `test/screens/tasks/tasks_core_test.cpp` | verbatim | |
| `test/screens/tasks/tasks_gui_smoke_test.cpp` | adapted | Checks decoding of query values when following a task link. |
| `test/screens/tasks/tasks_live_test.cpp` | verbatim | |
| `test/screens/telemetry/agent_traces_core_test.cpp` | ca-only | Qt-free Agent Traces parser tests. |
| `test/screens/telemetry/agent_traces_gui_smoke_test.cpp` | ca-only | Offscreen Agent Traces tab smoke test. |
| `test/screens/telemetry/telemetry_core_test.cpp` | adapted | Checks replacement of refreshed rows, study fields and playtest scores. |
| `test/screens/telemetry/telemetry_gui_smoke_test.cpp` | adapted | Also closes the screen with every request pending: a reply must not reach it. Checks that the Agent Traces tab is wired. |
| `test/screens/time_log/time_log_core_test.cpp` | ca-only | Empty day stays empty; recorded minutes parse. |
| `test/screens/time_log/time_log_gui_smoke_test.cpp` | ca-only | Offscreen Time Log smoke: blank fields on an empty day. |
| `test/screens/training/training_core_test.cpp` | adapted | Checks epoch selection and saved sample alignment against a comparison fixture. |
| `test/screens/training/training_gui_smoke_test.cpp` | adapted | Chart training runs from the selected local record with an accessible table. |
| `test/screens/training/training_live_test.cpp` | verbatim | |
| `test/screens/workbench/workbench_core_test.cpp` | adapted | Checks manual prompt metrics and comparison with past runs. |
| `test/screens/workbench/workbench_gui_smoke_test.cpp` | adapted | Checks that Stop reaches the run even when requested before launch completes. Also exercises the manual prompt editor. |
| `test/screens/whiteboard/whiteboard_core_test.cpp` | ca-only |  |
| `test/screens/whiteboard/whiteboard_gui_smoke_test.cpp` | ca-only | |
| `test/support/control_gate.py` | ca-only | Lets the Python-driven tests skip (77) while control/ does not import. |
| `test/support/host_repo.hpp` | ca-only | Skip helper for the Atlas tests that read the host repository's `game/data`, and a run-time lookup of one host file (the recorded runs the Training test reads). |
| `test/support/isolated_settings.hpp` | verbatim | |
| `test/support/hold_jobs.hpp` | ca-only | Keeps every background thread busy, so a test sees a screen while its work waits. |
| `test/support/stall_meter.hpp` | ca-only | Longest time the GUI thread went without returning to its event loop. |
| `test/support/no_live_control.cpp` | ca-only | Built into every test program: before `main()`, points `CA_CONTROL_URL` at a closed port of the process's own (or at the server a runner names in `CA_TEST_CONTROL_URL`), unsets `ROGUE_PLAY_CONTROL_URL` and refuses a live port named by `--port`, `--url` or `RP_*_LIVE_PORT`. |
| `test/support/no_live_control.hpp` | ca-only | The closed port's number, for tests that assert where their clients aim. |
| `test/support/no_live_control_test.cpp` | ca-only | The guard itself (ctests `no_live_control_*`). |
| `test/support/theme_switch.hpp` | ca-only | Changes the theme of an open screen in a test. |
| `test/support/density_round.hpp` | ca-only | Goes round the densities with a screen open, and finds rows that are cut, misplaced or of a stale size. |
| `tools/check_upstream_drift.py` | ca-only | This drift check. |
| `tools/style_literals.py` | ca-only | Counts colours, type sizes, spacing and radii written as literals outside the theme files, by lane, file or code; `--json` for a lint ratchet. Reports only. |
| `tools/test_style_literals.py` | ca-only | The census on small pieces of C++ and a scratch tree (ctest `style_literals_selftest`). |
| `tools/static-analysis/README.md` | verbatim | |
| `tools/static-analysis/baseline.txt` | adapted | Paths of known findings follow code moved into split sibling files; no findings added or removed. |
| `tools/static-analysis/excluded_units.txt` | verbatim | |
| `tools/static-analysis/lsan.supp` | verbatim | |
| `tools/static-analysis/run_static_analysis.py` | verbatim | |
| `tools/test_check_upstream_drift.py` | ca-only | Tests for the drift check on scratch trees (ctest `upstream_drift_selftest`). |
| `CHARTS.md` | ca-only | Document the local plot, the accessible table contract and the settings a run view shows. |
| `src/app/main_window_runs.cpp` | ca-only | Open comparable records from the shared run selection. |
| `src/screens/figure_lab/view3d/figure_slice_probe_cli.cpp` | ca-only | Exercise the Figure Lab section probe from a native command. |
| `src/screens/review/model_preview.cpp` | ca-only | Use palette roles, a bounded preview cache and model previews in Review. |
| `src/screens/review/model_preview.hpp` | ca-only | Use palette roles, a bounded preview cache and model previews in Review. |
| `src/ui/charts/run_curves.hpp` | ca-only | Draw accessible training curves from local measurements, telling a missing range from the server's thinning, and say what is known of the checkpoints. |
| `src/ui/data/art_selection.hpp` | ca-only | Share the selected asset across Curate and Editor. |
| `src/ui/data/run_record.hpp` | ca-only | Read comparable local run records, with the format and status the host's projector gives them. |
| `test/screens/figure_lab/view3d/figure_slice_probe_cli_test.cpp` | ca-only | Exercise the Figure Lab section probe from a native command. |
| `test/screens/private_catalog/library_relations_wheel_gui_test.cpp` | ca-only | Cover link navigation on the relations wheel. |
| `src/app/job_list_panel.cpp` | ca-only | The list behind the job strip: a row per pipeline job, workbench run and review queue, with stop and open-the-screen buttons; rows update in place while the same jobs are listed (#636). |
| `src/app/job_list_panel.hpp` | ca-only | `JobListPanel` and `ElidedLabel`, the one-line label that is cut short instead of widening its window (#636). |
| `src/app/pipeline_status_strip.cpp` | ca-only | The job strip: one line for the pipeline jobs and workbench runs in progress, or for the images that wait for review, a stop button and the button that opens the job list (#600, #636). |
| `src/app/pipeline_status_strip.hpp` | ca-only | The job strip: one line for the pipeline jobs and workbench runs in progress, or for the images that wait for review, a stop button and the button that opens the job list (#600, #636). |
| `src/core/workflow_recipes.cpp` | ca-only | Qt-free settings-only `WorkflowRecipeStore` CRUD and atomic JSON persistence (#600). |
| `src/core/workflow_recipes.hpp` | ca-only | Qt-free settings-only `WorkflowRecipeStore` declarations (#600). |
| `src/screens/deduplicator/screen_handoff.hpp` | ca-only | Builds canonical `rp.selection_manifest.v1` from Deduplicator keepers (#599). |
| `src/screens/extract/gallery/selection_handoff.hpp` | ca-only | Builds canonical `rp.selection_manifest.v1` for Extract -> Stitch handoffs (#597). Hide stays out of the handoff; Bridge is registration-only (#612). |
| `src/screens/extract/image_cutter/auto_panels.cpp` | ca-only | Pure-CPU deterministic border trim, gutter projection, slanted-gutter polygon split, and LTR/RTL reading order (#594). |
| `src/screens/extract/image_cutter/auto_panels.hpp` | ca-only | Deterministic comic/manga `Auto Panels` detector declarations (#594). |
| `src/screens/extract/image_cutter/image_cutter_auto.cpp` | ca-only | `SheetOverlayCanvas` polygon/handle rendering and drag isolation (#594). |
| `src/screens/stitch/stitch_screen_handoff.hpp` | ca-only | Header-only `SelectionManifest` and ordered member preview banner helpers for `StitchWidget` (#597). |
| `src/screens/stitch_repair/README.md` | ca-only | Manual stitch repair (#652): Cross places seams and masks. |
| `src/screens/stitch_repair/register.cpp` | ca-only | Manual stitch repair screen factory (#652). |
| `src/screens/stitch_repair/register.hpp` | ca-only | Manual stitch repair screen factory (#652). |
| `src/screens/stitch_repair/stitch_repair_canvas.cpp` | ca-only | Hand seam/mask canvas with stitch compare views (#652). |
| `src/screens/stitch_repair/stitch_repair_canvas.hpp` | ca-only | Hand seam/mask canvas with stitch compare views (#652). |
| `src/screens/stitch_repair/stitch_repair_model.cpp` | ca-only | Qt-free hand-placed seam/mask document (#652). |
| `src/screens/stitch_repair/stitch_repair_model.hpp` | ca-only | Qt-free hand-placed seam/mask document (#652). |
| `src/screens/stitch_repair/stitch_repair_screen.cpp` | ca-only | Manual stitch repair screen (#652). |
| `src/screens/stitch_repair/stitch_repair_screen.hpp` | ca-only | Manual stitch repair screen (#652). |
| `test/app/pipeline_strip_test.cpp` | ca-only | Offscreen test for the job strip against a canned control server: its line, when it shows, what its stop button asks (#600, #636). |
| `test/core/workflow_recipes_test.cpp` | ca-only | Qt-free unit test for `WorkflowRecipeStore` CRUD, sanitization, and persistence (#600). |
| `test/screens/dataset/dataset_race_test.cpp` | ca-only | Regression test verifying reverse-order stale dataset completion rejection (#599). |
| `test/screens/deduplicator/handoff_test.cpp` | ca-only | Offscreen test for `DeduplicatorScreen` `attach`/`on_activated` and keeper manifest handoff (#599). |
| `test/screens/extract/auto_panels_test.cpp` | ca-only | Offscreen test for LTR/RTL, slanted-gutter splitting, vertex-drag isolation, batch manifest export, and stopping and continuing a batch (#594). Also the recorded panels: read back, kept for other folders, used again for a missing crop. |
| `test/screens/stitch/stitch_handoff_regression_test.cpp` | ca-only | Regression test for JSON array special chars, sidecar filtering, Replace vs Append, manifest Panorama/roles, and blind pack/Inspect order (#597/#599). |
| `src/ui/frame/contact_sheet_keys.hpp` | ca-only | Qt key mapping for the shared contact-sheet triage (#612). |
| `src/ui/frame/content_height.hpp` | ca-only | Keeps a widget as tall as its wrapped contents need at its width. |
| `test/app/api_client_owner_test.cpp` | ca-only | Destroyed owner drops `get_json` and `post_json` replies. |
| `test/app/api_client_timeout_test.cpp` | ca-only | Default `ApiRequest` timeout is finite; a stalled reply times out; explicit `timeout_ms` 0 still waits. |
| `test/core/contact_sheet_triage_test.cpp` | ca-only | Qt-free checks for shot grouping, bulk undo, hidden ledger and Bridge roles (#612). |
| `src/screens/paintover/README.md` | ca-only | Layered painting workflow and test command (#656). |
| `src/screens/paintover/paintover_canvas.cpp` | ca-only | Draws strokes and composites layers over a still. |
| `src/screens/paintover/paintover_canvas.hpp` | ca-only | Canvas input and rendering interface. |
| `src/screens/paintover/paintover_model.cpp` | ca-only | Stores and reloads painted layers and measures coverage. |
| `src/screens/paintover/paintover_model.hpp` | ca-only | Layer, stroke and document types. |
| `src/screens/paintover/paintover_screen.cpp` | ca-only | Connects painting, layer controls and document actions. |
| `src/screens/paintover/paintover_screen.hpp` | ca-only | Paintover widget and screen interface. |
| `src/screens/paintover/register.cpp` | ca-only | Creates the Paintover screen. |
| `src/screens/paintover/register.hpp` | ca-only | Paintover screen factory declaration. |
| `src/screens/stitch_lineage/register.cpp` | ca-only | Creates the Stitch Lineage screen. |
| `src/screens/stitch_lineage/register.hpp` | ca-only | Stitch Lineage screen factory declaration. |
| `src/screens/stitch_lineage/stitch_lineage_model.cpp` | ca-only | Parses stitch outputs and edit history for inspection (#454). |
| `src/screens/stitch_lineage/stitch_lineage_model.hpp` | ca-only | Lineage output and history records. |
| `src/screens/stitch_lineage/stitch_lineage_screen.cpp` | ca-only | Displays the selected output and its edit history. |
| `src/screens/stitch_lineage/stitch_lineage_screen.hpp` | ca-only | Read-only lineage widget and screen interface. |
| `src/screens/today/register.cpp` | ca-only | Creates the Today screen. |
| `src/screens/today/register.hpp` | ca-only | Today screen factory declaration. |
| `src/screens/today/today_core.cpp` | ca-only | Parses the daily summary and builds habit, inbox, grade and task requests. |
| `src/screens/today/today_core.hpp` | ca-only | Daily summary records and request builders. |
| `src/screens/today/today_screen.cpp` | ca-only | Connects daily activity views to control actions. |
| `src/screens/today/today_screen.hpp` | ca-only | Today widget and screen interface. |
| `test/screens/paintover/paintover_core_test.cpp` | ca-only | Tests the layered paintover document. |
| `test/screens/paintover/paintover_gui_smoke_test.cpp` | ca-only | Exercises the Paintover screen offscreen. |
| `test/screens/stitch_lineage/stitch_lineage_core_test.cpp` | ca-only | Tests parsing of stitch lineage records. |
| `test/screens/stitch_lineage/stitch_lineage_gui_smoke_test.cpp` | ca-only | Exercises the read-only lineage screen offscreen. |
| `test/screens/today/today_core_test.cpp` | ca-only | Tests daily summary parsing and action payloads. |
| `test/screens/today/today_gui_smoke_test.cpp` | ca-only | Exercises Today controls offscreen. |
| `test/screens/training/checkpoint_compare_fixture.json` | ca-only | Saved run samples for checkpoint comparison tests. |
| `src/screens/figure_lab/core/sketch_proportion.cpp` | ca-only | Calculates proportion errors from marked points (#644). |
| `src/screens/figure_lab/core/sketch_proportion.hpp` | ca-only | Sketch measurements and comparison types. |
| `src/screens/figure_lab/screen/sketch_check_panel.cpp` | ca-only | Sketch input and proportion feedback panel. |
| `src/screens/figure_lab/screen/sketch_check_panel.hpp` | ca-only | Sketch check panel interface. |
| `src/screens/workbench/workbench_prompt_compare.hpp` | ca-only | Manual prompt statistics and diff types (#645). |
| `test/screens/figure_lab/core/sketch_proportion_test.cpp` | ca-only | Tests the sketch proportion calculations. |
