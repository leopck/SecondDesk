# SecondDesk Design

This document describes how SecondDesk is put together: its process and
privilege boundaries, how the upstream forks stay rebaseable, how the launcher
and installer are structured, what the Lean 4 proofs cover, and what is
deliberately out of scope.

## 1. Goals and non-goals

SecondDesk aims to be one cohesive Windows remote-desktop product for both
productivity work and low-latency gaming while preserving the strengths of
Sunshine and Moonlight:

- Keep the native DXGI capture -> hardware encoder -> low-latency UDP video
  path and Moonlight's decoder/input stack.
- Add productivity features that `mstsc` users expect. Rich clipboard and
  multi-monitor support exist in the engine forks. Drive, print, and
  microphone redirection wait for the bulk connection. Third-party driver
  entries only launch official installers downloaded by the user.
- Present one launcher, one installer, saved profiles, and ergonomic
  customizable hotkeys.
- Stay clearly GPLv3 with visible attribution, corresponding source, and
  trademark-clean SecondDesk branding.

Non-goals and platform boundaries are listed in section 9.

## 2. Repository and component map

```text
SecondDesk (umbrella, GPLv3)
├── launcher/
│   ├── src/core/          pure C++17, no Windows headers, unit-tested
│   │   ├── ini.*          ordered INI parser/serializer
│   │   ├── computer_store.*    saved computers, pairing/last-used, migration
│   │   ├── launcher_config.*   unified launcher.ini load/save/migration/recovery
│   │   ├── profile_manager.*   profiles, DisplayMode, stream/pair CLI builders
│   │   ├── hotkey_manager.*    presets, chord parser, key recording, --hotkeys
│   │   ├── service_session.*   PRODUCTIVITY_SERVICE parser, helper argv, tokens
│   │   ├── sunshine_controller.*  service status abstraction + plain summaries
│   │   ├── ui_layout_check.*   control overlap and clipping audit
│   │   ├── png_writer.*        dependency-free RGB PNG encoder for --ui-test
│   │   └── plugin_registry.*   helper tools + third-party driver catalog
│   └── src/win32/         native Win32 light/dark GUI (SecondDeskLauncher.exe)
├── plugins/               Phase 2-4 user-mode C++17 tools and tests
├── installer/             Inno Setup unified installer
├── formal/                Lean 4.37.1 models, proofs, AxiomCheck
├── scripts/               rebase-upstream.sh
└── upstream/              git submodules pinned to thin fork branches
    ├── sunshine/          LizardByte/Sunshine fork (productivity/windows)
    ├── moonlight-qt/      moonlight-stream/moonlight-qt fork
    └── moonlight-common-c/ moonlight-stream/moonlight-common-c fork
```

SecondDesk-specific code lives outside the upstream trees. Upstream changes
are small, focused topic commits on the `productivity/windows` branches, so
rebasing onto new upstream `master` commits stays predictable.

## 3. Process and privilege isolation boundary

Windows UAC and lock-screen capture require a privileged service, while
decoding untrusted network video should not run privileged. SecondDesk keeps
these roles in separate OS processes:

```text
Unprivileged user session                         Privileged service boundary
+------------------------------------------+      +--------------------------------+
| SecondDeskLauncher.exe (asInvoker)       |      | SunshineService (LocalSystem)  |
|  - 5 Win32 views, profiles, hotkeys      |      |  - sunshine.exe host engine    |
|  - SCM status query (read)               | SCM  |  - DXGI capture / encoders     |
|  - https://127.0.0.1:47990 probe         |<---->|  - input injection             |
|  - launches tools and Moonlight          | HTTPS|  - clipboard host transport    |
|                                          |      |  - config in <Sunshine>\config |
| Moonlight.exe (user session)             |      |  - LocalSystem token           |
|  - video decode, audio, input, GUI       |      +--------------------------------+
+------------------------------------------+               ^
        |  UAC helper only for SCM start/stop/restart       |
        +-------- ShellExecuteW "runas" -> --service-action-+
```

Key rules:

1. `SunshineService` is registered by the Sunshine MSI and runs as
   `LocalSystem`. It captures UAC prompts and the lock screen. The launcher
   and Moonlight never run as `SYSTEM` or `LocalSystem`.
2. The launcher manifest requests `asInvoker` (`launcher/src/win32/app.manifest`).
   Its SCM query uses `SC_MANAGER_CONNECT` + `SERVICE_QUERY_STATUS`, which is
   normally allowed for an unprivileged user.
3. Start/stop/restart call `StartServiceW` / `ControlService`. If the account
   lacks permission, the backend returns `elevationRequired`. The GUI then
   asks for UAC consent and launches `SecondDeskLauncher.exe
   --service-action start|stop|restart` elevated. That narrow helper performs
   only the SCM operation and exits. The GUI keeps running unprivileged.
4. HTTPS status probing uses `WinHTTP` to `https://127.0.0.1:47990` only.
   The probe rejects non-loopback URLs; self-signed loopback signatures are
   accepted for the liveness check only. The Web UI opens in the user's
   browser.
5. The unified installer runs elevated only during installation/uninstallation
   (Program Files and service registration). It invokes the Sunshine MSI
   quietly via `msiexec`; the MSI's deferred custom actions
   (`Impersonate="no"`) execute in the MSI server context as `LocalSystem`
   and register/start `SunshineService`.
6. Phase 3 driver installation is delegated to `SecondDeskDriverManager.exe`.
   It runs unprivileged for catalog and license/source notices. When given
   `--install-file` and `--sha256`, it verifies the separately downloaded
   installer's SHA-256 digest and Authenticode signature, checks the role
   matrix, and starts the official installer elevated via `ShellExecuteEx`
   `runas`. Driver add-ons are independent third-party works, not linked into
   SecondDesk (GPLv3 mere aggregate).

## 4. Upstream submodule and rebase model

`.gitmodules` pins three forks:

| Submodule | Fork | Branch | Upstream |
|---|---|---|---|
| `upstream/sunshine` | `leopck/Sunshine` | `productivity/windows` | `LizardByte/Sunshine` `master` |
| `upstream/moonlight-qt` | `leopck/moonlight-qt` | `productivity/windows` | `moonlight-stream/moonlight-qt` `master` |
| `upstream/moonlight-common-c` | `leopck/moonlight-common-c` | `productivity/windows` | `moonlight-stream/moonlight-common-c` `master` |

Rules:

- Product glue (launcher, installer, plugins, formal models, docs) stays in
  the umbrella repo. Upstream trees carry only streaming/protocol changes and
  bug fixes needed by SecondDesk.
- Each fork branch is a thin stack of topic commits rebased onto upstream
  `master`, never a permanent merge-heavy fork. `scripts/rebase-upstream.sh`
  fetches upstream `master` for all three repos, reports ahead/behind counts
  (`--check`), rebases clean branch heads (`--rebase`), and stops with exact
  recovery commands on conflicts.
- The shared native clipboard core is byte-identical in both repositories:
  - `upstream/sunshine/src/productivity/clipboard.h` ==
    `upstream/moonlight-qt/app/productivity/clipboard.h`
  - `upstream/sunshine/src/productivity/clipboard.cpp` ==
    `upstream/moonlight-qt/app/productivity/clipboard.cpp`
  - `upstream/sunshine/src/productivity/DESIGN.md` ==
    `upstream/moonlight-qt/app/productivity/DESIGN.md`
  `--rebase` runs `cmp` on all three pairs and fails on any difference. The
  UI adapters in each repository stay separate so neither app depends on the
  other's GUI toolkit.
- The umbrella repo pins submodule commits. After a fork rebase, the main
  agent commits the updated submodule pointers and release manifests together
  so source tags match every binary artifact.

## 5. Launcher core design

`seconddesk_launcher_core` is pure C++17 with no `<windows.h>` dependency. It
builds and runs tests on Linux and Windows.

### 5.1 INI document

`IniDocument` preserves section and key insertion order, parses UTF-8 with
optional BOM and CRLF, ignores `#`/`;` comments, and rejects malformed lines.
All profile, hotkey, and launcher state serialization flows through it.

### 5.2 Profile manager

`ProfileManager` ships two validated defaults:

- `Productivity 4:4:4` (`productivity-444`): 2560x1440 @ 60 fps, 50 Mbps,
  YUV 4:4:4, clipboard on, span all displays on, AIMD bitrate on,
  static-screen refinement on, fullscreen-desktop window, system-key capture
  in fullscreen.
- `Gaming Low-Latency` (`gaming-low-latency`): 1920x1080 @ 60 fps, 25 Mbps,
  4:2:0, V-Sync off, frame pacing on, game optimizations on, clipboard off,
  single display, static refinement off, system-key capture always.

Serialization uses Moonlight's `[streamsettings]` key names and Sunshine's
host key names (`clipboard_sync`, `adaptive_bitrate`,
`static_screen_refinement`) so the same profile can drive both sides.
`toMoonlightCliArguments` maps a profile to `Moonlight.exe stream <host>
<app> ...` flags for Quick Stream (`--resolution`, `--fps`, `--bitrate`,
`--yuv444`/`--no-yuv444`, `--hdr`/`--no-hdr`, `--vsync`/`--no-vsync`,
`--frame-pacing`/`--no-frame-pacing`, `--game-optimization`,
`--display-mode`, `--audio-config`, `--capture-system-keys`,
`--video-codec`, and optional mouse flags).

### 5.3 Hotkey manager

`HotkeyManager` models the 12 contract actions: `quit`, `ungrab`, `fullscreen`,
`stats`, `mousemode`, `cursor`, `minimize`, `pastetext`, `regionlock`,
`quitexit`, `keyboardgrab`, and `hud`. It formats chords with canonical
modifier order `Ctrl+Alt+Shift+Win+<key>`. Other keys need a modifier;
`F1`-`F24` can stand alone. The parser rejects unknown keys, duplicates,
multiple keys, and `Ctrl+Alt+Delete`. Three presets, custom edits, empty
chords, and conflict detection feed one `--hotkeys` value for Quick Stream.
The launcher saves contract names in its own INI file and migrates the RC6
names on the next save. There is no exported Moonlight configuration file.
Unknown future action keys remain ignored.

### 5.4 Sunshine status controller abstraction

`SunshineStatusController` is independent of Win32:

- `SunshineServiceBackend` (interface): `queryService`, `start`, `stop`,
  `restart`, `webUiUrl`, `openWebUi`.
- `LocalHttpsProbe` (interface): `probe(url, timeoutMs)` returning
  reachability, HTTP status, version, and error.
- `SunshineStatusController`: combines SCM state with a loopback HTTPS probe
  only when `ServiceState::Running`, derives health (`Ready`,
  `WebUiUnreachable`, `ServiceDown`, `Unknown`), maps Win32
  `SERVICE_STATUS` numeric states, produces user summaries, and propagates
  `elevationRequired` results.

The Win32 implementation (`win32_sunshine.cpp`) uses the SCM for
`SunshineService` and WinHTTP for `https://127.0.0.1:47990`. Unit tests use
fake backend/probe implementations to cover all state combinations and
operation paths.

### 5.5 Plugin and driver registry

`PluginRegistry` is pure data plus role logic:

- Five product tool entries: `webdav-bridge`, `print-relay`, `mic-bridge`,
  `driver-manager`, and `curtain-mode`. The first three have
  `launchable=false`; the interface says **Not available yet** and does not
  start them until the bulk connection lands.
- Four driver add-ons with the exact DriverManager allow matrix:
  - `sudovda` (Host Only, Workstation)
  - `usbipd-win` (Client Only)
  - `usbip-win2` (Host Only)
  - `winfsp` (Client Only, Workstation)
  Each has upstream URL, license text, source offer URL, `requiresAdmin=true`,
  and `bundled=false`. The interface states that these entries only launch an
  official installer that the user downloads. They do not download a driver.
- `InstallRole` (`Workstation`, `ClientOnly`, `HostOnly`) and `RoleScope`
  rules (`Client` = Client Only or Workstation; `Host` = Host Only or
  Workstation; `Both` = all roles; `ClientOnly`; `HostOnly`).
- `buildDriverManagerArguments` builds `--mere-aggregate --role <role>
  [--select <id>]` (one `--select` per invocation) and fails on unknown,
  duplicated, multiple, or role-incompatible ids, matching
  `SecondDeskDriverManager` verification.

### 5.6 Win32 GUI and `--ui-test`

`SecondDeskLauncher.exe` (built only on Windows) uses raw Win32 + GDI,
C++17, with no external GUI dependencies:

- Process: `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)`,
  `uxtheme.dll` `AllowDark` mode, title bar theme via `DwmSetWindowAttribute`,
  and live light/dark theme detection from `AppsUseLightTheme` plus
  `WM_SETTINGCHANGE`.
- Controls and accessibility: standard Win32 `"BUTTON"` controls with
  `BS_OWNERDRAW` and `SetWindowSubclass` hover tracking give screen readers a
  real button role and real window text (`GetWindowTextW`), with clear focus
  rings and full `IsDialogMessageW` keyboard navigation.
- Three places: `Computers`, `This PC`, and `Settings` (four sub-tabs:
  `Shortcuts`, `Quality`, `Shared folder`, `About & Licenses`). Plain words are
  used everywhere outside `About & Licenses`. Errors appear inline next to the
  control that failed.
- Helper lifecycle (`win32_process.*`): enabled helpers start on loopback
  before the stream inside a Windows Job Object with
  `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Fresh random tokens go over stdin pipes
  (`--password-stdin` / `--token-stdin`), never on process command lines. The
  streaming client stays outside the Job Object; closing the launcher window
  during a stream hides the window without asking and keeps the stream and its
  helpers alive until the stream ends.
- Automated CI check (`--ui-test <dir>`): runs with deterministic sample data
  without touching user settings or starting engines. It switches between dark
  and light themes at 100% (96 DPI) and 150% (144 DPI) scale, presses every
  navigation button via `BM_CLICK`, audits every visible control for overlaps,
  clipping, and empty button names via `core::checkControlLayout`, and writes
  PNG screenshots via `core::encodeRgbPng`. Windows CI runs it both from the
  build output and from the installed copy during the silent installer smoke
  test.

## 6. Streaming engine changes in the forks

The forks implement the Phase 1 streaming behavior while keeping stock
compatibility:

- **Clipboard transport**: encrypted control V2 message type `0x5505`, 28-byte
  cleartext-header payload header (version, flags, transfer id, format id,
  total bytes, chunk offset, then at most 16 KiB data). Flags `START=1`,
  `END=2`, `ACK=4`, `ABORT=8`; even transfer ids host -> client, odd
  client -> host; bounded in-flight bytes; contiguous offsets; temporary-file
  assembly for large transfers and archives.
- **Representations**: kinds 1-7 base formats, kinds 8-9 extended (SVG, XML
  Spreadsheet). Capability flags gate extended formats: `LI_FF_CLIPBOARD_V1`
  / `ML_FF_CLIPBOARD_V1`, plus
  `LI_FF_CLIPBOARD_EXT_FORMATS_V1 = 0x00400000` and
  `ML_FF_CLIPBOARD_EXT_FORMATS_V1 = 0x00000040`. Peers without the extended
  bit receive only base kinds (RC3/RC4 compatible). Receivers skip unknown
  future kinds with bounds validation instead of dropping the whole snapshot.
- **ACL/echo/staging**: per-client clipboard permission (`Off`,
  `HostToClientOnly`, `Bidirectional`), sequence-based echo suppression,
  and <= 4 MiB in-memory staging fast path; larger data and archives stage to
  `%TEMP%` with SHA-256 validation.
- **Combined display**: DXGI Desktop Duplication composes all host outputs
  into one encoded frame; Moonlight spans a single borderless window across
  local displays and uses relative mouse input. Invalid/cloned/overlapping or
  rotated layouts fail explicitly rather than silently dropping monitors.
- **Video control**: AIMD bitrate controller (`x0.85` on sustained loss with
  cooldown, additive +5% recovery after clean windows, floor bounds) and
  static-screen refinement tracker (max two extra encodes, motion resets).
- **Mouse hover settle**: unreliable absolute hover moves are followed by a
  single reliable settle move after ~40 ms; button presses flush exact
  reliable coordinates first.

## 7. Unified installer design

`installer/SecondDesk.iss` (Inno Setup 6.3+) implements:

- Role page after directory selection: Workstation, Client Only, Host Only.
  Role drives `[Files]` `Check:` functions and is stored in
  `HKLM\Software\SecondDesk\Role`. `/ROLE=workstation|client|host` supports
  unattended installs and skips the page.
- `PayloadDir` defaults to `..\dist\windows`. Compile-time checks reject every
  missing launcher, plugin, Moonlight, or Sunshine payload. There is no skip
  flag or bypass. CI downloads all four locked engine assets and verifies
  their SHA-256 before compilation. A negative CI build removes Moonlight and
  requires compilation to fail.
- Payload layout: launcher at `{app}`, both Moonlight architectures in the
  staged payload, matching machine architecture under `{app}\client`, Sunshine
  MSIs under `{app}\host\sunshine`, helpers under `{app}\tools`, and legal
  files under `{app}\licenses`.
- Portable mode: staging strips Moonlight's `portable.dat`, and install deletes
  any old marker. `app/main.cpp` redirects QSettings to the current directory
  when this marker exists. The launcher's current directory is `{app}\client`,
  so retaining it would write under Program Files and divide settings from an
  existing install. Standard per-user settings are the required behavior.
- Host service installation: `msiexec /i <arch MSI> /qn /norestart` run after
  files copy; MSI deferred custom actions register/start the isolated
  `SunshineService` LocalSystem service. Arch selection uses ARM64 process
  environment variables.
- Driver add-ons: unchecked task tree; each selected add-on allowed on the
  role launches `SecondDeskDriverManager.exe --mere-aggregate --role <role>
  --select <id>` (one `--select` per invocation), and the group task alone
  opens the catalog without `--select`.
- Uninstall: runs `msiexec /x` on the matching MSI before files are removed.
  Host install and uninstall failures are errors, with MSI logs preserved.
- Post-install: optional launch of `SecondDeskLauncher.exe`.
- Windows CI: silently installs each role separately. It checks payload files,
  `Moonlight.exe --version`, service registration, HTTPS response, launcher
  lifetime, silent uninstall, and service removal. Failure logs are artifacts.

## 8. Lean 4 formal verification scope

`formal/` is a self-contained Lean 4.37.1 project (no Mathlib) whose default
targets build `SecondDesk` and `AxiomCheck`.

Modules and invariants:

| Module | Modeled behavior | Key theorems |
|---|---|---|
| `SecondDesk/ClipboardProtocol.lean` | Representation kinds, extended-format filtering, skip-unknown parsing, sequence echo suppression, ACL, flight-window pump | `filterForPeer_rc3_compat`, `parseSkipUnknown_preserves_known`, `no_echo_after_remote_apply`, `acl_off_blocks_all`, `acl_readonly_blocks_client_write`, `pump_preserves_flight_bound`, `pump_strictly_advances_or_blocks` |
| `SecondDesk/VideoControl.lean` | AIMD bitrate bounds and clean-window recovery; static refinement max 2 repeats | `zero_loss_preserves_target`, `aimd_step_preserves_bounds`, `aimd_trace_preserves_bounds`, `refinement_count_le_two`, `refinement_stops_after_two`, `motion_resets_refinement` |
| `SecondDesk/MouseProtocol.lean` | Hover/drag/click/settle state machine on `CTRL_CHANNEL_MOUSE` | `drag_move_always_reliable`, `click_flushes_exact_reliable_coords_first`, `settle_clears_pending_and_emits_exact_coords` |
| `SecondDesk/MstscExtensions.lean` | WebDAV path segment normalization, reconnect exponential backoff, privacy curtain lifecycle | `normalizePath_no_parent_escape`, `backoff_bounded`, `user_cancel_terminates`, `teardown_always_restores` |

`AxiomCheck.lean` uses `Lean.Util.CollectAxioms` to verify every key theorem
depends only on standard Lean axioms (`propext`, `Quot.sound`,
`Classical.choice`) and never `sorryAx` or a custom `axiom`; it also prints
`#print axioms` for each theorem. CI builds both targets and fails if any
`sorry`/`sorryAx` token, custom `axiom` declaration, or disallowed axiom
appears.

Scope boundary: the proofs verify protocol/state invariants of abstract
models, not full C++ semantics, compiler code generation, Win32 API behavior,
or GPU/driver correctness. Native Win32 clipboard tests, C++ unit/integration
tests, Lean proofs, and live two-PC runs are complementary evidence.

## 9. Limits and security notes

- No desktop-Windows multi-user RDS; that requires Windows Server RDS and is
  blocked by desktop EULA/kernel behavior.
- No locked-host independent session. `Win+L` switches to Winlogon; the
  curtain/virtual-display path requires an unlocked logged-in session.
- Drive, print, and microphone redirection are not available in the launcher.
  Their low-level helpers need the bulk connection to work across PCs.
- Phase 3 drivers require their own signed drivers and licenses. SecondDesk
  enforces role direction and SHA-256 verification and displays license/source
  URLs, but does not sign or relicense third-party drivers.
- Loopback WebDAV is intended for local WebClient mounting or an explicit
  tunnel. It is not an internet-facing file server.
- Clipboard supports documented formats only; OLE object graphs, virtual
  files, private formats, ACLs/ADS/reparse points in archives are rejected or
  not preserved.
- Live hardware validation of latency, loss adaptation, GPU multi-monitor
  composition, and real clipboard applications remains required before
  deployment claims.
