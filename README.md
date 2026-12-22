# SecondDesk

SecondDesk is a GPLv3 unified productivity and low-latency gaming remote
desktop for Windows. It packages thin, rebaseable forks of
[Sunshine](https://github.com/LizardByte/Sunshine) (host) and
[Moonlight](https://github.com/moonlight-stream) (`moonlight-qt` +
`moonlight-common-c`, client) behind one native launcher, one installer, and
a set of user-mode tools that close practical gaps with Microsoft Remote
Desktop (`mstsc`).

SecondDesk is an independent project. It is not affiliated with or endorsed
by LizardByte, the Moonlight Game Streaming Project, Microsoft, or any driver
vendor. See `NOTICE` and `CREDITS.md` for attribution, GPLv3 continuity, and
corresponding source details.

## Roles

The unified installer offers three roles:

| Role | What installs |
|---|---|
| **Workstation (Client + Host)** | Moonlight client, Sunshine host service, launcher, Phase 2-4 tools |
| **Client Only** | Moonlight client, launcher, Phase 2-4 tools |
| **Host Only** | Sunshine host service, launcher, Phase 2-4 tools |

The Sunshine host always runs isolated as the `LocalSystem` Windows service
`SunshineService`. The launcher and the Moonlight client stay in the
unprivileged user session. The launcher never runs as `SYSTEM` or
`LocalSystem`.

## Quick start (Windows)

1. Run `SecondDesk-Setup-<version>.exe` and choose a role.
2. Start **SecondDeskLauncher** from the Start menu.
3. On the host PC, open **Host Service** in the launcher or the Sunshine Web
   UI at `https://127.0.0.1:47990`. Pair a client from Moonlight.
4. On the client PC, open **Connect**, enter the host address, IP, or UUID,
   pick a profile, then click **Launch Moonlight**, **Pair with Host**, or
   **Quick Stream Desktop**.
5. Open **Profiles & Hotkeys** to tune the active profile or remap hotkeys.

## Launcher views

`SecondDeskLauncher.exe` is a native Win32 dark-mode desktop application. It
is built as `asInvoker` (unprivileged) and has five views:

- **Connect** - host address, active profile pills, Moonlight executable
  lookup/browse, **Launch Moonlight**, **Pair with Host**, **Quick Stream
  Desktop**, and **Write Moonlight Config**. Quick Stream maps the active
  profile to Moonlight's `stream <host> <app>` CLI options.
- **Host Service** - shows `SunshineService` SCM state, local HTTPS
  reachability, and version/detail. Offers Start/Stop/Restart, Open Host Web
  UI, Open Config Folder, and Refresh. If Windows denies SCM control to the
  unprivileged user, the launcher asks for UAC consent for a narrow elevated
  helper (`--service-action start|stop|restart`) instead of elevating the GUI.
- **Profiles & Hotkeys** - edits the built-in `Productivity 4:4:4` and
  `Gaming Low-Latency` profiles, edits hotkey presets and custom chords,
  detects duplicate chords, and writes Moonlight-compatible `[streamsettings]`
  INI files.
- **mstsc Bridges** - lists and launches the Phase 2-4 helper executables
  installed under `tools/`, with availability status and honest limits.
- **Driver Add-Ons** - lists the optional Phase 3 signed third-party drivers
  filtered by the installed role. Launches `SecondDeskDriverManager.exe`
  unprivileged in mere-aggregate mode for the catalog or a selected
  license/source notice; DriverManager requests UAC only when executing an
  official installer.

Launcher settings are stored in `%LOCALAPPDATA%\SecondDesk\launcher.ini`.

## Built-in profiles

| Setting | Productivity 4:4:4 | Gaming Low-Latency |
|---|---|---|
| Resolution / FPS | 2560x1440 @ 60 | 1920x1080 @ 60 |
| Bitrate | 50,000 kbps | 25,000 kbps |
| YUV 4:4:4 | On | Off |
| V-Sync | On | Off |
| Frame pacing | Off | On |
| Game optimizations | Off | On |
| Share clipboard | On | Off |
| Span all host displays | On | Off |
| Adaptive bitrate (AIMD) | On | On |
| Static-screen refinement | On | Off |
| Capture system keys | Fullscreen | Always |

Profiles serialize to Moonlight's `[streamsettings]` key names (`width`,
`height`, `fps`, `bitrate`, `yuv444`, `hdr`, `vsync`, `framepacing`,
`gameopts`, `videocfg`, `audiocfg`, `windowmode`, `mouseacceleration`,
`capturesyskeys`, `spanalldisplays`, `shareclipboard`) plus matching Sunshine
host keys (`clipboard_sync`, `adaptive_bitrate`,
`static_screen_refinement`).

## Hotkeys

Moonlight's legacy chords use three modifiers (`Ctrl+Alt+Shift+M/Q/V/Z/...`).
SecondDesk keeps that preset for compatibility and adds smaller presets:

| Preset | Example (`Toggle mouse mode`) |
|---|---|
| **SecondDesk Simple (Ctrl+Alt)** (default) | `Ctrl+Alt+M` |
| **Moonlight Classic (Ctrl+Alt+Shift)** | `Ctrl+Alt+Shift+M` |
| **SecondDesk Single-Modifier (Alt+Key)** | `Alt+M` |

Chords use `Ctrl`, `Alt`, `Shift`, and `Win` modifiers plus a key name
(`A`-`Z`, `0`-`9`, `F1`-`F24`, `Space`, `Tab`, `Enter`, `Esc`, arrows,
`Home`, `End`, `PageUp`, `PageDown`, `Insert`, `Delete`, and common
punctuation names). Modifier order is canonicalized. At least one modifier
is required, and `Ctrl+Alt+Delete` is rejected because Windows reserves it.

Hotkeys serialize in Moonlight's QSettings INI style under `[streamsettings]`
as `hotkey_<action>=<chord>` (for example `hotkey_toggle_mouse_mode=Alt+M`).
The launcher also accepts a compact `[hotkeys]` section with bare action
names. Actions match Moonlight's `KeyCombo` set: `quit`, `ungrab_input`,
`toggle_fullscreen`, `toggle_stats_overlay`, `toggle_mouse_mode`,
`toggle_cursor_hide`, `toggle_minimize`, `paste_text`,
`toggle_pointer_region_lock`, `quit_and_exit`, and `toggle_keyboard_grab`.

## Features across Phases 1-4

### Phase 1 - Unified product and streaming core

- Unified GPLv3 umbrella repo with pinned thin forks and a rebase script.
- Native unprivileged Win32 launcher with profiles, hotkey editor, service
  status, bridge launcher, and driver registry.
- Unified Inno Setup installer with Workstation / Client Only / Host Only
  roles and optional driver add-on selection.
- **Clipboard (RC6)**: bidirectional text, HTML, RTF, DIB, PNG/JPEG/JFIF,
  Explorer file/folder archives, SVG (kind 8), and XML Spreadsheet (kind 9).
  Extended formats are gated behind capability negotiation so RC3/RC4 peers
  never receive unknown kinds; unknown kinds received from future peers are
  skipped cleanly while valid known kinds still apply. Includes sequence-based
  echo suppression, per-client ACL (`Off`, `HostToClientOnly`,
  `Bidirectional`), <= 4 MiB in-memory staging fast path, 64 MiB snapshot /
  1 GiB archive limits, and 6-chunk paced flow control.
- **Combined multi-monitor display**: Sunshine composes all host monitors into
  one encoded frame; Moonlight spans one borderless window over local
  monitors. Cloned/overlapping or unsupported layouts fail explicitly.
- **AIMD bitrate adaptation**: multiplies current bitrate by 0.85 on sustained
  loss (at most once per 2 s cooldown, never below max(25% of target,
  500 kbps)) and adds 5% of target after spaced clean windows; zero-loss LAN
  streams stay at requested bitrate.
- **Static-screen refinement**: at most two extra refinement passes after
  motion stops, then idle (when `minimum_fps_target == 0`).
- **Reliable hover-settle mouse**: unreliable hover moves are followed by one
  reliable settle move (~40 ms) so tooltips do not stop short.
- **Formal verification**: Lean 4.37.1 proofs with zero `sorry` and
  standard-axiom-only checks (see `formal/` and `DESIGN.md`).
- **CI**: Lean 4 build/axiom gate, Linux C++17 unit tests, and Windows
  launcher + plugins build/test + installer sanity check.

### Phase 2 - User-mode `mstsc` parity tools

- **Drive redirection**: `SecondDeskWebDav.exe` serves a selected folder over
  loopback WebDAV (`127.0.0.1`) with bearer-token or Basic auth. Mount it with
  the built-in Windows WebClient redirector, for example
  `net use Z: http://127.0.0.1:8090/ /user:seconddesk <token>`. HTTP WebClient
  may require `BasicAuthLevel=2` under
  `HKLM\SYSTEM\CurrentControlSet\Services\WebClient\Parameters`. No kernel
  driver and no SMB port 445 conflict. Do not expose the listener to
  untrusted networks.
- **Print relay**: `SecondDeskPrintRelay.exe` transfers authenticated PDF
  spool files from a host watch folder (`--connect <client>:9100`) to a client
  receiver (`--bind <addr>:9100 --print`) that invokes the Windows print
  handler for the default printer. `--output-dir DIR` saves PDFs instead of
  printing.
- **Microphone passthrough**: `SecondDeskMicBridge.exe` transports 48 kHz
  16-bit PCM with monotonic sequence numbers, a bounded adaptive jitter
  buffer, late/duplicate drop, silence concealment, and mute control. Use
  `--client --connect HOST:PORT` and `--host --bind ADDR:PORT` with
  `--transport udp|tcp` (default UDP) and optional `--mute`. Windows builds
  use WASAPI capture on the client and WASAPI render on the host; use a
  virtual audio cable if applications must see the host render endpoint as a
  microphone.

### Phase 3 - Optional signed driver add-ons

`SecondDeskDriverManager.exe` manages independent, signed third-party
drivers as separate works in GPLv3 mere-aggregate form:

| Add-on | Allowed roles | Purpose |
|---|---|---|
| SudoVDA Virtual Display Driver | Host Only, Workstation | Signed IDD virtual display for exact remote modes |
| `usbipd-win` | Client Only | USB/IP exporter (server) on the client PC |
| `usbip-win2` | Host Only | USB/IP VHCI importer on the remote host PC |
| WinFsp | Client Only, Workstation | Optional native drive-letter filesystem backend |

The manager prints each add-on's license notice and upstream source URL,
enforces the role matrix (`usbipd-win` only on Client Only, `usbip-win2` only
on Host Only, SudoVDA on Host Only/Workstation, WinFsp on
Client Only/Workstation), and verifies SHA-256 digests plus Authenticode
signatures before executing a separately downloaded official installer.
Running with no `--select` lists catalog metadata only; installation requires
both `--install-file` and `--sha256`. Drivers are not bundled or linked into
SecondDesk.

### Phase 4 - Experimental approximations

- **Privacy Curtain**: `SecondDeskCurtain.exe` blanks physical monitors with
  topmost curtain windows and monitor power-off while virtual displays remain
  capturable. A parent-PID watchdog and RAII teardown always restore monitors.
- **Window-scoped RemoteApp tracker**: `SecondDeskRemoteApp.exe` tracks a
  root window plus owned popups and emits JSON geometry updates for
  experimental window-scoped streaming.

### Helper CLI quick reference

| Tool | Primary flags |
|---|---|
| `SecondDeskWebDav.exe` | `--root DIR --port 8090 --token TOKEN [--user USER --password PASS]` |
| `SecondDeskPrintRelay.exe` | Host: `--host --spool-dir DIR --connect HOST:PORT --token TOKEN`; Client: `--client --bind ADDR:PORT --token TOKEN [--print \| --output-dir DIR]` |
| `SecondDeskMicBridge.exe` | Client: `--client --connect HOST:PORT [--transport udp\|tcp] [--mute]`; Host: `--host --bind ADDR:PORT [--transport udp\|tcp]` |
| `SecondDeskDriverManager.exe` | `--mere-aggregate --role workstation\|client\|host [--select ID] [--install-file PATH --sha256 HEX]` |
| `SecondDeskCurtain.exe` | `--parent-pid PID` |
| `SecondDeskRemoteApp.exe` | `[--pid PID \| --title SUBSTRING \| --window DECIMAL_HANDLE]` (foreground window by default) |

## Honest Windows OS and driver limits

| Limit | Reality | Closest SecondDesk path |
|---|---|---|
| Multi-user concurrent RDS sessions | Blocked by Windows desktop EULA and kernel | Requires Windows Server RDS |
| Locked-host independent session | Impossible with DXGI/WGC: `Win+L` switches to the Winlogon desktop | Unlocked-session virtual display + Privacy Curtain approximation |
| Native RemoteApp shell integration (RAIL) | Not available outside RDS | Experimental window + owned-popup geometry tracker; no process isolation |
| Native CredSSP / Kerberos SSO | RDP logon subsystem feature | Pairing hashes/certificates; no OS single sign-on |
| USB over IP | Needs signed kernel/UMDF drivers | Optional `usbipd-win` (client) + `usbip-win2` (host) add-ons |
| Virtual displays | Needs a signed IDD driver | Optional SudoVDA add-on |
| Native drive letter (`\\tsclient\C`) | Kernel filesystem driver or built-in redirector | Loopback WebDAV (Phase 2) or optional WinFsp add-on |
| Smart card / YubiKey / WebAuthn | Needs signed PC/SC filter or virtual reader | Not implemented natively |
| Printer redirection | No kernel PDF printer bundled | User-mode PDF print relay; host must produce PDF spool files |

SecondDesk's CI verifies compilation, Linux unit tests, Windows unit tests,
native Win32 clipboard fixtures (in the fork repos), and the Lean 4 proofs.
It does not replace live two-PC hardware validation of latency, sustained
AIMD behavior under real Wi-Fi/WAN loss, GPU/D3D11 multi-monitor composition,
or clipboard application coverage on your specific machines.

## Build and test

### Launcher

```bash
cmake -S launcher -B build/launcher -DCMAKE_BUILD_TYPE=Release
cmake --build build/launcher --parallel
ctest --test-dir build/launcher --output-on-failure
```

On Linux this builds `seconddesk_launcher_core` and `test_launcher_core`.
On Windows it also builds `SecondDeskLauncher.exe` (Win32 GUI) when
`SECONDDESK_BUILD_WIN32_GUI=ON` (the default).

### Plugins

```bash
cmake -S plugins -B build/plugins -DCMAKE_BUILD_TYPE=Release
cmake --build build/plugins --parallel
ctest --test-dir build/plugins --output-on-failure
```

### Lean 4 proofs

```bash
cd formal
lake build
lake build AxiomCheck
```

The toolchain is pinned by `formal/lean-toolchain` (`leanprover/lean4:v4.37.1`).

### Rebase thin forks

```bash
scripts/rebase-upstream.sh --check   # fetch upstream master, show ahead/behind
scripts/rebase-upstream.sh --rebase  # rebase forks, verify clipboard mirror
```

The rebase script fetches upstream `master` for `sunshine`, `moonlight-qt`,
and `moonlight-common-c`, rebases each clean thin fork branch, and runs `cmp`
over the byte-identical clipboard core (`clipboard.h`, `clipboard.cpp`,
`DESIGN.md`) mirrored between Sunshine and Moonlight Qt.

### Unified installer

See `installer/README.md`. Release payloads go under `dist/windows/`, then:

```bat
iscc installer\SecondDesk.iss
```

## Repository layout

```text
SecondDesk/
├── LICENSE, NOTICE, CREDITS.md       GPLv3, attribution, credits
├── README.md, DESIGN.md              usage and architecture
├── scripts/rebase-upstream.sh        upstream fetch / rebase / cmp helper
├── launcher/                         C++17 core + native Win32 dark UI
├── installer/                        Inno Setup unified installer
├── plugins/                          Phase 2-4 user-mode tools
├── formal/                           Lean 4.37.1 proofs and axiom check
├── upstream/                         pinned git submodules (thin forks)
│   ├── sunshine/                     leopck/Sunshine (productivity/windows)
│   ├── moonlight-qt/                 leopck/moonlight-qt (productivity/windows)
│   └── moonlight-common-c/           leopck/moonlight-common-c
└── .github/workflows/ci.yml          Lean, Linux, and Windows CI
```

## License and attribution

- License: GNU General Public License v3.0 (`LICENSE`).
- Legal notice: `NOTICE`.
- Credits: `CREDITS.md`.
- Upstream source: <https://github.com/LizardByte/Sunshine>,
  <https://github.com/moonlight-stream/moonlight-qt>,
  <https://github.com/moonlight-stream/moonlight-common-c>.
- SecondDesk source and corresponding releases:
  <https://github.com/leopck/SecondDesk> and the pinned fork revisions.
