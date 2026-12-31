#!/usr/bin/env bash
# Set up and start the SecondDesk home server (Headscale v0.29.9 + embedded DERP).
# Safe to rerun: never replaces existing keys, TLS certificates, or the SQLite database.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_DIR="${SECONDDESK_SERVER_DIR:-$SCRIPT_DIR}"
TEMPLATE_FILE="$SCRIPT_DIR/config.yaml.tmpl"
POLICY_SRC="$SCRIPT_DIR/policy.hujson"
COMPOSE_FILE="$SERVER_DIR/compose.yaml"
DEFAULT_ACME_URL="https://acme-v02.api.letsencrypt.org/directory"

DOMAIN=""
EMAIL=""
OWN_RELAY_ONLY=0
ACME_URL="$DEFAULT_ACME_URL"
NO_START=0
SKIP_NET_CHECKS=0
RESET_POLICY=0

usage() {
  cat <<'EOF'
Usage: ./setup.sh --domain <hostname> --email <address> [options]

Required:
  --domain <hostname>    Public domain pointing to this server (example: desk.example.com)
  --email <address>      Email for Let's Encrypt certificate notices

Options:
  --own-relay-only       Disable Tailscale's public relay list and use only your home relay.
  --acme-url <url>       Override ACME directory URL (default: Let's Encrypt production)
  --reset-policy         Overwrite config/policy.hujson with the default least-access policy
  --skip-network-checks  Skip DNS, public IP, and shared-IP (CGNAT) checks
  --no-start             Generate files without starting Docker
  -h, --help             Show this help text

Rerunning ./setup.sh is safe. Existing keys and the database are never replaced.
EOF
}

die() { printf 'Error: %s\n' "$1" >&2; exit 1; }
warn() { printf 'Warning: %s\n' "$1" >&2; }
info() { printf '%s\n' "$1"; }

validate_domain() {
  local d="$1"
  if [[ ! "$d" =~ ^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?(\.[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?)+$ ]]; then
    die "Invalid domain '$d'. Use a plain host name like desk.example.com (no https:// or port)."
  fi
  local lower
  lower="$(printf '%s' "$d" | tr '[:upper:]' '[:lower:]')"
  if [[ "$lower" == "seconddesk.internal" || "$lower" == *.seconddesk.internal ]]; then
    die "Domain '$d' conflicts with MagicDNS base_domain seconddesk.internal."
  fi
}

validate_email() {
  if [[ ! "$1" =~ ^[^[:space:]\"\'\\@]+@[^[:space:]\"\'\\@]+\.[^[:space:]\"\'\\@]+$ ]]; then
    die "Invalid email '$1'. Use an email address like you@example.com."
  fi
}

validate_acme_url() {
  if [[ ! "$1" =~ ^https://[^[:space:]\"\'\\]+$ ]]; then
    die "Invalid --acme-url '$1'. Must start with https:// and contain no spaces or quotes."
  fi
}

check_arch() {
  local arch
  arch="$(uname -m)"
  case "$arch" in
    x86_64|amd64) info "Architecture: amd64 (supported)" ;;
    aarch64|arm64) info "Architecture: arm64 (supported)" ;;
    *) warn "Architecture '$arch' is untested; pinned image supports linux/amd64 and linux/arm64." ;;
  esac
}

require_docker() {
  command -v docker >/dev/null 2>&1 || die "Docker is not installed. Install Docker Engine or Docker Desktop first."
  docker compose version >/dev/null 2>&1 || die "Docker Compose v2 ('docker compose') is missing."
  docker info >/dev/null 2>&1 || die "Cannot connect to Docker. Start Docker and check your user permissions."
}

is_cgnat_or_private_ipv4() {
  local a b c d
  IFS='.' read -r a b c d <<< "$1"
  [[ -n "${a:-}" && -n "${b:-}" && -n "${c:-}" && -n "${d:-}" ]] || return 1
  # RFC 6598 CGNAT (100.64.0.0/10) or RFC 1918 private LAN (double NAT)
  if (( a == 100 && b >= 64 && b <= 127 )); then return 0; fi
  if (( a == 10 )) || (( a == 172 && b >= 16 && b <= 31 )) || (( a == 192 && b == 168 )); then return 0; fi
  return 1
}

get_local_ipv4s() {
  if command -v ip >/dev/null 2>&1; then
    ip -4 -o addr show scope global 2>/dev/null | awk '{print $4}' | cut -d/ -f1 || true
  elif command -v hostname >/dev/null 2>&1; then
    hostname -I 2>/dev/null | tr ' ' '\n' | grep -E '^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$' || true
  fi
}

get_public_ipv4() {
  local ip=""
  if command -v curl >/dev/null 2>&1; then
    ip="$(curl -4fsS --max-time 5 https://api.ipify.org 2>/dev/null || true)"
    [[ "$ip" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]] || ip="$(curl -4fsS --max-time 5 https://ifconfig.me/ip 2>/dev/null || true)"
  fi
  if [[ "$ip" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf '%s' "$ip"
  fi
}

get_router_wan_ipv4() {
  local wan_ip=""
  if command -v upnpc >/dev/null 2>&1; then
    wan_ip="$(upnpc -s 2>/dev/null | awk -F'= ' '/ExternalIPAddress/ {print $2; exit}' | tr -d '[:space:]' || true)"
    if [[ "$wan_ip" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
      printf '%s' "$wan_ip"
      return 0
    fi
  fi
  if command -v python3 >/dev/null 2>&1; then
    wan_ip="$(python3 - <<'PY' 2>/dev/null || true
import re, socket, urllib.parse, urllib.request
msg = (
    "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
    'MAN: "ssdp:discover"\r\nMX: 1\r\n'
    "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n"
).encode()
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
s.settimeout(2.0)
try:
    s.sendto(msg, ("239.255.255.250", 1900))
    data, _ = s.recvfrom(4096)
finally:
    s.close()
m = re.search(rb"(?im)^LOCATION:\s*(\S+)", data)
if not m:
    raise SystemExit(0)
loc = m.group(1).decode("ascii", "ignore").strip()
xml = urllib.request.urlopen(loc, timeout=2.0).read().decode("utf-8", "ignore")
sm = re.search(
    r"<serviceType>\s*(urn:schemas-upnp-org:service:WAN(?:IP|PPP)Connection:\d+)\s*</serviceType>"
    r".*?<controlURL>\s*([^<\s]+)\s*</controlURL>",
    xml, re.S | re.I,
)
if not sm:
    raise SystemExit(0)
svc, ctrl = sm.group(1), sm.group(2)
soap = (
    '<?xml version="1.0"?><s:Envelope xmlns:s="http://schemas.xmlsoap.org/soap/envelope/" '
    's:encodingStyle="http://schemas.xmlsoap.org/soap/encoding/"><s:Body>'
    f'<u:GetExternalIPAddress xmlns:u="{svc}"/></s:Body></s:Envelope>'
).encode()
req = urllib.request.Request(
    urllib.parse.urljoin(loc, ctrl), data=soap,
    headers={"Content-Type": 'text/xml; charset="utf-8"', "SOAPAction": f'"{svc}#GetExternalIPAddress"'},
)
resp = urllib.request.urlopen(req, timeout=2.0).read().decode("utf-8", "ignore")
ipm = re.search(r"<NewExternalIPAddress>\s*([0-9.]+)\s*</NewExternalIPAddress>", resp)
if ipm:
    print(ipm.group(1))
PY
)"
    if [[ "$wan_ip" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
      printf '%s' "$wan_ip"
    fi
  fi
}

print_cgnat_alternatives() {
  cat >&2 <<'EOF'
Outside phones cannot reach this server through a shared IP (CGNAT) or double NAT.
Alternatives:
  1. Ask your internet provider for your own public IPv4 address (opt out of CGNAT).
  2. Use IPv6 if your provider gives a public IPv6 prefix and your router allows TCP 443 and UDP 3478.
  3. Run these same server/ files on a small Linux cloud server (VPS) with its own public IP.
  4. Use Tailscale's hosted service instead of self-hosting Headscale.
EOF
}

check_network_reachability() {
  local domain="$1" pub_ip local_ips dns_ip wan_ip
  info ""
  info "Checking public IP, DNS, and shared-IP (CGNAT) status..."
  pub_ip="$(get_public_ipv4)"
  if [[ -z "$pub_ip" ]]; then
    warn "Could not fetch public IPv4 address. Check your internet connection."
    return 0
  fi
  info "Public IPv4: $pub_ip"

  dns_ip=""
  if command -v getent >/dev/null 2>&1; then
    dns_ip="$(getent ahostsv4 "$domain" 2>/dev/null | awk '{print $1; exit}' || true)"
  elif command -v python3 >/dev/null 2>&1; then
    dns_ip="$(python3 -c 'import socket,sys; print(socket.gethostbyname(sys.argv[1]))' "$domain" 2>/dev/null || true)"
  fi

  if [[ -z "$dns_ip" ]]; then
    warn "Domain '$domain' has no IPv4 DNS record yet. Point its A record to $pub_ip."
  elif [[ "$dns_ip" != "$pub_ip" ]]; then
    warn "Domain '$domain' points to $dns_ip, but your public IPv4 is $pub_ip. Update DNS or DDNS."
  else
    info "DNS A record for $domain matches public IPv4 ($pub_ip)."
  fi

  local_ips="$(get_local_ipv4s)"
  if printf '%s\n' "$local_ips" | grep -Fxq "$pub_ip"; then
    info "Direct public IP detected on this machine (VPS or direct connection). No home router NAT."
    return 0
  fi

  wan_ip="$(get_router_wan_ipv4)"
  if [[ -z "$wan_ip" ]]; then
    warn "Could not read router WAN IP automatically (UPnP is off or blocked)."
    info "Open your router status page and check that its WAN IPv4 equals $pub_ip."
    info "If it starts with 100.64-127.x.x or differs from $pub_ip, your ISP uses shared IP (CGNAT):"
    print_cgnat_alternatives
    return 0
  fi

  info "Router WAN IPv4: $wan_ip"
  if [[ "$wan_ip" != "$pub_ip" ]] || is_cgnat_or_private_ipv4 "$wan_ip"; then
    warn "Shared public IP (CGNAT) or double NAT detected: router WAN is $wan_ip, public IP is $pub_ip."
    print_cgnat_alternatives
  else
    info "OK: router WAN IP matches public IP ($pub_ip). Forward TCP 443 and UDP 3478 to this machine."
  fi
}

check_port_conflicts() {
  command -v ss >/dev/null 2>&1 || return 0
  if [[ -n "$(docker ps -q --filter "name=^/seconddesk-headscale$" 2>/dev/null || true)" ]]; then
    return 0
  fi
  if ss -H -ltn 'sport = :443' 2>/dev/null | grep -q .; then
    die "TCP port 443 is already in use by another program. Stop it before running ./setup.sh."
  fi
  if ss -H -lun 'sport = :3478' 2>/dev/null | grep -q .; then
    die "UDP port 3478 is already in use by another program. Stop it before running ./setup.sh."
  fi
}

render_config() {
  local domain="$1" email="$2" acme_url="$3" own_relay="$4" out_file="$5"
  local derp_block tmp_file
  if (( own_relay == 1 )); then
    derp_block="  # --own-relay-only: Tailscale's public relay list is disabled.
  urls: []
  paths: []
  auto_update_enabled: false"
  else
    derp_block="  # Default: keep Tailscale's public relay list for address discovery (avoids
  # home router hairpin issues) and as an encrypted fallback.
  urls:
    - https://controlplane.tailscale.com/derpmap/default
  paths: []
  auto_update_enabled: true
  update_frequency: 3h"
  fi

  tmp_file="$(mktemp "$SERVER_DIR/config/.config.yaml.XXXXXX")"
  trap 'rm -f "$tmp_file"' RETURN
  while IFS= read -r line || [[ -n "$line" ]]; do
    if [[ "$line" == "__DERP_PUBLIC_BLOCK__" ]]; then
      printf '%s\n' "$derp_block"
    else
      line="${line//__DOMAIN__/$domain}"
      line="${line//__EMAIL__/$email}"
      line="${line//__ACME_URL__/$acme_url}"
      printf '%s\n' "$line"
    fi
  done < "$TEMPLATE_FILE" > "$tmp_file"
  chmod 640 "$tmp_file"
  mv -f "$tmp_file" "$out_file"
  trap - RETURN
}

write_env_file() {
  local uid="$1" gid="$2" domain="$3" own_relay="$4" tmp_env
  tmp_env="$(mktemp "$SERVER_DIR/.env.XXXXXX")"
  trap 'rm -f "$tmp_env"' RETURN
  (
    umask 077
    cat > "$tmp_env" <<EOF
HEADSCALE_UID=${uid}
HEADSCALE_GID=${gid}
SECONDDESK_DOMAIN=${domain}
SECONDDESK_OWN_RELAY_ONLY=${own_relay}
EOF
  )
  chmod 600 "$tmp_env"
  mv -f "$tmp_env" "$SERVER_DIR/.env"
  trap - RETURN
}

tighten_secret_permissions() {
  local data_dir="$SERVER_DIR/data" f
  chmod 700 "$data_dir"
  if [[ -d "$data_dir/cache" ]]; then
    chmod 700 "$data_dir/cache"
    find "$data_dir/cache" -type f -exec chmod 600 {} +
  fi
  for f in "$data_dir/db.sqlite" "$data_dir/db.sqlite-wal" "$data_dir/db.sqlite-shm" \
           "$data_dir/noise_private.key" "$data_dir/derp_server_private.key" \
           "$data_dir/device-labels.tsv"; do
    if [[ -f "$f" ]]; then
      chmod 600 "$f"
    fi
  done
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --domain) [[ $# -ge 2 ]] || die "--domain needs a value."; DOMAIN="$2"; shift 2 ;;
    --email) [[ $# -ge 2 ]] || die "--email needs a value."; EMAIL="$2"; shift 2 ;;
    --own-relay-only) OWN_RELAY_ONLY=1; shift ;;
    --acme-url) [[ $# -ge 2 ]] || die "--acme-url needs a value."; ACME_URL="$2"; shift 2 ;;
    --reset-policy) RESET_POLICY=1; shift ;;
    --skip-network-checks) SKIP_NET_CHECKS=1; shift ;;
    --no-start) NO_START=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) die "Unknown option '$1'. Run ./setup.sh --help for usage." ;;
  esac
done

[[ -n "$DOMAIN" ]] || die "Missing --domain. Example: ./setup.sh --domain desk.example.com --email you@example.com"
[[ -n "$EMAIL" ]] || die "Missing --email. Example: ./setup.sh --domain desk.example.com --email you@example.com"
[[ -f "$TEMPLATE_FILE" ]] || die "Missing template file: $TEMPLATE_FILE"
[[ -f "$POLICY_SRC" ]] || die "Missing policy file: $POLICY_SRC"

validate_domain "$DOMAIN"
validate_email "$EMAIL"
validate_acme_url "$ACME_URL"
DOMAIN="$(printf '%s' "$DOMAIN" | tr '[:upper:]' '[:lower:]')"

check_arch

# Never run Headscale as root inside the container.
RUN_UID="$(id -u)"
RUN_GID="$(id -g)"
if (( RUN_UID == 0 )); then
  RUN_UID=10001
  RUN_GID=10001
fi

mkdir -p "$SERVER_DIR/config" "$SERVER_DIR/data/cache"
chmod 750 "$SERVER_DIR/config"
chmod 700 "$SERVER_DIR/data" "$SERVER_DIR/data/cache"

render_config "$DOMAIN" "$EMAIL" "$ACME_URL" "$OWN_RELAY_ONLY" "$SERVER_DIR/config/config.yaml"

if [[ ! -f "$SERVER_DIR/config/policy.hujson" || "$RESET_POLICY" -eq 1 ]]; then
  cp "$POLICY_SRC" "$SERVER_DIR/config/policy.hujson"
  chmod 640 "$SERVER_DIR/config/policy.hujson"
else
  info "Keeping existing $SERVER_DIR/config/policy.hujson (pass --reset-policy to overwrite)."
fi

write_env_file "$RUN_UID" "$RUN_GID" "$DOMAIN" "$OWN_RELAY_ONLY"
tighten_secret_permissions
if (( $(id -u) == 0 )); then
  chown -R "${RUN_UID}:${RUN_GID}" "$SERVER_DIR/config" "$SERVER_DIR/data"
fi

if (( OWN_RELAY_ONLY == 1 )); then
  info ""
  info "Relay mode: own relay only (--own-relay-only)."
  warn "Tailscale's public relay list is off. Devices on your home LAN may not learn their"
  warn "public IP through a home router without hairpin NAT, so outside connections can"
  warn "fall back to your home relay. Rerun without --own-relay-only to restore the default."
else
  info ""
  info "Relay mode: home relay + Tailscale public relay list (default)."
  info "This avoids the home router hairpin trap so direct connections succeed more often."
  info "Traffic stays end-to-end encrypted; public relays see only device IPs and timing."
fi

if (( SKIP_NET_CHECKS == 0 )); then
  check_network_reachability "$DOMAIN"
fi

if (( NO_START == 1 )); then
  info ""
  info "Configuration generated in $SERVER_DIR/config/ (--no-start given)."
  exit 0
fi

[[ -f "$COMPOSE_FILE" ]] || die "Missing compose file: $COMPOSE_FILE"
require_docker
check_port_conflicts

info ""
info "Validating Headscale configuration..."
docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" run --rm --no-deps headscale configtest

info "Starting SecondDesk home server..."
docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" up -d --remove-orphans

info "Waiting for Headscale to report healthy..."
healthy=0
for _ in $(seq 1 30); do
  if docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" exec -T headscale headscale health >/dev/null 2>&1; then
    healthy=1
    break
  fi
  sleep 1
done

if (( healthy == 0 )); then
  warn "Headscale did not become healthy within 30 seconds. Recent logs:"
  docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" logs --tail 40 headscale >&2 || true
  die "Startup failed. Check DNS for $DOMAIN, port forwards (TCP 443, UDP 3478), and logs above."
fi

for u in admin viewer; do
  if ! docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" exec -T headscale headscale users list -o json \
      | grep -q "\"name\"[[:space:]]*:[[:space:]]*\"${u}\""; then
    docker compose -f "$COMPOSE_FILE" --env-file "$SERVER_DIR/.env" exec -T headscale headscale users create "$u" >/dev/null
  fi
done

tighten_secret_permissions
info ""
"$SCRIPT_DIR/desk" check

cat <<EOF

SecondDesk home server is ready at https://${DOMAIN}

Next steps:
  1. Add your PC (host):  ./desk add pc "Home PC"
  2. Add your phone:      ./desk add phone "My iPhone"
  3. List devices:        ./desk list
  4. Back up keys & DB:   ./desk backup
EOF
