# Android companions

The repository contains two independent Android Studio projects. Both talk to
the live Python control service (`control/`), not to the deleted Tauri app.

| Companion | Project directory | Debug build | Control contract |
| --- | --- | --- | --- |
| Agent Assistants Remote Launcher | `android/` | `cd android && ./gradlew :app:assembleDebug` | TCP JSON on port 5555 |
| [Rogue Play Remote](rogue-play/README.md) | `android/rogue-play/` | `cd android/rogue-play && ./gradlew :app:assembleDebug` | HTTP JSON on port 8878 |

Rogue Play Remote is the HTTP companion: `GET /health`, board, tasks, jobs and
bus routes, with `Authorization: Bearer <account-token>`. Its default port is
8878 (`DEFAULT_CONTROL_PORT` in
`android/rogue-play/app/src/main/kotlin/com/rogueplay/remote/viewmodel/MainViewModel.kt`).
The rest of this file describes the Remote Launcher in `android/`.

## Remote Launcher

Kotlin + Jetpack Compose app (`com.codingassistants.remotelauncher`). It opens
a TCP socket to control's Android listener and sends newline-delimited JSON.
The default port is 5555 (`parseHostPort` in `MainViewModel.kt`). Port 5555 is
used unless the address includes `:port`.

The first request must be `Authenticate`. The token must match
`CA_TCP_AUTH_TOKEN` (Settings, or the environment). An unauthenticated client
is rejected.

### Features

- Connect to control's TCP listener on the LAN
- Select LLM models and configure agent roles
- Submit a task, cancel it, and send input when an agent asks
- Watch task events
- List and resolve pending wakes
- Restore a verified cloud-sync snapshot (download-only)

### Requirements

- Android 7.0 (API 24) or higher (`minSdk` 24)
- Control running (`just control` or `just start`) with the TCP listener started
- Pairing token `CA_TCP_AUTH_TOKEN`
- Phone and PC able to reach each other on the listener address

Port 5555 binds `0.0.0.0` by default
(`control/src/agents/listeners/tcp_server.py`). HTTP control stays on 8878.

## Building the launcher

Requires JDK 17 or higher (the Gradle JVM target is 17) and the Android SDK.

```bash
cd android
./gradlew :app:assembleDebug
```

The APK is `app/build/outputs/apk/debug/app-debug.apk`. From Android Studio,
open the `android` directory, wait for Gradle sync, then
Build → Build Bundle(s) / APK(s) → Build APK(s).

## Usage

### 1. Start control and the TCP listener

1. Start control: `just control`, or `just start` and use the dashboard Server
   screen.
2. Start the TCP listener from the dashboard: **Agents → Orchestrate →
   Remote control bridge → Start server**. That calls
   `POST /ca/listeners/tcp/start` (overseer). The same card shows the LAN
   address from `GET /ca/listeners/ip`.
3. Note the address (for example `192.168.1.100:5555`) and the pairing token.

The listener is owned by control
(`control/src/agents/routes/listeners.py`).

### 2. Connect from Android

1. Launch Remote Launcher.
2. Enter the IP address (optional `:port`).
3. Enter the pairing token.
4. Tap Connect.

### 3. Configure agents

After connecting, the model selection screen can:

- View available LLM models from configured providers
- Add or remove agent roles
- Select provider and model for each role
- Attach prompt, rule, workflow and skill files from the workspace
- The default roles are Planner, Developer and Reviewer

### 4. Execute tasks

1. Open the task execution screen.
2. Enter the task description.
3. Launch the sequence.
4. Watch status and events. Submit input when the agent asks. Cancel from the
   app if needed.

## Snapshot restore (S13, download-only)

The phone does not upload, merge journals, or take a Hub lock. Copy the
32-byte `cloud-sync.key` and hashed CAS1 objects (64-hex names) into the
app-private tree, then tap **Restore snapshot** (works without a TCP
connection).

- Key: `Android/data/com.codingassistants.remotelauncher/files/keys/cloud-sync.key`
- Inbox: `.../files/sync/inbox/<64-hex>`
- Staging: `.../files/sync/staging/restore/`

Invalid ciphertext or a bad manifest fails closed. Live `hub.db` on the
phone is never replaced. See `docs/moon/android-snapshot-restore.md`.

## Network

- Port 5555 must be reachable from the phone
- The launcher manifest sets `usesCleartextTraffic` true
- Pairing is required; the token is not optional

## Troubleshooting

### Connection failed

- Confirm control is running and the Orchestrate card shows the TCP server as
  started
- Check the IP and port
- Confirm the pairing token matches `CA_TCP_AUTH_TOKEN`
- Check that a firewall is not blocking 5555 (`ss -tlnp | grep 5555`)

### Models not loading

- Confirm providers and keys in dashboard Settings → Credentials
- Confirm the TCP session authenticated

### Task not starting

- Check control's log
- Confirm the workspace directory exists
- Confirm MCP configuration is valid JSON

## Protocol

Newline-delimited JSON on TCP 5555. Wire types live in
`android/app/src/main/kotlin/com/codingassistants/remotelauncher/network/TcpClient.kt`
and `control/src/agents/listeners/`.

### Request types

- `Authenticate` — required first message; token must match `CA_TCP_AUTH_TOKEN`
- `GetModels` — fetch available LLM models
- `StartTask` — start a task with agent configuration
- `CancelTask` — cancel the running task
- `SubmitInput` — submit user input when an agent asks
- `GetStatus` — current task status
- `GetPendingWakes` — pending wakes
- `ResolveWake` — approve or reject a wake
- `GetAgentResources` — prompts, rules, workflows and skills for the workspace

### Response types

- `ModelsList`
- `TaskStarted`
- `TaskEvent`
- `TaskComplete`
- `Status`
- `Error`
- `PendingWakesList`
- `WakeResolved`
- `AgentResourcesList`

## Development

```
android/
├── app/
│   ├── src/main/kotlin/com/codingassistants/remotelauncher/
│   │   ├── MainActivity.kt
│   │   ├── network/
│   │   │   ├── TcpClient.kt
│   │   │   └── ProviderCatalog.kt
│   │   ├── sync/
│   │   ├── ui/
│   │   │   ├── ConnectionScreen.kt
│   │   │   ├── DashboardScreen.kt
│   │   │   ├── ModelSelectionScreen.kt
│   │   │   ├── SnapshotScreen.kt
│   │   │   └── TaskExecutionScreen.kt
│   │   └── viewmodel/
│   │       ├── MainViewModel.kt
│   │       └── SnapshotRestoreViewModel.kt
│   └── src/main/res/
├── rogue-play/                 # Rogue Play Remote (HTTP, port 8878)
├── build.gradle.kts
└── README.md
```

- Kotlin, Jetpack Compose, Material 3
- Java sockets / Ktor network for TCP
- Kotlinx Serialization
- Coroutines and Flow
- BouncyCastle for CAS1 ChaCha20-Poly1305 on API 24

## License

Same as parent project
