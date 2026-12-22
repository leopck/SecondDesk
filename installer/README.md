# SecondDesk Unified Windows Installer

`SecondDesk.iss` is an Inno Setup 6.3 (or newer) script. It installs the
SecondDesk launcher, Moonlight client, isolated Sunshine host service, and
Phase 2-4 tools from one setup flow.

## Requirements

- Inno Setup 6.3 or newer (`ISCC.exe`).
- Windows payloads built for the target architecture.
- Root files `LICENSE`, `NOTICE`, and `CREDITS.md` (present in the repo).

## Payload layout

Place release payload files under `dist/windows/` before compiling:

```text
dist/windows/
├── SecondDeskLauncher.exe
├── moonlight/
│   ├── Moonlight.exe
│   └── ... (Qt and runtime files, portable layout)
├── plugins/
│   ├── SecondDeskWebDav.exe
│   ├── SecondDeskPrintRelay.exe
│   ├── SecondDeskMicBridge.exe
│   ├── SecondDeskDriverManager.exe
│   ├── SecondDeskCurtain.exe
│   └── SecondDeskRemoteApp.exe
└── sunshine/
    ├── Sunshine-Windows-AMD64-installer.msi
    └── Sunshine-Windows-ARM64-installer.msi
```

The script installs:

- `{app}\SecondDeskLauncher.exe` - unprivileged user-session launcher.
- `{app}\client\` - Moonlight client files (Client and Workstation roles).
- `{app}\host\sunshine\` - Sunshine MSI payload (Host and Workstation
  roles). The MSI deferred custom actions register and start the isolated
  `SunshineService` as `LocalSystem`.
- `{app}\tools\` - Phase 2-4 helper executables.
- `{app}\licenses\` - `LICENSE`, `NOTICE`, `CREDITS.md`.
- Start menu shortcuts and an optional desktop shortcut.

## Build

Build with the default payload directory (`<script dir>\..\dist\windows`):

```bat
iscc SecondDesk.iss
```

The output is `installer/Output/SecondDesk-Setup-<version>.exe`.

For a syntax-only check without release payload files:

```bat
iscc /DAllowMissingPayload=1 SecondDesk.iss
```

With `AllowMissingPayload=0` (the default), compilation fails if required
payload files are missing. An optional `/DPayloadDir=...` define can point at
another payload directory.

## Role selection

The wizard asks for one role before the tasks page:

| Role | Client (`Moonlight.exe`) | Host (`SunshineService`) | Tools |
|---|---|---|---|
| Workstation (Client + Host) | Yes | Yes | Yes |
| Client Only | Yes | No | Yes |
| Host Only | No | Yes | Yes |

Silent install example:

```bat
SecondDesk-Setup-0.2.0-rc6.exe /VERYSILENT /NORESTART /ROLE=workstation
```

`/ROLE` accepts `workstation`, `client`, or `host`. Without `/ROLE`, the
wizard radio buttons select the role. The role is stored at
`HKLM\Software\SecondDesk\Role` so the launcher and `SecondDeskDriverManager`
apply the matching role rules.

## Host service isolation

The installer runs elevated because it writes to Program Files and registers
the host service. It runs the Sunshine MSI quietly via `msiexec`. The MSI's
deferred custom actions (`Impersonate="no"`) execute as `LocalSystem` and
create `SunshineService`. The installer log is
`%ProgramData%\SecondDesk\logs\sunshine-msi-install.log`.

The launcher and Moonlight client never run as `LocalSystem` or `SYSTEM`.
The launcher controls `SunshineService` over SCM and reads
`https://127.0.0.1:47990`.

Uninstall runs `msiexec /x` against the bundled Sunshine MSI before files are
removed.

## Optional Phase 3 driver add-ons

The tasks page has unchecked checkboxes for:

- SudoVDA virtual display driver (Host Only or Workstation).
- USB/IP exporter `usbipd-win` (Client Only).
- USB/IP importer `usbip-win2` (Host Only).
- WinFsp (optional native drive-letter backend; Client Only or Workstation).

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
