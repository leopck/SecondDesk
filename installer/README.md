# SecondDesk Unified Windows Installer

`SecondDesk.iss` is an Inno Setup 6.3 (or newer) script. It installs the
SecondDesk launcher, Moonlight client, isolated Sunshine host service, and
helper tools from one setup flow. Every required payload must be present.

## Requirements

- Inno Setup 6.3 or newer (`ISCC.exe`).
- Python 3 to download and verify the locked engines.
- Windows launcher and plugin payloads.
- Root files `LICENSE`, `NOTICE`, and `CREDITS.md` (present in the repo).

## Payload layout

Place release payload files under `dist/windows/` before compiling:

```text
dist/windows/
├── SecondDeskLauncher.exe
├── moonlight/
│   ├── x64/
│   │   ├── Moonlight.exe
│   │   └── ... (Qt and runtime files)
│   └── arm64/
│       ├── Moonlight.exe
│       └── ... (Qt and runtime files)
├── plugins/
│   ├── SecondDeskWebDav.exe
│   ├── SecondDeskPrintRelay.exe
│   ├── SecondDeskMicBridge.exe
│   ├── SecondDeskDriverManager.exe
│   └── SecondDeskCurtain.exe
└── sunshine/
    ├── Sunshine-Windows-AMD64-installer.msi
    └── Sunshine-Windows-ARM64-installer.msi
```

Download and stage the locked engines from the repository root:

```bat
python scripts\stage_engines.py --dest dist\windows
```

`engines.lock` names each release, asset, and SHA-256. The script refuses a
wrong hash. It strips `portable.dat` from both Moonlight archives. Moonlight's
`app/main.cpp` checks that file in its current directory and redirects
QSettings there. The launcher starts Moonlight with `{app}\client` as its
current directory, which is read-only under Program Files. Keeping portable
mode would also split settings from an existing Moonlight installation.
Standard per-user settings avoid both problems. The installer also deletes an
old `{app}\client\portable.dat` during upgrades.

The script installs:

- `{app}\SecondDeskLauncher.exe` - unprivileged user-session launcher.
- `{app}\client\` - only the Moonlight architecture that matches the machine.
- `{app}\host\sunshine\` - Sunshine MSI payload (Host and Workstation
  roles). The MSI deferred custom actions register and start the isolated
  `SunshineService` as `LocalSystem`.
- `{app}\tools\` - low-level helper executables. The launcher marks drive,
  print, and microphone actions **Not available yet**.
- `{app}\licenses\` - `LICENSE`, `NOTICE`, `CREDITS.md`.
- Start menu shortcuts and an optional desktop shortcut.

## Build

Build with the default payload directory (`<script dir>\..\dist\windows`):

```bat
iscc SecondDesk.iss
```

The output is `installer/Output/SecondDesk-Setup-<version>.exe`.

Compilation fails if any required launcher, plugin, client, or host file is
missing. There is no switch that bypasses this check. An optional
`/DPayloadDir=...` define selects another complete payload directory. CI also
runs a negative build with `Moonlight.exe` removed and requires `iscc` to fail.

## Role selection

The wizard asks for one role before the tasks page:

| Role | Client (`Moonlight.exe`) | Host (`SunshineService`) | Tools |
|---|---|---|---|
| Workstation (Client + Host) | Matching x64 or ARM64 client | Yes | Yes |
| Client Only | Matching x64 or ARM64 client | No | Yes |
| Host Only | No | Yes | Yes |

Silent install example:

```bat
SecondDesk-Setup-0.2.0-rc8.exe /VERYSILENT /NORESTART /ROLE=workstation
```

`/ROLE` accepts `workstation`, `client`, or `host`. Without `/ROLE`, the
wizard radio buttons select the role. The role is stored at
`HKLM\Software\SecondDesk\Role` so the launcher and `SecondDeskDriverManager`
apply the matching role rules.

## Host service isolation

The installer runs elevated because it writes to Program Files and registers
the host service. It runs the Sunshine MSI quietly via `msiexec`. The MSI's
deferred custom actions (`Impersonate="no"`) execute as `LocalSystem` and
create `SunshineService`. A missing MSI or a failed `msiexec` call aborts the
setup. The installer log is
`%ProgramData%\SecondDesk\logs\sunshine-msi-install.log`.

The launcher and Moonlight client never run as `LocalSystem` or `SYSTEM`.
The launcher controls `SunshineService` over SCM and reads
`https://127.0.0.1:47990`.

Uninstall runs `msiexec /x` against the matching Sunshine MSI before files are
removed. A failed host uninstall reports an error. Its log is
`%ProgramData%\SecondDesk\logs\sunshine-msi-uninstall.log`.

Windows CI silently installs and removes all three roles. It checks the files,
`Moonlight.exe --version`, `SunshineService`, the local HTTPS endpoint, and
launcher process lifetime. It saves setup, MSI, client, launcher, and test logs
on failure. These checks require the Windows runner.

## Optional Phase 3 driver add-ons

The tasks page has unchecked notice checkboxes for:

- SudoVDA virtual display driver (Host Only or Workstation).
- USB/IP exporter `usbipd-win` (Client Only).
- USB/IP importer `usbip-win2` (Host Only).
- WinFsp (optional native drive-letter backend; Client Only or Workstation).

These selections only show a catalog or license notice. They neither download
nor install a driver. USB and virtual display entries only launch an official
installer that you download yourself when you invoke DriverManager with
`--install-file` and `--sha256`. No driver is bundled.

If a selected add-on is not allowed on the chosen role, the installer skips
that `--select` argument, logs it, and (in interactive mode) shows a notice.

If any are selected, the installer launches:

```text
tools\SecondDeskDriverManager.exe --mere-aggregate --role <role> [--select <id>]
```

For each selected add-on allowed on the role, the installer invokes the
manager once with `--select <id>` so its license/source notice is shown;
with no allowed selection it opens the catalog without `--select`.

`SecondDeskDriverManager.exe` prints the selected third-party license and
upstream source notices (selecting the group task alone opens the catalog
without `--select`). It does not download drivers. To install, download the
official installer from the upstream release channel, then invoke the manager
with `--install-file PATH --sha256 HEX`; it enforces the role matrix and
verifies SHA-256 plus Authenticode before running the separate installer.
The drivers are independent works and are not bundled or linked into
SecondDesk (GPLv3 mere aggregate).

## License and source

SecondDesk is GPLv3. The installed `licenses` folder contains `LICENSE`,
`NOTICE`, and `CREDITS.md`. Corresponding source is available at
<https://github.com/leopck/SecondDesk> and in the pinned upstream fork
revisions.
