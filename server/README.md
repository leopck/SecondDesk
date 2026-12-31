# SecondDesk Home Server

This folder runs a private, self-hosted VPN server at home so your phone,
tablet, or laptop can reach your PC safely from outside. It uses
[Headscale](https://headscale.net/) (pinned to `v0.29.9`) with its built-in
encrypted relay (DERP).

All streaming traffic stays end-to-end encrypted with WireGuard. Your server
controls which devices may join and blocks every port except Sunshine's six
streaming ports.

## How the network works

```text
  At home (your LAN)                             Outside (mobile data / Wi-Fi)
  +-------------------------------------+        +---------------------------+
  |  Home PC (tag:host)                 |        |  Phone / Tablet / Laptop  |
  |  SecondDesk + Tailscale             |        |  SecondDesk + Tailscale   |
  |  Sunshine ports:                    |        +-------------+-------------+
  |    TCP 47984, 47989, 48010          |                      |
  |    UDP 47998, 47999, 48000          |        WireGuard VPN | (direct UDP
  |  (Admin page 47990 is BLOCKED)      |        encrypted     |  when possible,
  +-----------------+-------------------+                      |  else TCP 443
                    |                                          |  relay)
  +-----------------+-------------------+                      |
  |  Home Server (Linux / Pi / NAS)     |                      |
  |  Headscale v0.29.9 + Relay          |                      |
  +-----------------+-------------------+                      |
                    |                                          |
  +-----------------+-------------------+                      |
  |  Home Router                        +----------------------+
  |  Forward ONLY:                      |        Internet
  |    TCP 443  -> Home Server          |
  |    UDP 3478 -> Home Server          |
  +-------------------------------------+
```

## What you need

- **An always-on Linux machine** (old PC, Raspberry Pi, or NAS on `amd64` or
  `arm64`) with Docker Engine and Docker Compose v2 (`docker compose`).
  These exact files also work unchanged on a small Linux cloud server (VPS).
- **A domain name** that points to your home public IP (for example
  `desk.example.com`). If your home IP changes, use a Dynamic DNS (DDNS)
  service on your router or server to keep that name updated. SecondDesk does
  not bundle a DDNS client.
- **Two router port forwards** to the home server:
  - **TCP 443** (control server, automatic TLS certificates, and relay)
  - **UDP 3478** (STUN address discovery)
  Do **not** open port 80, port 47990, or any other port.

### Running on the same Windows PC (Docker Desktop / WSL2)

You can run this server on the same Windows PC you stream from using Docker
Desktop with the WSL2 backend:

1. Install Docker Desktop (WSL2 enabled) and clone or copy this `server/`
   folder into your WSL2 Linux home directory (for example `~/seconddesk/server`).
2. Run `./setup.sh` inside WSL2 and forward TCP 443 and UDP 3478 on your
   router to your Windows PC.

Honest limits of running on your Windows PC:

- Your Windows PC must stay powered on and awake, and Docker Desktop must stay
  running. If the PC sleeps or restarts without logging in, the server stops.
- An always-on Raspberry Pi, mini PC, NAS, or small VPS is much more reliable.

## Set up the server (3 steps)

### 1. Start the server

Run one command from inside `server/`:

```sh
./setup.sh --domain desk.example.com --email you@example.com
```

`setup.sh` checks your architecture, checks DNS and whether your ISP uses a
shared IP (CGNAT), writes `config/config.yaml` and `config/policy.hujson`,
starts Headscale, and runs `./desk check`.

Rerunning `./setup.sh` is always safe. It never replaces your private keys,
TLS certificates, or device database.

### 2. Forward ports on your router

In your router settings, forward these two ports to the home server's LAN IP:

- **TCP 443** -> Home Server port **443**
- **UDP 3478** -> Home Server port **3478**

Let's Encrypt validates your domain over TCP 443 (`TLS-ALPN-01`), so port 80 is
not needed. Headscale renews certificates automatically.

### 3. Add your devices

Add the PC that shares its screen:

```sh
./desk add pc "Home PC"
```

Add your phone or laptop:

```sh
./desk add phone "My iPhone"
./desk add laptop "Travel Laptop"
```

Each command prints two values to copy: **Server address** (`https://...`) and
a **One-time key** (valid for 1 hour, single use).

- **Windows PC or Windows laptop:** open **SecondDesk** -> **This PC** ->
  **Away from home** -> paste both values -> click **Join**. (The same tab
  joins a laptop as a viewer.)
- **iPhone, iPad, or Android:** see [docs/AWAY-FROM-HOME.md](../docs/AWAY-FROM-HOME.md)
  for exact Tailscale app menu names.

## Everyday commands

| Command | What it does |
|---|---|
| `./desk add pc "Home PC"` | Create a 1-hour single-use key for a host PC (`tag:host`, never expires). |
| `./desk add phone "My iPhone"` | Create a 1-hour single-use key for a phone (expires after 180 days). |
| `./desk add laptop "Work Laptop"` | Create a 1-hour single-use key for a laptop (expires after 180 days). |
| `./desk list` | Show every device's label, hostname, role, IP, status, and expiry date. |
| `./desk remove "My iPhone"` | Cut off a device at once and revoke unused keys for that label. |
| `./desk backup` | Save config, keys, labels, and database to a mode-`0600` `.tar.gz` file. |
| `./desk restore <file>` | Restore a backup with automatic rollback if anything fails. |
| `./desk update` | Show pinned version details (`--apply` backs up and applies an update). |
| `./desk check` | Check health, config, policy, file modes, TLS, hairpin NAT, and expiry. |

## Key expiry (180 days) and renewal

- **Host PCs (`pc`, `tag:host`) never expire.** Your PC at home will not drop
  off the VPN silently.
- **Phones and laptops (`viewer`) expire after 180 days.** `./desk list` and
  `./desk check` warn you 14 days before a device expires.
- **What you see after 180 days:** Tailscale on the phone or laptop shows
  **Key expired** (or asks you to log in again), and SecondDesk cannot reach
  your PC.
- **How to renew in one command:** run `./desk add` with the same kind and
  label, then paste the new one-time key into Tailscale on that device:

```sh
./desk add phone "My iPhone"
```

Renewing updates the existing device in place (same name and Tailscale IP) for
another 180 days.

## Hairpin NAT explained plainly

Most home routers do not support **NAT hairpinning** (routing traffic from your
home LAN out to your public IP and back into your home LAN). That affects two
things:

### 1. Address discovery for direct connections (default vs `--own-relay-only`)

If your home PC only asks a STUN discovery server on its own LAN, it sees a
private LAN IP (`192.168.x.x`) instead of your public IP. That can prevent
direct peer-to-peer connections from outside and force traffic through the
slower relay.

- **Default (recommended):** Headscale keeps Tailscale's public relay list for
  address discovery and as a fallback. Your stream stays end-to-end encrypted;
  public relays see only device IPs and packet timing, never your screen,
  clipboard, or keys.
- **Strict self-hosted mode:** pass `--own-relay-only` to `./setup.sh` to
  disable Tailscale's public relay list and use only your home relay. Without
  external address discovery or router port mapping, outside devices can fall
  back to your home relay.
- **Mobile data / symmetric NAT and router port mapping (UPnP / NAT-PMP):**
  when a phone is behind a strict (symmetric) mobile NAT and your home router
  drops unsolicited UDP packets, direct hole-punching can fail even with
  external STUN and fall back to a relay. Enabling **NAT-PMP** or **UPnP** on
  your home router lets the PC request a direct UDP port mapping from the
  router so symmetric-NAT phones can connect directly (trade-off: any device on
  your home LAN can ask the router to open a port without prompting you).

### 2. Phones on home Wi-Fi reaching `https://desk.example.com` (TCP 443)

If your router lacks hairpin NAT on TCP 443, a phone using your public domain
works on mobile data but **cannot reach the server while on home Wi-Fi**.
`./desk check` tests this from your LAN and warns you.

**Fix:** add a local DNS entry (often called "DNS rewrite", "Local DNS", or
"Host override") on your home router, Pi-hole, or AdGuard Home that maps
`desk.example.com` to your home server's LAN IP (for example `192.168.1.50`).

## Shared public IP (CGNAT)

Some internet providers share one public IPv4 address across many homes
(**CGNAT**). During setup, `./setup.sh` compares your router's WAN IP with your
public IPv4 address. If they differ, or the router WAN IP is in
`100.64.0.0/10`, outside devices cannot reach a server behind that router.

Alternatives:

1. Ask your internet provider for your own public IPv4 address (opt out of CGNAT).
2. Use IPv6 if your provider gives your home a public IPv6 prefix and your
   router lets you allow inbound TCP 443 and UDP 3478.
3. Run these exact same `server/` files on a small Linux cloud server (VPS).
4. Use Tailscale's hosted control plane instead of self-hosting Headscale.

## Security design

- **Default deny policy (`policy.hujson`):** phones and laptops (`viewer`) may
  reach host PCs (`tag:host`) **only** on Sunshine's six streaming ports:
  TCP `47984`, `47989`, `48010` and UDP `47998`, `47999`, `48000`.
- **Blocked by policy:** Sunshine's Web UI (`47990`), SSH (`22`), SMB (`445`),
  RDP (`3389`), viewer-to-viewer traffic, and any connection started by a host
  PC.
- **Hardened container (`compose.yaml`):** pinned `v0.29.9` multi-arch SHA-256
  digest, non-root UID/GID, read-only root filesystem, `cap_drop: [ALL]` (host
  port 443 maps to container port 8443 so zero capabilities are needed),
  `no-new-privileges`, `0600` secret file modes, log rotation (`10m` x 5),
  loopback-only metrics and gRPC, and no open sign-up.

## Troubleshooting

- **TLS certificate fails to issue:** check that your domain's DNS `A` record
  matches your public IP, TCP 443 is forwarded to the server, and your ISP does
  not use CGNAT or block port 443.
- **Works on mobile data, fails on home Wi-Fi:** your router lacks TCP 443
  hairpin NAT. Add a local DNS entry on your router for your server domain
  pointing to the server's LAN IP.
- **"Tailscale is connecting..." after a restart:** this message can show for
  a few seconds while Tailscale reconnects after a PC or server restart. Wait a
  moment before retrying.
- **Stream connects but feels sluggish or high latency:** run
  `tailscale ping <host-ip>` on a laptop. If it shows `via DERP(...)` instead
  of a direct IP, check that UDP 3478 is forwarded, keep the default relay list
  enabled (not `--own-relay-only`), and consider enabling NAT-PMP or UPnP on
  your home router for mobile-data (symmetric NAT) networks.
- **`./desk remove` says the name is ambiguous:** two devices share that label.
  Run `./desk list` and pass the numeric `ID` instead.
- **Lost or stolen phone:** run `./desk remove "My iPhone"` at once, then
  unpair it in Sunshine (`https://127.0.0.1:47990` -> **PIN** -> **Unpair**).

## Honest limits

- This server secures network access to your PC, not your PC's Windows login.
  Keep a strong Windows password and Sunshine pairing PIN.
- If your home internet goes down or the home server powers off, outside
  devices cannot join or relay until it comes back.
- Back up your server after adding devices (`./desk backup`) and keep the file
  offline. If you lose `data/db.sqlite` and `data/noise_private.key`, you must
  re-add every device.
- The SecondDesk Windows launcher checks that Headscale keys match the
  `hskey-auth-<12>-<64>` format from Headscale `v0.29.x`. Update SecondDesk and
  this server together when moving to a newer Headscale release.
