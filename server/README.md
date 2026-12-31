# SecondDesk Home Server

This folder runs a private VPN server at home so your phone, tablet, or laptop
can reach your PC safely from outside. It uses
[Headscale](https://headscale.net/) (`v0.29.9`) with its built-in encrypted
relay (DERP).

All traffic stays end-to-end encrypted with WireGuard. Your server controls
which devices may join and blocks every port except Sunshine's six streaming
ports.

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
  +-----------------+-------------------+                      |  else your home
                    |                                          |  TCP 443 relay)
  +-----------------+-------------------+                      |
  |  Home Server (Linux / Pi / NAS)     |                      |
  |  Headscale v0.29.9 + Home Relay     |                      |
  +-----------------+-------------------+                      |
                    |                                          |
  +-----------------+-------------------+                      |
  |  Home Router                        +----------------------+
  |  Forward ONE port only:             |        Internet
  |    TCP 443 -> Home Server           |
  +-------------------------------------+
```

## What you need

- **An always-on Linux machine** (`amd64` or `arm64`: old PC, Raspberry Pi, or
  NAS) with Docker Engine and Docker Compose v2 (`docker compose`). The same
  files also work unchanged on a small Linux cloud server (VPS).
- **A domain name** pointing to your public IP (for example
  `desk.example.com`). If your home IP changes, use Dynamic DNS (DDNS) on your
  router or server. SecondDesk does not bundle a DDNS client.
- **One router port forward:** **TCP 443** -> Home Server port **443**. Do not
  open port 80, port 47990, or any other port.

### Running on the same Windows PC (Docker Desktop / WSL2)

You can run this server on your Windows PC inside WSL2 with Docker Desktop
enabled. Copy `server/` into your WSL2 Linux home folder, run `./setup.sh`, and
forward TCP 443 on your router to that PC.

Limit: your Windows PC must stay powered on and awake, and Docker Desktop must
stay running. An always-on Pi, mini PC, NAS, or VPS is much more reliable.

## Set up in 3 steps

### 1. Start the server

```sh
./setup.sh --domain desk.example.com --email you@example.com
```

This checks your architecture, DNS, and shared-IP (CGNAT) status, writes
`config/config.yaml`, `config/derp.yaml`, and `config/policy.hujson`, starts
Headscale, and runs `./desk check`.

Rerunning `./setup.sh` is safe. It never replaces keys, TLS certificates, the
database, or custom `config/derp.yaml` / `config/policy.hujson` edits.

### 2. Forward TCP 443 on your router

Forward **TCP 443** to your home server's LAN IP. Let's Encrypt verifies your
domain over TCP 443 (`TLS-ALPN-01`), so port 80 is never needed, and Headscale
renews certificates automatically.

### 3. Add devices

```sh
./desk add pc "Home PC"
./desk add phone "My iPhone"
./desk add laptop "Travel Laptop"
```

Each command prints two values to copy: **Server address** (`https://...`) and
a **One-time key** (valid for 1 hour, single use).

- **Windows PC or Windows laptop:** open **SecondDesk** -> **This PC** ->
  **Away from home** -> paste both values -> **Join**.
- **iPhone, iPad, or Android:** see
  [docs/AWAY-FROM-HOME.md](../docs/AWAY-FROM-HOME.md).

## Everyday commands

| Command | What it does |
|---|---|
| `./desk add <phone\|laptop\|pc> "<label>"` | Create a 1-hour single-use key and save the label. |
| `./desk list` | Show every device's label, hostname, role, IP, status, and expiry. |
| `./desk remove "<label>"` | Cut off a device at once and revoke unused keys for that label. |
| `./desk backup [file]` | Save config, keys, labels, and database to a mode-`0600` archive. |
| `./desk restore <file>` | Restore a backup with automatic rollback on error. |
| `./desk update [--apply]` | Show pinned digest (`--apply` backs up and updates). |
| `./desk check` | Check health, config, policy, file modes, TLS, hairpin NAT, expiry. |

## Relay, privacy, and direct connections

- **Only your home relay handles streams.** No stream data ever goes through a
  third party. Relayed streams use your home internet upload speed (like any
  stream from home).
- **Two public STUN servers (`config/derp.yaml`):** `stun.cloudflare.com:3478`
  and `stun.l.google.com:19302` let devices learn their public IP address so
  direct connections succeed reliably. Those two services see only the device's
  public address, never device names, keys, or content. You can change them in
  `config/derp.yaml` and run `docker compose restart headscale`.
- **Direct vs relayed connections:** direct UDP works from ordinary Wi-Fi
  networks without extra router changes. On strict mobile-data (symmetric NAT)
  networks, traffic falls back to your home TCP 443 relay unless your home
  router lets the PC open a temporary UDP port with **NAT-PMP** or **UPnP**
  (trade-off: any device on your home LAN can ask the router to open a port
  without prompting you).
- **Phones on home Wi-Fi (TCP 443 hairpin NAT):** if Tailscale works on mobile
  data but fails on home Wi-Fi, your router lacks TCP 443 hairpin NAT. Add a
  local DNS entry on your router (or Pi-hole / AdGuard Home) pointing
  `desk.example.com` to your server's LAN IP. `./desk check` tests this from
  the LAN.

## Key expiry (180 days) and lost devices

- **Host PCs (`tag:host`) never expire.**
- **Phones and laptops (`viewer`) expire after 180 days.** `./desk list` and
  `./desk check` warn 14 days ahead. When expired, Tailscale shows **Key
  expired** and SecondDesk cannot reach the PC. Renew in one command:
  `./desk add phone "My iPhone"` (or `laptop`), then paste the new key on that
  device.
- **Lost phone or laptop:** run `./desk remove "My iPhone"` at once, then
  unpair it in Sunshine (`https://127.0.0.1:47990` -> **PIN** -> **Unpair**).

## Shared public IP (CGNAT)

`./setup.sh` compares your router's WAN IP with your public IPv4. If they
differ (or WAN is in `100.64.0.0/10`), your ISP shares one public IP across
homes and outside devices cannot reach your router directly. Alternatives:

1. Ask your ISP for your own public IPv4 address.
2. Use IPv6 if your ISP provides a public prefix and your router allows inbound
   TCP 443.
3. Run these same `server/` files on a small Linux VPS.
4. Use Tailscale's hosted service instead of self-hosting Headscale.

## Security design and honest limits

- **Default deny (`policy.hujson`):** viewers reach `tag:host` PCs only on TCP
  `47984`, `47989`, `48010` and UDP `47998`, `47999`, `48000`. Sunshine's Web
  UI (`47990`), SSH (`22`), viewer-to-viewer traffic, and host-initiated
  connections are blocked.
- **Hardened container (`compose.yaml`):** pinned `v0.29.9` multi-arch SHA-256
  digest, non-root UID/GID, read-only root filesystem, `cap_drop: [ALL]` (host
  port 443 maps to container 8443), `no-new-privileges`, `0600` secrets, log
  rotation (`10m` x 5), loopback-only metrics/gRPC/STUN, no open sign-up.
- **Limits:** this secures network access, not your Windows password. If your
  home internet or server is offline, remote access stops. Keep offline backups
  (`./desk backup`). The Windows launcher validates keys against Headscale
  `v0.29.x`'s `hskey-auth-<12>-<64>` format; update SecondDesk and the server
  together on Headscale upgrades.

## Troubleshooting

- **"Tailscale is connecting..." after a restart:** wait a few seconds while
  Tailscale reconnects after a PC or server restart.
- **TLS certificate fails:** check that your domain's DNS `A` record matches
  your public IP, TCP 443 is forwarded, and your ISP does not use CGNAT.
- **Works on mobile data, fails on home Wi-Fi:** add a local DNS entry on your
  router pointing your domain to the server's LAN IP.
- **`./desk remove` says the name is ambiguous:** run `./desk list` and pass
  the numeric `ID`.
