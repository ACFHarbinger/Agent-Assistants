> **Imported from [Second-Mind](https://github.com/ACFHarbinger/Second-Mind) `7cc17f3` (2026-12-12 native port).** Tauri/React/Rust paths below are the historical source. Agent-Assistants destinations, owning lanes, and the canonical priority order live in [second_mind_merge.md](../roadmaps/second_mind_merge.md). CozoDB stays; Python reaches it through pycozo / cozo-embedded. Qt screens and the Python control service replace the Tauri shell.

# A1-25: isolated Linux tray walkthrough

Issue [#36](https://github.com/ACFHarbinger/Second-Mind/issues/36), 2026-10-08, S065. The tray **can** be exercised under Xvfb with a real Plasma StatusNotifier host. This is an X11 observation, not acceptance of all desktop platforms.

## Build and isolation

Used the existing release executable at `Second-Mind/target/release/second-mind`, SHA-256 `fc28bbfe0f044768d29981ee13e26af4877b4aa190b45b5f313d6c126b73a704` (file timestamp 2026-10-07 23:09 Lisbon). It was not rebuilt for this walkthrough; the exact source revision embedded in that pre-existing artifact is not independently attested. The review source checkout was `1e2850a`; its tray implementation last changed in `8d136d8`.

The application used a new empty store and remained at the first-run wizard. No vault was selected and setup was not completed. Xvfb was 1440×900×24, KWin ran without compositing, and the session had its own D-Bus address and temporary XDG config, data, cache and runtime directories. `GDK_BACKEND=x11`, `QT_QPA_PLATFORM=xcb`, `XDG_SESSION_TYPE=x11` and `WEBKIT_DISABLE_COMPOSITING_MODE=1` were set; `WAYLAND_DISPLAY` was unset.

The private bus allowed local sends/ownership but had **no service activation directories**. Desktop services were started explicitly on it. Neither the owner's running desktop nor its app database/autostart configuration was used or changed. Plasma initially displayed the default Desktop folder's shortcuts in the disposable desktop; the private containment was then pointed at an empty temporary directory. No shortcut was activated. For repeat runs, configure the private desktop folder before starting Plasma.

## Required host startup order

Start these processes within the same long-lived isolated-session script (and retain their PIDs for cleanup):

1. `kwin_x11 --replace` with `KWIN_COMPOSE=N`.
2. `/usr/lib/x86_64-linux-gnu/libexec/kactivitymanagerd` and `kded6`.
3. After `org.kde.kded6` owns its bus name, load its watcher:

   ```bash
   gdbus call --session --dest org.kde.kded6 --object-path /kded \
     --method org.kde.kded6.loadModule statusnotifierwatcher
   ```

4. Start `plasmashell`, then the application. Wait for the panel to appear.

`kded5` is the wrong generation on this Plasma 6 installation. Starting Plasma without its activity manager aborts shell loading. Starting the watcher only after Plasma did not produce a usable icon in the initial attempt. Starting it before Plasma did.

Use `xvfb-run -a` for display allocation. Export the temporary `DISPLAY`, `XAUTHORITY` and private `DBUS_SESSION_BUS_ADDRESS` into every inspection command; never let an inspection fall back to the owner's bus or display. Keep evidence and app state under that session's temporary directory. Do not launch login/autostart services or complete setup as part of this tray-only check.

The host can be checked without clicking:

```bash
gdbus call --session --dest org.kde.StatusNotifierWatcher \
  --object-path /StatusNotifierWatcher \
  --method org.freedesktop.DBus.Properties.GetAll org.kde.StatusNotifierWatcher
```

It returned `IsStatusNotifierHostRegistered: true` and one item ending in `/org/ayatana/NotificationItem/tray_icon_tray_app_main`. The item exported an icon path inside the temporary runtime directory and its DBusMenu object. Screenshots were captured using `import -window root` and inspected. All menu actions below were actual pointer clicks through the host, not synthetic DBusMenu action calls.

## Observations

| Action | Observed result |
| --- | --- |
| Right-click the icon | Menu visibly contained Show or hide Second Mind, Jot to Inbox, Background reminders, and Quit Second Mind. |
| Show or hide, twice | Main window disappeared, process stayed alive, and the same main window returned on the second selection. |
| Jot to Inbox | Jot window opened above HQ with its textarea focused. Escape hid it. No capture was submitted in this pass. |
| Background reminders, on | Checkmark appeared and the HQ status changed from Reminders off to Reminders on. DBusMenu `GetLayout` reported `toggle-state: 1`. Plasma provided the notification service; no delivery was scheduled. |
| Background reminders, off | Checkmark cleared and HQ returned to Reminders off. |
| Left-click the icon | Opened the same menu; did **not** toggle HQ. |
| Window close button | HQ hid, process remained alive, and the tray menu could still be opened. |
| Quit Second Mind from that menu | Process exited and `RegisteredStatusNotifierItems` became empty. |

![Tray menu with reminders checked and matching HQ status](assets/tray-menu-x11.png)

## Remaining acceptance

Left-click behavior is tracked in [#159](https://github.com/ACFHarbinger/Second-Mind/issues/159). The application asks for no menu on left-click and listens for a left-button tray event, but the locked `tray-icon` 0.24.1 documents the menu-on-left-click option as unsupported on Linux. No backend replacement was made.

**Owner decision (2026-10-08):** on Linux the menu is the accepted way in. **Show or hide Second Mind** in the menu toggles the HQ window, and a left-click that opens the menu is not a defect. Direct left-click toggling remains the expected behavior on Windows and macOS, which are untested.

This run did not test login autostart, native Wayland, macOS, Windows, persistence across restart, notification delivery, a timed first run, or the entire slice-1 scenario. The broad quality gate remains open. No application code or schema changed.
