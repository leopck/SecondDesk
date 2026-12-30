# SecondDesk Design

This document describes how SecondDesk works: process boundaries, the shared
encrypted connection, helper protocols, launcher core and Win32 GUI, installer,
tests, and build steps.

## 1. Goals and boundaries

SecondDesk combines thin forks of Sunshine (host service) and Moonlight
(client) behind one Windows launcher, one installer, and local helper tools:

- Keep Sunshine's capture/encode pipeline and Moonlight's decode/input path.
- Carry clipboard, shared folder, print, and microphone traffic inside
  Sunshine's existing paired HTTPS port instead of opening new ports.
- Keep all launcher decisions in portable C++17 (`launcher/src/core/`) so they
  build and run unit tests on Linux and Windows.
- Stay GPLv3 with clear attribution and no bundled third-party kernel drivers.

Non-goals: Windows Server multi-user RDS, unlocked independent sessions behind
`Win+L`, Kerberos SSO, smart-card redirection, or a custom Windows printer
driver.

## 2. Repository layout

```text
SecondDesk (GPLv3)
├── launcher/
│   ├── src/core/             portable C++17 (no Windows headers)
│   │   ├── ini.*                 ordered INI parser and serializer
│   │   ├── computer_store.*      saved computers and last_host migration
│   │   ├── host_sharing_config.* sunshine.conf parser and safe updater
│   │   ├── launcher_config.*     launcher.ini load/save/migration, InstallRole
│   │   ├── profile_manager.*     Work/Game/Custom profiles, CLI builder
│   │   ├── hotkey_manager.*      12 actions, presets, recording, --hotkeys
│   │   ├── service_session.*     PRODUCTIVITY_SERVICE parser, helper argv
│   │   ├── sunshine_controller.* host service status and plain summaries
│   │   ├── ui_layout_check.*     overlap, clipping, and text-fit checks
│   │   └── png_writer.*          dependency-free RGB PNG encoder
│   ├── src/win32/            native Win32 GUI (SecondDeskLauncher.exe)
│   └── tests/                unit tests (test_launcher_core)
├── plugins/
│   ├── webdav-bridge/        SecondDeskWebDav.exe + tests
│   ├── print-relay/          SecondDeskPrintRelay.exe + tests
│   ├── mic-bridge/           SecondDeskMicBridge.exe + tests
│   ├── driver-manager/       SecondDeskDriverManager.exe + tests
│   └── curtain-mode/         SecondDeskCurtain.exe + tests
├── installer/                Inno Setup 6 unified installer (SecondDesk.iss)
├── scripts/                  engine staging, Windows install smoke, rebase
├── formal/                   Lean 4.37.1 abstract protocol models
└── upstream/                 pinned thin fork submodules
```

## 3. Process and privilege boundary

Windows UAC and lock-screen capture need a privileged service, while video
decoding and the launcher UI stay unprivileged:

```text
Unprivileged user session                       Privileged service boundary
+----------------------------------------+      +------------------------------+
| SecondDeskLauncher.exe (asInvoker)     |      | SunshineService (LocalSystem)|
|  - 3 places: Computers, This PC,       | SCM  |  - sunshine.exe host engine  |
|    Settings                            |<---->|  - capture, encode, input    |
|  - read-only SCM + loopback HTTPS      |HTTPS |  - /productivity/bulk server |
|  - Job Object for loopback helpers     |      |  - config/sunshine.conf      |
| Moonlight.exe (user session)           |      +------------------------------+
|  - video, audio, input, bulk client    |                     ^
+----------------------------------------+                     |
        |  narrow elevated helper only when needed             |
        +--- ShellExecuteW "runas" --service-action -----------+
```

- `SecondDeskLauncher.exe` declares `asInvoker` in `app.manifest`.
- If the account lacks SCM permission to start or stop `SunshineService`, the
  launcher asks for UAC consent for `SecondDeskLauncher.exe --service-action
  start|stop|restart`, which performs only that SCM action and exits.
- During installation (already elevated), the installer runs
  `SecondDeskLauncher.exe --enable-host-sharing` to add missing sharing keys
  to `sunshine.conf` and restart `SunshineService`.
- On **This PC**, the launcher reads `sunshine.conf` with plain read-only file
  access. If the file is missing or unreadable without administrator rights,
  the UI omits the sharing status line.

## 4. Shared encrypted connection and services

All productivity traffic shares one TLS connection upgraded on Sunshine's
existing HTTPS port:

```text
GET /productivity/bulk HTTP/1.1
Connection: Upgrade
Upgrade: productivity-bulk/1
X-Productivity-Token: <64 hex digits>
```

- **Auth**: the host generates a 32-byte random token per `/launch` or
  `/resume` and returns it in `<productivityBulkToken>`. The host verifies the
  token in constant time, verifies the TLS peer certificate matches the active
  session's paired `client_cert`, checks the session is live, and allows at
  most one attached bulk connection. Otherwise it returns 403 and closes.
- **Framing**: little-endian 12-byte header (`u8 type | u8 flags | u16 res=0 |
  u32 stream_id | u32 length`) with `OPEN`, `ACCEPT`, `REJECT`, `DATA`,
  `WINDOW`, `FIN`, `RESET`, `PING`, and `PONG`. Client ids are odd; host ids
  are even. At most 64 open streams; 256 KiB default window (1 MiB max); 16 KiB
  DATA chunks round-robin with control frames and high-priority streams (`mic`)
  sent first. The mux implementation (`mux.{h,cpp}`) is mirrored byte-for-byte
  between Sunshine and Moonlight.
- **Timeout and reconnect**: the host closes a silent connection after 45 s.
  Losing the bulk connection does not end the video stream: services report
  unavailable, clipboard falls back to ENet, and the client reconnects after
  1, 2, 4, 8 s and then every 15 s while streaming.
- **Services allowlist** (all loopback `127.0.0.1` only):

| Service | Opened by | Host side | Client side | Default port |
|---|---|---|---|---|
| `clipboard/1` | sender | clipboard engine | clipboard engine | in-process |
| `drive/1` | host | listens on `productivity_drive_port` | connects to WebDAV helper | 8090 |
| `print/1` | host | listens on `productivity_print_port` | connects to print receiver | 9100 |
| `mic/1` (high prio) | client | connects to `productivity_mic_port` | listens for mic sender | 9200 |

- **Host flags**: `productivity_drive`, `productivity_print`, and
  `productivity_mic` default to off in Sunshine. Disabled services reject
  `OPEN` and the client prints `PRODUCTIVITY_SERVICE <name> unavailable
  host-disabled` on stdout.
- **Client CLI**: `--services "drive=8090;print=9100;mic=9200"` enables only
  the listed services. The client prints `PRODUCTIVITY_SERVICE <name>
  <ready|unavailable> [reason]` on stdout for the launcher.
- **Private protocol IDs**: feature bits `0x00100000..0x01000000`
  (`CLIPBOARD_V1`, `COMBINED_DISPLAY_V1`, `CLIPBOARD_EXT_FORMATS_V1`,
  `PRODUCTIVITY_BULK_V1`, `PER_MONITOR_V1`) and clipboard control message type
  `0x5580` avoid collisions with upstream Sunshine/Moonlight PRs. RC6 and RC7
  clipboards are not compatible with each other.

## 5. Per-monitor streams and hotkeys

- **Per-monitor mode (`--displays separate`)**: the primary client session
  requests `GET /displaylist` on the host, maps host monitors to local
  monitors with a pure layout function, and starts one secondary client
  process per extra monitor (`--secondary --display <Name> --display-map ...`),
  waiting for `PRODUCTIVITY_READY` from each before starting the next. Each
  stream encodes at its own display size with bitrate split by pixel count
  (2 Mbps floor). Pinned sessions use virtual-desktop mouse coordinates when
  `<ProductivityDisplay>` is present in the launch response.
- **Combined mode (`--displays combined`)**: Sunshine composes all host
  monitors into one frame; Moonlight spans one borderless window across local
  monitors.
- **Hotkeys (`--hotkeys`)**: 12 actions (`quit`, `ungrab`, `fullscreen`,
  `stats`, `mousemode`, `cursor`, `minimize`, `pastetext`, `regionlock`,
  `quitexit`, `keyboardgrab`, `hud`). Canonical modifier order is
  `Ctrl+Alt+Shift+Win+<Key>`. Function keys `F1`-`F24` can stand alone; other
  keys require at least one modifier. `Ctrl+Alt+Delete` and duplicates are
  rejected. The launcher passes `--hotkeys` on the command line only; no
  Moonlight INI file is exported.

## 6. Helper programs

All enabled client helpers start inside a Windows Job Object configured with
`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Fresh random tokens go through stdin
pipes (`--password-stdin` / `--token-stdin`) so secrets never appear on
process command lines.

### 6.1 Shared-folder helper (`SecondDeskWebDav.exe`)

- Serves one local folder over HTTP/WebDAV on `127.0.0.1` only.
- Supports HTTP Basic (`--user`, `--password` / `--password-stdin`) and Bearer
  (`--token` / `--token-stdin`) auth with constant-time comparison.
- Normalizes request paths and rejects `..`, encoded separators, backslashes,
  control characters, and symlinks escaping the root.
- Windows `net use Z: http://127.0.0.1:8090/share /user:seconddesk <token>`
  uses HTTP Basic auth over the host's loopback `drive/1` listener.

### 6.2 Print helper (`SecondDeskPrintRelay.exe`)

- Not a Windows printer driver: the host side (`--host`) watches a spool
  directory for `.pdf` files and sends each finished file over loopback TCP to
  `127.0.0.1:9100`; the client side (`--client --print`) saves and prints it
  via `ShellExecuteW(..., L"print", ...)`, which requires an installed PDF
  print handler.
- Wire frame: 8-byte magic `SDPDF01\0`, 32-bit big-endian token length, 64-bit
  big-endian PDF size (<= 64 MiB), 32-byte SHA-256 digest, token bytes, and
  PDF payload (must start with `%PDF-`).
- **One-byte status answer**: after verifying magic, token, header, SHA-256,
  saving, and invoking the print handler, the receiver writes one
  `ReceiveStatus` byte back on the same TCP socket and closes it. The sender
  waits up to 60 s for that byte.
- **Retry**: the spool watcher deletes a PDF only after the receiver answers
  `ReceiveStatus::Received`. On any error (disconnected tunnel, wrong code,
  missing PDF print handler), the file stays in the spool folder and is
  retried every 5 s (`kRetryDelay`).

### 6.3 Microphone helper (`SecondDeskMicBridge.exe`)

- Loopback TCP only (the old unencrypted UDP mode was removed). Uses
  `TCP_NODELAY` and 48 kHz, 16-bit signed, 1-channel PCM (480 samples = 10 ms
  per frame).
- **Frame format**: 4-byte magic `SDM1`, 16-bit little-endian sample count
  (1..960), then `count` 16-bit little-endian samples. `FrameParser`
  reassembles frames across arbitrary TCP splits and rejects bad magic or
  invalid counts.
- **`PlayoutBuffer`**: outputs silence until `targetSamples` (default 3 frames
  = 30 ms) have arrived, and again after running dry. When queued audio
  exceeds `maximumSamples` (default 15 frames = 150 ms) after a stall, it
  drops old samples down to `targetSamples` so delay stays bounded.
- **Device buffer**: on Windows, the WASAPI render sink keeps 20 ms
  (2 frames = 960 samples) queued in the playback endpoint (design total ~30
  ms playout + 20 ms device buffer; not measured on real hardware).
- **One sender at a time**: `runReceiver` accepts one TCP sender, plays until
  EOF, invalid data, device failure, or stop, then closes the socket and loops
  to accept the next sender.
- **Device reopen**: the sender (`runSender`) opens the default microphone
  only while connected. If capture fails (unplugged or changed device), it
  drops and reopens the default microphone after 200 ms. If the receiver's
  playback device fails, it closes the sender socket so the sender reconnects;
  with `--wait`, the sender retries connecting every 250 ms.

### 6.4 Optional driver manager and privacy curtain

- `SecondDeskDriverManager.exe`: lists third-party driver notices and licenses
  (`sudovda`, `usbipd-win`, `usbip-win2`, `winfsp`), checks role rules, and
  verifies SHA-256 and Authenticode signatures before running an official
  installer downloaded by the user. No driver is bundled.
- `SecondDeskCurtain.exe`: blanks physical monitors with topmost curtain
  windows and monitor power-off while virtual displays stay capturable; a
  parent-PID watchdog and RAII cleanup restore monitors on exit.

## 7. Launcher core and Win32 GUI

`seconddesk_launcher_core` contains all portable logic:

- `IniDocument`: ordered UTF-8 INI parser/serializer (handles BOM, CRLF, `#`/`;`
  comments, rejects malformed lines).
- `ComputerStore`: saved computers (`[computer <id>]`), validation, duplicate
  address checks, and migration from legacy `[launcher] last_host`.
- `HostSharingConfig`: parses and updates `sunshine.conf` using Sunshine's
  exact comment, multi-line `[...]` list, and boolean rules; appends missing
  `productivity_* = enabled` lines without altering existing lines, comments,
  or user-disabled keys.
- `LauncherConfig`: unified `%LOCALAPPDATA%\SecondDesk\launcher.ini`
  load/save, RC6 and earlier RC7 migration, graceful recovery from corrupted
  files, plus `InstallRole` (`Workstation`, `ClientOnly`, `HostOnly`).
- `ProfileManager`: Work (`productivity-444`), Game (`gaming-low-latency`),
  and Custom profiles; `DisplayMode` (`separate`/`combined`/`one`);
  `formatQualitySummary`; `buildStreamCommandArguments` and
  `buildPairCommandArguments`.
- `HotkeyManager`: 12 contract actions, 3 presets (`seconddesk-simple`
  default), `evaluateRecordedKey`, `virtualKeyToHotkeyName`, and conflict
  detection.
- `ServiceSessionTracker`: parses `PRODUCTIVITY_SERVICE` stdout lines, maps
  `host-disabled`, `host unsupported`, `port busy`, and `connection lost` to
  plain words, formats random tokens and 4-digit PINs, and builds secret-free
  helper argument lists.
- `UiLayoutCheck` and `PngWriter`: overlap, clipping, and text-fit validation
  plus a dependency-free uncompressed RGB PNG writer.

The Win32 GUI (`launcher/src/win32/`) is a thin native layer:

- Per-monitor DPI (`PER_MONITOR_AWARE_V2`) and live dark/light theme following
  Windows `AppsUseLightTheme` and `WM_SETTINGCHANGE`.
- Standard Win32 `"BUTTON"` controls with `BS_OWNERDRAW` and
  `SetWindowSubclass` hover tracking give screen readers a real button role
  and window text, visible focus rings, surface-matched corners (`SurfaceBg`),
  and `IsDialogMessageW` keyboard navigation.
- Buttons size from measured text using the same `HFONT` and chrome padding
  used during paint.
- Closing the window while a stream is running hides the window without asking
  and keeps the stream and its helpers running until the client process exits.
- `--ui-test <dir>` opens all three places (and all four Settings sub-tabs) in
  dark and light themes at 100% (96 DPI) and 150% (144 DPI) with sample data,
  presses every navigation button via `BM_CLICK`, audits every visible control
  for overlaps, clipping, empty button names, and button/label text fit, and
  writes PNG screenshots without starting engines or touching user settings.

## 8. Unified installer

`installer/SecondDesk.iss` (Inno Setup 6) builds one installer for x64 and
ARM64 Windows:

- Compile-time checks fail if any launcher, helper, Moonlight, or Sunshine
  payload is missing. CI includes a negative test proving a missing engine
  fails `iscc`.
- Installs only the matching Moonlight architecture and deletes `portable.dat`
  so Moonlight uses standard per-user settings.
- On Workstation and Host Only, installs the Sunshine MSI quietly via
  `msiexec`, runs `SecondDeskLauncher.exe --enable-host-sharing` when the
  default-checked `host_sharing` task is selected, and optionally sets
  `HKLM\SYSTEM\CurrentControlSet\Services\WebClient\Parameters\BasicAuthLevel`
  to `2` when the unchecked `webclient_http` task is selected (saving the old
  value under `HKLM\Software\SecondDesk` and restoring or deleting it on
  uninstall).

## 9. Tests and verification scope

- **Linux unit tests (CI)**: `launcher` core tests (GCC and Clang with
  `-Wall -Wextra -Wpedantic -Werror`) and `plugins` CTest suite (`webdav`,
  `print_relay`, `mic_bridge`, `driver_manager`, `curtain`, `remoteapp`).
- **Linux end-to-end integration tests**: real Moonlight bulk worker, real
  Sunshine bulk server code, and real SecondDesk helpers tested together for
  two-way clipboard, 60 MB file transfer each way, 12 concurrent downloads,
  7 MB print job, microphone byte stream, and reconnect.
- **Windows CI (`windows-build-and-test`, `windows-installer-smoke`)**:
  - Builds launcher and all plugins with MSVC `/W4`, runs both CTest suites,
    and runs `SecondDeskLauncher.exe --ui-test` (uploading screenshots as an
    artifact).
  - Verifies pinned engine SHA-256 digests (`engines.lock`), compiles the
    installer, and proves a missing engine fails compilation.
  - Runs `scripts/test-windows-install.ps1`: silent install/uninstall for
    Workstation, Client Only, Host Only, upgrade override preservation, and
    Host with `host_sharing` off; checks `Moonlight.exe --version`,
    `https://127.0.0.1:47990`, installed `--ui-test`, installed print helper
    (3 MB PDF unchanged), shared-folder upload/download, and microphone
    helpers staying running without an audio device.
- **Lean 4 (`formal/`)**: checks small abstract models (clipboard filtering,
  AIMD bounds, mouse hover-settle, WebDAV path rules, backoff) with
  `AxiomCheck` confirming no `sorry` or custom axioms. These proofs do not
  verify the C++ code.
- **Not yet tested**: two real PCs, real monitors (rotation, mixed HDR),
  latency, Windows WebClient drive mapping, a real physical printer, audible
  microphone sound through a virtual audio cable, and UI pairing end to end.

## 10. Build and test commands

### Launcher

```bash
cmake -S launcher -B build/launcher -DCMAKE_BUILD_TYPE=Release
cmake --build build/launcher --parallel
ctest --test-dir build/launcher --output-on-failure
```

### Plugins

```bash
cmake -S plugins -B build/plugins -DCMAKE_BUILD_TYPE=Release
cmake --build build/plugins --parallel
ctest --test-dir build/plugins --output-on-failure
```

### Helper CLI reference

| Tool | Primary flags |
|---|---|
| `SecondDeskWebDav.exe` | `--root DIR --port 8090 (--token TOKEN \| --token-stdin \| --user USER (--password PASS \| --password-stdin))` |
| `SecondDeskPrintRelay.exe` | Host: `--host --spool-dir DIR --connect HOST:PORT (--token TOKEN \| --token-stdin)`; Client: `--client --bind ADDR:PORT (--token TOKEN \| --token-stdin) [--print \| --output-dir DIR]` |
| `SecondDeskMicBridge.exe` | Client: `--client --connect HOST:PORT [--wait]`; Host: `--host --bind ADDR:PORT` |
| `SecondDeskDriverManager.exe` | `--mere-aggregate --role workstation\|client\|host [--select ID] [--install-file PATH --sha256 HEX]` |
| `SecondDeskCurtain.exe` | `--parent-pid PID` |

### Unified installer (Windows)

```bat
python scripts\stage_engines.py --lock engines.lock --dest dist\windows
iscc installer\SecondDesk.iss
```

### Lean 4 models

```bash
cd formal
lake build
lake build AxiomCheck
```

### Rebase thin forks

```bash
scripts/rebase-upstream.sh --check
scripts/rebase-upstream.sh --rebase
```
