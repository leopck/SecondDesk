# SecondDesk

SecondDesk is a free remote desktop for work and gaming. You reach your Windows
PC from another PC, a phone, or a tablet, at home or away. On Windows it puts the
Sunshine host service and the Moonlight client behind one launcher and one
installer.

| Device | Get it |
|---|---|
| Windows PC | [SecondDesk releases](https://github.com/leopck/SecondDesk/releases) |
| Android phone or tablet | [App](https://github.com/leopck/moonlight-android/releases) and [guide](https://github.com/leopck/moonlight-android/blob/rebase/rc7/docs/INSTALL-ANDROID.md) |
| iPhone or iPad | [App](https://github.com/leopck/moonlight-ios/releases) and [guide](https://github.com/leopck/moonlight-ios/blob/rebase/rc7/docs/INSTALL-IPHONE-IPAD.md) |
| Your own server for access from outside | [Setup](server/README.md) |

The clipboard, shared folder, print jobs, and microphone travel inside
Sunshine's paired, encrypted HTTPS connection. They need no extra network ports.
Keyboard, mouse, picture, and sound use Sunshine's normal streaming ports.

> **Picture encryption:** by default Sunshine encrypts the picture and sound over
> the internet, but **not on your local network**. To encrypt them there too, open
> `https://127.0.0.1:47990` on the remote PC, go to the network settings, and set
> **LAN Encryption Mode** to **Required for all clients**.

## Install

Run `SecondDesk-Setup-<version>.exe` on each Windows PC.

Because this release is not code-signed, Windows SmartScreen will show a
warning. If you downloaded it from a source you trust, click **More info** and
then **Run anyway**.

Pick the role that fits each PC:

| Role | Use it on | What installs |
|---|---|---|
| **Workstation** | A PC that connects out and accepts connections | Client, host service, launcher, helpers |
| **Client Only** | The PC you sit at | Client, launcher, helpers |
| **Host Only** | The remote PC you want to reach | Host service, launcher, helpers |

On **Workstation** and **Host Only**, two extra options appear:

- **Let approved devices share a folder, printer, or microphone with this PC**
  (checked by default): enables folder, printer, and microphone sharing in the
  host configuration file and restarts the host service. If you turn it off,
  the installer does not touch that file. Upgrades never overwrite settings
  you changed yourself.
- **Allow Windows to mount shared folders over local HTTP** (unchecked by
  default): sets Windows WebClient `BasicAuthLevel=2` so `net use` can mount a
  shared folder over local HTTP. Uninstalling restores the previous value.

## Connect in 4 steps

1. On the remote PC, open **SecondDesk**, go to **This PC**, and turn on
   **Allow connections to this PC**.
2. On your local PC, open **SecondDesk**, go to **Computers**, click
   **+ Add computer**, enter its name and address, then click **Pair**. A
   large 4-digit PIN appears in the window.
3. On the remote PC, open **This PC**, click **Approve a new device**, and
   enter that 4-digit PIN.
4. On your local PC, choose **Displays**, **Quality**, and any sharing
   switches, then click **Connect**.

Closing the SecondDesk window while connected asks nothing and keeps your
remote session running.

## Away from home

Do not open Sunshine's ports on your router. Run the small
[home server](server/README.md) instead: a private VPN that only your devices can
join. It needs an always-on Linux machine, a domain name, and one open port
(TCP 443). Then join each device once with a one-time key:

- **Windows:** **This PC > Away from home** shows the address to use and joins
  your server.
- **Phone or tablet:** the official Tailscale app joins your server.

The full steps are in [docs/AWAY-FROM-HOME.md](docs/AWAY-FROM-HOME.md).

## What you can do

### Clipboard

Copy and paste text, HTML, rich text, images, and files both ways with the
normal `Ctrl+C` and `Ctrl+V`. The clipboard is not compatible between RC6 and
later versions, so update both PCs together.

### Displays

Pick a layout in **Computers** before connecting:

- **All my monitors**: opens one borderless window for each remote monitor,
  each at its own size.
- **One big desktop**: combines all remote monitors into one frame.
- **One monitor**: streams one remote monitor.

### Shared folder

1. Pick the folder you want to share in **Settings > Shared folder**.
2. Turn on **Shared folder** in **Computers** and click **Connect**.
3. Click **Copy connect command**. Clipboard sync carries the command to the
   remote PC.
4. Open Command Prompt on the remote PC, paste the command, and press Enter
   to mount the folder as drive `Z:`:

```bat
net use Z: http://127.0.0.1:8090/share /user:seconddesk <token>
```

Windows needs WebClient `BasicAuthLevel=2` on the remote PC to mount a local
HTTP folder. You can enable this in the host installer; uninstalling restores
your old value.

### Printing

Printing works by watching a folder for PDF files. It is **not** a Windows
printer driver.

1. Turn on **Printer** in **Computers** and click **Connect**.
2. Click **Copy printer code**.
3. On the remote PC, open **This PC**, click **Paste**, and click
   **Start printer helper**.
4. Print any document to PDF into the spool folder shown on **This PC**. The
   helper sends the PDF to your local PC and prints it there.

Print jobs stay in the spool folder until the local PC confirms them. Your
local PC needs a program that can print PDF files.

### Microphone

1. Install a virtual audio cable (such as VB-Cable) on the remote PC and set
   its input as the remote PC's default playback device.
2. Turn on **Microphone** in **Computers** and click **Connect**.
3. On the remote PC, open **This PC** and click **Start microphone helper**.

Audio uses 48 kHz mono PCM with about 30 ms playout buffer plus 20 ms device
buffer (design values, not measured on hardware).

### Shortcuts and quality

- **Settings > Shortcuts**: change any of the 12 shortcuts by clicking it and
  pressing keys. Duplicate shortcuts and `Ctrl+Alt+Delete` are blocked with a
  clear message. The **Simple (`Ctrl+Alt`)** preset is the default.
- **Settings > Quality**: pick **Work** (sharp 4:4:4 text), **Game**
  (4:2:0 video), or **Custom** to set size, frame rate, bitrate, V-Sync, and
  frame pacing.

## What was tested and what was not

**Tested automatically on Windows build machines:**

- Silent install and uninstall for Workstation, Client Only, and Host Only
  roles, including enabling and disabling host sharing and preserving custom
  config lines on upgrade.
- Both engines start and answer (`Moonlight.exe --version` and host HTTPS on
  `https://127.0.0.1:47990`).
- Launcher opens cleanly and passes `--ui-test` in dark and light themes at
  100% and 150% scale (no overlapping, cut-off, or truncated controls).
- Installed print helper moves a 3 MB PDF unchanged.
- Shared-folder helper uploads and downloads files.
- Microphone helpers stay running without an audio device present.
- Unit tests for client connection code, clipboard formats, display mapping,
  shortcuts, config migration, and reconnect policy.
- **A real session on one PC** with the launcher's own Work command: pairing
  with a PIN, the picture, a 20 MB file both ways through the shared folder, a
  print job, a clipboard change, and disconnecting.
- Copying in other programs while clipboard sync runs.
- Joining a real home server from the **Away from home** tab with the official
  Tailscale app, including wrong and used keys.

**Tested on Linux with the real client worker, real Sunshine server code, and
real SecondDesk helpers together:**

- Clipboard transfer both ways.
- 60 MB file transfer each way.
- 12 downloads at once.
- 7 MB print job.
- Microphone byte stream.
- Reconnecting after a dropped connection (each side tested separately).

**Home server, tested with real Tailscale clients in a simulated network:**

- Only the streaming ports are reachable. The Sunshine admin page, SSH, and other
  devices are not.
- From an ordinary network the connection is direct. From a strict mobile network
  it goes through your own server, unless your home router allows NAT-PMP.
- Removing a device, backup and restore, and restarting the server.

**Phones and tablets:** each app's release page lists what was tested.

**Not tested by anyone yet:**

- Two real PCs over a real network.
- Real phones and tablets, and a real home router with a real mobile network.
- Real multi-monitor setups (rotation, mixed HDR).
- End-to-end latency.
- Windows mapping the shared folder as a drive through WebClient.
- Printing on a real physical printer.
- Audible microphone sound through a virtual audio cable.
- Clicking through pairing in the launcher window.

Lean checks small abstract models, not this C++ code.

## Limits

- **Single desktop session**: Windows desktop editions do not allow multiple
  concurrent users like Windows Server RDS.
- **Locked screen**: pressing `Win+L` switches Windows to the secure desktop;
  you cannot keep an independent hidden session while locked.
- **No printer driver**: remote printing watches a spool folder for PDF files
  and prints them using a PDF-capable app on your local PC.
- **No built-in virtual microphone**: microphone forwarding requires a third-
  party virtual audio cable on the remote PC.
- **No bundled drivers**: optional signed drivers (virtual display, USB/IP,
  WinFsp) are separate third-party works that you download yourself.
- **No OS single sign-on or smart cards**: SecondDesk uses paired certificates
  and PINs, not Kerberos SSO or smart-card redirection.
- **RC6 clipboard**: the clipboard of RC6 is not compatible with later versions.

## Troubleshooting

- **"The other PC does not allow this. Run the SecondDesk setup there and
  turn on sharing."** Run the SecondDesk installer on the remote PC and keep
  the sharing option checked.
- **"The other PC needs a newer version of SecondDesk."** Install the same
  SecondDesk release on both PCs.
- **Sharing stops after a network problem.** The client reconnects by itself,
  after 1 second at first and at most every 15 seconds.
- **`net use` fails or asks for HTTPS.** Re-run the installer on the remote PC
  and check **Allow Windows to mount shared folders over local HTTP**.
- **Print jobs stay in the spool folder.** Check that the printer code matches
  and that your local PC has a program that can print PDF files.
- **Apps on the remote PC do not hear the microphone.** Install a virtual
  audio cable on the remote PC and set it as the default playback device.

## Licences and credits

SecondDesk is free software under the GNU General Public License v3.0
(`LICENSE`). It packages thin forks of
[Sunshine](https://github.com/LizardByte/Sunshine) and
[Moonlight](https://github.com/moonlight-stream) (`moonlight-qt` and
`moonlight-common-c`). SecondDesk is an independent project and is not
affiliated with or endorsed by LizardByte, the Moonlight Game Streaming
Project, Microsoft, or any driver vendor.

See `NOTICE` and `CREDITS.md` for full attribution and third-party notices.
Corresponding source lives at <https://github.com/leopck/SecondDesk>. For
architecture, protocols, helper CLI details, and build commands, see
`DESIGN.md`.
