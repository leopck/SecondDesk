# SecondDesk Credits

SecondDesk exists because of the work of the Sunshine and Moonlight
communities. We gratefully credit and thank them.

## Primary upstream projects

### LizardByte / Sunshine

- Repository: <https://github.com/LizardByte/Sunshine>
- Copyright: LizardByte and contributors
- License: GNU General Public License v3.0
- Role in SecondDesk: Windows host streaming service (`SunshineService`,
  isolated as `LocalSystem`), DXGI/display capture, combined multi-display
  compositor, hardware video encoders, input handling, configuration, web UI,
  stream control, and the clipboard protocol/clipboard core.

SecondDesk keeps Sunshine as a thin topic fork:
<https://github.com/leopck/Sunshine> (`productivity/windows` branch).
Productivity clipboard sharing, combined display capture, AIMD bitrate
adaptation, static-screen refinement, and per-client clipboard ACLs are
tracked there and rebase onto upstream `master`.

### Moonlight Game Streaming Project

- Repositories:
  - <https://github.com/moonlight-stream/moonlight-qt>
  - <https://github.com/moonlight-stream/moonlight-common-c>
- Copyright: Moonlight Game Streaming Project and contributors
- License: GNU General Public License v3.0
- Role in SecondDesk: Windows client UI (`Moonlight.exe`), hardware video
  decoding and rendering, audio, gamepad/keyboard/mouse input, and the shared
  streaming protocol library (`moonlight-common-c`) with clipboard transport
  and reliable hover-settle mouse sequencing.

SecondDesk keeps both as thin topic forks:
- <https://github.com/leopck/moonlight-qt> (`productivity/windows` branch)
- <https://github.com/leopck/moonlight-common-c> (`productivity/windows`
  branch)

The clipboard core (`clipboard.h`, `clipboard.cpp`, `DESIGN.md`) is mirrored
byte-for-byte between Sunshine and Moonlight Qt so either application works
without depending on the other's GUI.

## SecondDesk additions (GPLv3)

All SecondDesk-specific code in this repository is licensed under GPLv3:

- **Unified launcher** (`launcher/`): native Win32 dark-mode user-session UI
  (`SecondDeskLauncher.exe`) and a pure C++17 testable core for connection
  profiles, hotkey chords, Sunshine service/HTTPS status control, and the
  plugin/driver registry.
- **Unified Windows installer** (`installer/`): Inno Setup script with role
  selection (Workstation, Client Only, Host Only) and optional Phase 3 driver
  add-on selection.
- **Rebase tooling** (`scripts/rebase-upstream.sh`): fetches upstream
  `master` for all three forks, reports ahead/behind status, rebases thin
  branches, and verifies the clipboard mirror with `cmp`.
- **Helper plugins** (`plugins/`): low-level WebDAV, PDF, and microphone
  helpers, a signed driver add-on manager, and a privacy curtain. Drive, print,
  and microphone launcher actions remain unavailable until the bulk connection
  provides their tunnel. Driver entries only run official installers that the
  user downloads.
- **Lean 4 formal verification** (`formal/`): machine-checked invariants for
  abstract models of clipboard negotiation/ACL/flow-control, AIMD bitrate
  bounds, static refinement, hover-settle mouse sequencing, WebDAV path
  confinement, reconnect backoff, and curtain teardown. These models do not
  prove the C++ code or its Win32 and GPU behavior.

## Upstream dependencies

SecondDesk binaries inherit the third-party runtime dependencies of Sunshine
and Moonlight Qt, each under its own license (for example: FFmpeg, SDL,
Qt, Boost, OpenSSL, and mbedTLS). Their licenses and notices are preserved
in the upstream source trees and redistribution packages. See
`upstream/sunshine/LICENSE` and the license files in the
`upstream/moonlight-qt` and `upstream/moonlight-common-c` trees.

## Optional Phase 3 driver add-ons (separate works)

These are independent, signed third-party projects. They are not linked into
SecondDesk and are not bundled in the main installer payload.
`SecondDeskDriverManager.exe` only launches official installers that the user
downloads. It verifies each installer's SHA-256 digest and Authenticode
signature, prints its license and upstream source URL, and runs it as a
separate GPLv3 "mere aggregate" work. It never downloads a driver.

| Add-on | Upstream | Notes |
|---|---|---|
| SudoVDA Virtual Display Driver | <https://github.com/SudoMaker/SudoVDA> | Signed Windows IDD virtual display; Host Only or Workstation; MIT and CC0 with Microsoft sample-driver terms. |
| `usbipd-win` | <https://github.com/dorssel/usbipd-win> | GNU GPLv3 USB/IP server/exporter; Client Only. |
| `usbip-win2` | <https://github.com/vadimgrn/usbip-win2> | BSD 2-Clause USB/IP VHCI importer; Host Only. |
| WinFsp | <https://github.com/winfsp/winfsp> | GPLv3 with a FOSS special exception (commercial licensing available); optional client-side drive-letter backend; Client Only or Workstation. |

Every add-on's license and source offer remains its own. Consult the upstream
repository and the license text shown by `SecondDeskDriverManager` before
installing.

## License continuity and source

- Project license: GNU GPLv3 (`LICENSE`). GPLv3 continuity is preserved across
  SecondDesk and all upstream forks; upstream GPLv3 works are not relicensed.
- Legal notice and attribution: `NOTICE`.
- Corresponding source:
  - <https://github.com/leopck/SecondDesk>
  - <https://github.com/leopck/Sunshine>
  - <https://github.com/leopck/moonlight-qt>
  - <https://github.com/leopck/moonlight-common-c>
  - Upstream sources listed above.

SecondDesk is an independent project and is not affiliated with or endorsed
by LizardByte, the Moonlight Game Streaming Project, or any driver vendor.
"Sunshine" and "Moonlight" are used only for factual attribution.
