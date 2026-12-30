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
| **Workstation (Client + Host)** | Moonlight client for this machine's architecture, Sunshine host service, launcher, helper tools |
| **Client Only** | Moonlight client for this machine's architecture, launcher, helper tools |
| **Host Only** | Sunshine host service, launcher, helper tools |

The installer always contains both engine architectures. It installs the
matching Moonlight files. It uses normal per-user Moonlight settings, not
portable settings under Program Files. Drive, print, and microphone tools are
present as low-level helpers, but their launcher actions are not available yet.

The Sunshine host always runs isolated as the `LocalSystem` Windows service
`SunshineService`. The launcher and the Moonlight client stay in the
unprivileged user session. The launcher never runs as `SYSTEM` or
`LocalSystem`.

## Quick start (Windows)

1. Run `SecondDesk-Setup-<version>.exe` and choose a role. On a host PC, you
   can also check the optional local HTTP shared-folder task (sets Windows
   WebClient `BasicAuthLevel=2` and restores the previous value on uninstall).
2. Start **SecondDesk** from the Start menu.
3. On the computer you want to reach, open **This PC**, turn on
   **Allow connections to this PC**, and use **Approve a new device** when
   pairing.
4. On your local computer, open **Computers**, click **+ Add computer**, click
   **Pair** to show a 4-digit PIN, enter that PIN on the other PC, then pick
   **Displays**, **Quality**, and any sharing switches and click **Connect**.
5. Open **Settings** to record shortcuts by pressing keys, tune quality, pick
   your shared folder, or view licenses.

## Launcher places

`SecondDeskLauncher.exe` is a native Win32 desktop app (`asInvoker`,
per-monitor DPI, dark and light theme following Windows, keyboard and screen
reader support) with three places in one window:

- **Computers** - saved computer cards (name, address, last used, **Connect**,
  **Pair**, **Rename**, **Remove**), **+ Add computer**, large in-window
  pairing PIN, and a compact options row for **Displays** (*All my monitors* /
  *One big desktop* / *One monitor*), **Quality** (*Work* / *Game* / *Custom*),
  and switches for **Shared folder**, **Printer**, and **Microphone**. During a
  session, the window shows live readiness from `PRODUCTIVITY_SERVICE` lines
  and a **Copy connect command** button for the shared folder. Closing the
  window during a session asks nothing and keeps the session open.
- **This PC** - one switch (**Allow connections to this PC**) that starts or
  stops the host service via the narrow elevated `--service-action` helper when
  needed, plain-word health status, **Approve a new device** (opens the host
  PIN page at `https://127.0.0.1:47990/pin`), and start/stop controls for the
  host-side printer and microphone helpers (noting that the microphone helper
  needs a virtual audio cable on the remote PC).
- **Settings** - four tabs: **Shortcuts** (all 12 shortcuts, record by pressing
  keys, conflict messages, Simple preset default), **Quality** (resolution,
  fps, bitrate, color and latency flags), **Shared folder** (folder choice and
  mount steps), and **About & Licenses** (GPLv3 attribution, licenses, optional
  drivers, privacy curtain, and advanced client path).

Settings live in `%LOCALAPPDATA%\SecondDesk\launcher.ini`. Older RC6 and RC7
files migrate without losing saved profiles, hosts, or shortcuts.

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
punctuation names). Modifier order is canonicalized. `Ctrl+Alt+Delete` is
rejected because Windows reserves it. Other keys need at least one modifier;
`F1`-`F24` can stand alone. The launcher saves `hotkey_<action>` settings in
its own INI file. It
migrates the RC6 action names when it next saves that file. Quick Stream uses
Moonlight's `--hotkeys` option with the 12 contract actions: `quit`, `ungrab`,
`fullscreen`, `stats`, `mousemode`, `cursor`, `minimize`, `pastetext`,
`regionlock`, `quitexit`, `keyboardgrab`, and `hud`. Empty chords disable an
action. No Moonlight INI export is used.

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
- **Formal verification**: Lean 4.37.1 checks abstract protocol and state
  models. These proofs do not verify the C++ code (see `formal/` and
  `DESIGN.md`).
- **CI**: Lean model checks, Linux unit tests, Windows builds, verified engine
  staging, complete installer compilation, and silent install/uninstall tests
  for all three roles. A negative build test proves that a missing engine file
  fails compilation.

### Phase 2 - Low-level helpers waiting for the bulk connection

These features are **not available yet** in the launcher. The installed helpers
are tested alone, but no product tunnel connects them across PCs yet. They do
not provide drive, print, or microphone redirection on their own.

- **Drive**: `SecondDeskWebDav.exe` can serve a folder on loopback. The launcher
  does not start it because drive redirection needs the bulk connection.
- **Print**: `SecondDeskPrintRelay.exe` can move PDF spool files between two
  manually configured endpoints. The launcher does not start it because print
  redirection needs the bulk connection.
- **Microphone**: `SecondDeskMicBridge.exe` can move PCM audio between two
  manually configured endpoints. The launcher does not start it because
  microphone redirection needs the bulk connection.

### Phase 3 - Optional signed driver add-ons

`SecondDeskDriverManager.exe` manages independent, signed third-party
drivers as separate works in GPLv3 mere-aggregate form:

| Add-on | Allowed roles | Purpose |
|---|---|---|
| SudoVDA Virtual Display Driver | Host Only, Workstation | Only launches an official installer that you download yourself |
| `usbipd-win` | Client Only | Only launches an official installer that you download yourself |
| `usbip-win2` | Host Only | Only launches an official installer that you download yourself |
| WinFsp | Client Only, Workstation | Only launches an official installer that you download yourself |

The manager prints each add-on's license notice and upstream source URL,
enforces the role matrix (`usbipd-win` only on Client Only, `usbip-win2` only
on Host Only, SudoVDA on Host Only/Workstation, WinFsp on
Client Only/Workstation), and verifies SHA-256 digests plus Authenticode
signatures before executing a separately downloaded official installer.
Running with no `--select` lists catalog metadata only; installation requires
both `--install-file` and `--sha256`. Drivers are not bundled or linked into
SecondDesk.

### Phase 4 - Optional privacy helper

- **Privacy Curtain**: `SecondDeskCurtain.exe` blanks physical monitors with
  topmost curtain windows and monitor power-off while virtual displays remain
  capturable. A parent-PID watchdog and RAII teardown always restore monitors.

### Helper CLI reference

The launcher starts enabled helpers on loopback inside a Windows Job Object and
passes fresh random tokens on stdin so secrets never appear on command lines.

| Tool | Primary flags |
|---|---|
| `SecondDeskWebDav.exe` | `--root DIR --port 8090 (--token TOKEN \| --token-stdin \| --user USER (--password PASS \| --password-stdin))` |
| `SecondDeskPrintRelay.exe` | Host: `--host --spool-dir DIR --connect HOST:PORT (--token TOKEN \| --token-stdin)`; Client: `--client --bind ADDR:PORT (--token TOKEN \| --token-stdin) [--print \| --output-dir DIR]` |
| `SecondDeskMicBridge.exe` | Client: `--client --connect HOST:PORT [--transport udp\|tcp] [--mute] [--wait]`; Host: `--host --bind ADDR:PORT [--transport udp\|tcp]` |
| `SecondDeskDriverManager.exe` | `--mere-aggregate --role workstation\|client\|host [--select ID] [--install-file PATH --sha256 HEX]` |
| `SecondDeskCurtain.exe` | `--parent-pid PID` |

## Honest Windows OS and driver limits

| Limit | Reality | Closest SecondDesk path |
|---|---|---|
| Multi-user concurrent RDS sessions | Blocked by Windows desktop EULA and kernel | Requires Windows Server RDS |
| Locked-host independent session | Impossible with DXGI/WGC: `Win+L` switches to the Winlogon desktop | Unlocked-session virtual display + Privacy Curtain approximation |
| Native CredSSP / Kerberos SSO | RDP logon subsystem feature | Pairing hashes/certificates; no OS single sign-on |
| USB over IP | Needs signed kernel/UMDF drivers | Only runs an official USB installer that you download yourself; no driver is bundled |
| Virtual displays | Needs a signed IDD driver | Only runs an official SudoVDA installer that you download yourself; no driver is bundled |
| Native drive letter (`\\tsclient\C`) | Needs a tunnel plus a filesystem driver or redirector | Not available yet; the bulk connection is required |
| Smart card / YubiKey / WebAuthn | Needs signed PC/SC filter or virtual reader | Not implemented natively |
| Printer redirection | Needs a tunnel and PDF spool files | Not available yet; the bulk connection is required |

SecondDesk's CI checks compilation, Linux and Windows unit tests, verified
engine payloads, and the silent installer lifecycle. The Lean proofs cover
abstract models, not the C++ implementation. Native Win32 clipboard fixtures
live in the fork repos. CI does not replace live two-PC hardware validation
of latency, sustained AIMD behavior under real Wi-Fi/WAN loss, GPU/D3D11
multi-monitor composition,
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

See `installer/README.md`. Download and verify the pinned engines, then build:

```bat
python scripts\stage_engines.py --dest dist\windows
iscc installer\SecondDesk.iss
```

The lock covers the Moonlight x64/ARM64 portable archives and Sunshine
AMD64/ARM64 MSIs. A missing required file fails `iscc`.

## Repository layout

```text
SecondDesk/
├── LICENSE, NOTICE, CREDITS.md       GPLv3, attribution, credits
├── README.md, DESIGN.md              usage and architecture
├── engines.lock                       pinned engine assets and SHA-256
├── scripts/stage_engines.py           verified engine download/staging
├── scripts/test-windows-install.ps1   silent install role/lifecycle tests
├── scripts/rebase-upstream.sh         upstream fetch / rebase / cmp helper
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
