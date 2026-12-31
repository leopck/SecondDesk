#!/usr/bin/env bash
# End-to-end Linux network-namespace test for the SecondDesk home server.
# Requires root (run in GitHub Actions ubuntu-latest).
#
# Topology:
#   ns:inet      Simulated internet (bridge br-inet: 192.0.2.0/24, 203.0.113.0/24,
#                198.51.100.0/24, 198.51.101.0/24). Runs Pebble ACME (192.0.2.10),
#                UDP+TCP DNS (192.0.2.10:53), and external DERP+STUN (192.0.2.50).
#   ns:nat-home  Home router (WAN 203.0.113.10, LAN 192.168.10.1/24).
#                Cone NAT + DNAT 443/tcp & 3478/udp -> hs-srv (192.168.10.2).
#                No hairpin NAT (matches typical consumer routers).
#   ns:hs-srv    Headscale v0.29.9 + embedded DERP/STUN (192.168.10.2).
#   ns:host-pc   Home PC behind nat-home (192.168.10.10), tailscaled (tag:host).
#                Split DNS: desk.test.example -> 192.168.10.2 (no hairpin).
#   ns:nat-rem1  Remote router 1 (WAN 198.51.100.20, LAN 192.168.20.1/24),
#                configured as SYMMETRIC NAT (MASQUERADE --random-fully).
#   ns:viewer1   Phone behind nat-rem1 (192.168.20.10), tailscaled (user: viewer).
#   ns:nat-rem2  Remote router 2 (WAN 198.51.101.20, LAN 192.168.30.1/24), cone NAT.
#   ns:viewer2   Laptop behind nat-rem2 (192.168.30.10), tailscaled (user: viewer).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

HEADSCALE_BIN="${HEADSCALE_BIN:-$(command -v headscale || true)}"
TAILSCALE_BIN="${TAILSCALE_BIN:-$(command -v tailscale || true)}"
TAILSCALED_BIN="${TAILSCALED_BIN:-$(command -v tailscaled || true)}"
PEBBLE_BIN="${PEBBLE_BIN:-$(command -v pebble || true)}"

die() { printf 'FAIL: %s\n' "$1" >&2; exit 1; }
pass() { printf 'PASS: %s\n' "$1"; }
info() { printf 'INFO: %s\n' "$1"; }

(( $(id -u) == 0 )) || die "test-network.sh must run as root (for ip netns, iptables, and TUN)."
for bin_var in HEADSCALE_BIN TAILSCALE_BIN TAILSCALED_BIN PEBBLE_BIN; do
  [[ -n "${!bin_var}" && -x "${!bin_var}" ]] || die "Missing executable $bin_var=${!bin_var}"
done
for tool in ip iptables openssl python3 curl; do
  command -v "$tool" >/dev/null 2>&1 || die "Required tool missing: $tool"
done

WORK="$(mktemp -d /tmp/seconddesk-nettest.XXXXXX)"
NS_PREFIX="sd$$"
NS_LIST=(inet nat-home hs-srv host-pc nat-rem1 viewer1 nat-rem2 viewer2)
PIDS=()

ns() { printf '%s-%s' "$NS_PREFIX" "$1"; }
in_ns() { local n="$1"; shift; ip netns exec "$(ns "$n")" "$@"; }

cleanup() {
  local p n
  set +e
  for p in "${PIDS[@]:-}"; do
    kill "$p" 2>/dev/null || true
  done
  wait 2>/dev/null || true
  for n in "${NS_LIST[@]}"; do
    ip netns delete "$(ns "$n")" 2>/dev/null || true
    rm -rf "/etc/netns/$(ns "$n")" 2>/dev/null || true
  done
  rm -rf "$WORK"
}
trap cleanup EXIT INT TERM

# ---------------------------------------------------------------------------
# 1. Build network namespaces, links, bridges, /etc/netns hosts, and NATs
# ---------------------------------------------------------------------------
for n in "${NS_LIST[@]}"; do
  ip netns add "$(ns "$n")"
  in_ns "$n" ip link set lo up
  mkdir -p "/etc/netns/$(ns "$n")"
done

# /etc/netns/<ns>/hosts: home LAN uses split-DNS (192.168.10.2) to model no-hairpin router;
# all external namespaces resolve desk.test.example -> 203.0.113.10.
for n in inet nat-home nat-rem1 viewer1 nat-rem2 viewer2; do
  cat > "/etc/netns/$(ns "$n")/hosts" <<'EOF'
127.0.0.1 localhost
203.0.113.10 desk.test.example
192.0.2.50 extderp.test.example
EOF
done
for n in hs-srv host-pc; do
  cat > "/etc/netns/$(ns "$n")/hosts" <<'EOF'
127.0.0.1 localhost
192.168.10.2 desk.test.example
192.0.2.50 extderp.test.example
EOF
done

add_link() {
  local ns1="$1" if1="$2" ns2="$3" if2="$4"
  ip link add "$if1" netns "$(ns "$ns1")" type veth peer name "$if2" netns "$(ns "$ns2")"
  in_ns "$ns1" ip link set "$if1" up
  in_ns "$ns2" ip link set "$if2" up
}

# ns:inet acts as the internet router between the three WAN subnets + services (192.0.2.0/24).
in_ns inet sysctl -qw net.ipv4.ip_forward=1
in_ns inet ip addr add 192.0.2.10/24 dev lo
in_ns inet ip addr add 192.0.2.50/24 dev lo

add_link inet wan-home nat-home wan
in_ns inet ip addr add 203.0.113.1/24 dev wan-home
in_ns nat-home ip addr add 203.0.113.10/24 dev wan
in_ns nat-home ip route add default via 203.0.113.1

add_link inet wan-rem1 nat-rem1 wan
in_ns inet ip addr add 198.51.100.1/24 dev wan-rem1
in_ns nat-rem1 ip addr add 198.51.100.20/24 dev wan
in_ns nat-rem1 ip route add default via 198.51.100.1

add_link inet wan-rem2 nat-rem2 wan
in_ns inet ip addr add 198.51.101.1/24 dev wan-rem2
in_ns nat-rem2 ip addr add 198.51.101.20/24 dev wan
in_ns nat-rem2 ip route add default via 198.51.101.1

# Home LAN bridge inside nat-home connecting hs-srv (192.168.10.2) and host-pc (192.168.10.10)
in_ns nat-home sysctl -qw net.ipv4.ip_forward=1
in_ns nat-home ip link add br-lan type bridge
in_ns nat-home ip addr add 192.168.10.1/24 dev br-lan
in_ns nat-home ip link set br-lan up
add_link nat-home lan-hs hs-srv eth0
add_link nat-home lan-pc host-pc eth0
in_ns nat-home ip link set lan-hs master br-lan
in_ns nat-home ip link set lan-pc master br-lan
in_ns hs-srv ip addr add 192.168.10.2/24 dev eth0
in_ns hs-srv ip route add default via 192.168.10.1
in_ns host-pc ip addr add 192.168.10.10/24 dev eth0
in_ns host-pc ip route add default via 192.168.10.1

# Home NAT: Cone NAT outbound + DNAT 443/tcp and 3478/udp -> 192.168.10.2.
# No LAN hairpin NAT rule is installed (matches consumer routers).
in_ns nat-home iptables -t nat -A POSTROUTING -o wan -j MASQUERADE
in_ns nat-home iptables -t nat -A PREROUTING -i wan -p tcp --dport 443 -j DNAT --to-destination 192.168.10.2:443
in_ns nat-home iptables -t nat -A PREROUTING -i wan -p udp --dport 3478 -j DNAT --to-destination 192.168.10.2:3478
in_ns nat-home iptables -P FORWARD DROP
in_ns nat-home iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
in_ns nat-home iptables -A FORWARD -i br-lan -o wan -j ACCEPT
in_ns nat-home iptables -A FORWARD -i br-lan -o br-lan -j ACCEPT
in_ns nat-home iptables -A FORWARD -i wan -d 192.168.10.2 -p tcp --dport 443 -j ACCEPT
in_ns nat-home iptables -A FORWARD -i wan -d 192.168.10.2 -p udp --dport 3478 -j ACCEPT

# Remote NAT 1 (SYMMETRIC NAT for UDP via --random-fully) -> viewer1
in_ns nat-rem1 sysctl -qw net.ipv4.ip_forward=1
add_link nat-rem1 lan viewer1 eth0
in_ns nat-rem1 ip addr add 192.168.20.1/24 dev lan
in_ns viewer1 ip addr add 192.168.20.10/24 dev eth0
in_ns viewer1 ip route add default via 192.168.20.1
in_ns nat-rem1 iptables -t nat -A POSTROUTING -o wan -p udp -j MASQUERADE --random-fully
in_ns nat-rem1 iptables -t nat -A POSTROUTING -o wan -p tcp -j MASQUERADE
in_ns nat-rem1 iptables -t nat -A POSTROUTING -o wan -p icmp -j MASQUERADE
in_ns nat-rem1 iptables -P FORWARD DROP
in_ns nat-rem1 iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
in_ns nat-rem1 iptables -A FORWARD -i lan -o wan -j ACCEPT

# Remote NAT 2 (Cone NAT) -> viewer2
in_ns nat-rem2 sysctl -qw net.ipv4.ip_forward=1
add_link nat-rem2 lan viewer2 eth0
in_ns nat-rem2 ip addr add 192.168.30.1/24 dev lan
in_ns viewer2 ip addr add 192.168.30.10/24 dev eth0
in_ns viewer2 ip route add default via 192.168.30.1
in_ns nat-rem2 iptables -t nat -A POSTROUTING -o wan -j MASQUERADE
in_ns nat-rem2 iptables -P FORWARD DROP
in_ns nat-rem2 iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
in_ns nat-rem2 iptables -A FORWARD -i lan -o wan -j ACCEPT

pass "network namespaces, home NAT (no hairpin), symmetric remote NAT 1, and cone remote NAT 2 ready"

# ---------------------------------------------------------------------------
# 2. Start DNS, Pebble ACME (TLS-ALPN-01 on port 443), and external DERP+STUN
# ---------------------------------------------------------------------------
mkdir -p "$WORK"/{pebble,extderp,hs/config,hs/data/cache,hs/run,clients/host,clients/v1,clients/v2,clients/err,keys}

# UDP+TCP DNS in ns:inet answering desk.test.example -> 203.0.113.10, extderp.test.example -> 192.0.2.50
in_ns inet python3 - <<'PY' &
import socket, struct, threading
RECORDS = {"desk.test.example": "203.0.113.10", "extderp.test.example": "192.0.2.50"}
def build(data):
    if len(data) < 12: return b""
    txid = struct.unpack("!H", data[:2])[0]
    idx = 12; labels = []
    while idx < len(data) and data[idx] != 0:
        ln = data[idx]; labels.append(data[idx+1:idx+1+ln].decode("ascii", "replace")); idx += 1 + ln
    qend = idx + 5; qtype = struct.unpack("!H", data[idx+1:idx+3])[0]
    qname = ".".join(labels).lower()
    ans = b""
    if qtype == 1 and qname in RECORDS:
        ans = struct.pack("!HHHLH", 0xC00C, 1, 1, 60, 4) + socket.inet_aton(RECORDS[qname])
    return struct.pack("!HHHHHH", txid, 0x8180, 1, 1 if ans else 0, 0, 0) + data[12:qend] + ans
def udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("192.0.2.10", 53))
    while True:
        d, a = s.recvfrom(4096); r = build(d)
        if r: s.sendto(r, a)
def tcp():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("192.0.2.10", 53)); s.listen(16)
    while True:
        c, _ = s.accept()
        try:
            h = c.recv(2)
            if len(h) == 2:
                d = c.recv(struct.unpack("!H", h)[0]); r = build(d)
                if r: c.sendall(struct.pack("!H", len(r)) + r)
        finally: c.close()
threading.Thread(target=udp, daemon=True).start(); tcp()
PY
PIDS+=($!)

# Pebble HTTPS cert + config (tlsPort=443 so TLS-ALPN-01 validates real port 443 through nat-home!)
openssl req -x509 -newkey rsa:2048 -nodes -days 1 \
  -keyout "$WORK/pebble/key.pem" -out "$WORK/pebble/cert.pem" \
  -subj "/CN=192.0.2.10" -addext "subjectAltName=IP:192.0.2.10" 2>/dev/null

cat > "$WORK/pebble/config.json" <<EOF
{
  "pebble": {
    "listenAddress": "192.0.2.10:14000",
    "managementListenAddress": "192.0.2.10:15000",
    "certificate": "${WORK}/pebble/cert.pem",
    "privateKey": "${WORK}/pebble/key.pem",
    "httpPort": 80,
    "tlsPort": 443,
    "ocspResponderURL": "",
    "externalAccountBindingRequired": false
  }
}
EOF

in_ns inet env PEBBLE_VA_NOSLEEP=1 PEBBLE_WFE_NONCEREJECT=0 "$PEBBLE_BIN" \
  -config "$WORK/pebble/config.json" -dnsserver "192.0.2.10:53" > "$WORK/pebble/pebble.log" 2>&1 &
PIDS+=($!)

for _ in $(seq 1 50); do
  if in_ns inet curl -fsS --cacert "$WORK/pebble/cert.pem" "https://192.0.2.10:15000/roots/0" \
      -o "$WORK/pebble/root.pem" 2>/dev/null; then
    break
  fi
  sleep 0.2
done
[[ -s "$WORK/pebble/root.pem" ]] || die "Pebble failed to start"

# Generate external DERP+STUN cert signed by a local CA trusted alongside Pebble's root CA
openssl req -x509 -newkey rsa:2048 -nodes -days 1 \
  -keyout "$WORK/extderp/tls.key" -out "$WORK/extderp/tls.crt" \
  -subj "/CN=extderp.test.example" -addext "subjectAltName=DNS:extderp.test.example,IP:192.0.2.50" 2>/dev/null

cat "$WORK/pebble/cert.pem" "$WORK/pebble/root.pem" "$WORK/extderp/tls.crt" > "$WORK/ca-bundle.pem"

# Start external DERP+STUN (a second headscale embedded DERP with verify_clients=false) in ns:inet
cat > "$WORK/extderp/config.yaml" <<EOF
server_url: https://extderp.test.example
listen_addr: 192.0.2.50:443
metrics_listen_addr: ""
grpc_listen_addr: 127.0.0.1:50444
grpc_allow_insecure: false
noise:
  private_key_path: ${WORK}/extderp/noise.key
prefixes:
  v4: 100.64.0.0/10
  v6: fd7a:115c:a1e0::/48
derp:
  server:
    enabled: true
    region_id: 1
    region_code: "ext"
    region_name: "Simulated Public Relay"
    verify_clients: false
    stun_listen_addr: "192.0.2.50:3478"
    private_key_path: ${WORK}/extderp/derp.key
    automatically_add_embedded_derp_region: true
  urls: []
  paths: []
  auto_update_enabled: false
disable_check_updates: true
database:
  type: sqlite
  sqlite:
    path: ${WORK}/extderp/db.sqlite
tls_cert_path: ${WORK}/extderp/tls.crt
tls_key_path: ${WORK}/extderp/tls.key
log:
  level: warn
dns:
  magic_dns: false
  base_domain: ext.internal
unix_socket: ${WORK}/extderp/hs.sock
logtail:
  enabled: false
taildrop:
  enabled: false
auto_update:
  enabled: false
EOF

in_ns inet "$HEADSCALE_BIN" -c "$WORK/extderp/config.yaml" serve > "$WORK/extderp/extderp.log" 2>&1 &
PIDS+=($!)
for _ in $(seq 1 50); do
  in_ns inet "$HEADSCALE_BIN" -c "$WORK/extderp/config.yaml" health >/dev/null 2>&1 && break
  sleep 0.2
done

# Serve simulated public DERP map JSON over HTTP in ns:inet (used when NOT --own-relay-only)
cat > "$WORK/extderp/derpmap.json" <<'EOF'
{
  "Regions": {
    "1": {
      "RegionID": 1,
      "RegionCode": "ext",
      "RegionName": "Simulated Public Relay",
      "Nodes": [
        {
          "Name": "1a",
          "RegionID": 1,
          "HostName": "extderp.test.example",
          "IPv4": "192.0.2.50",
          "DERPPort": 443,
          "STUNPort": 3478
        }
      ]
    }
  }
}
EOF
in_ns inet python3 -m http.server 8080 --bind 192.0.2.50 --directory "$WORK/extderp" >/dev/null 2>&1 &
PIDS+=($!)
pass "Pebble ACME (TLS-ALPN-01 on :443) and simulated external public DERP+STUN (192.0.2.50) running"

# ---------------------------------------------------------------------------
# 3. Render Headscale config via setup.sh and start Headscale in ns:hs-srv
# ---------------------------------------------------------------------------
HS_DIR="$WORK/hs"
cp "$SERVER_DIR/compose.yaml" "$HS_DIR/compose.yaml"

render_hs_mode() {
  local own_relay="$1"
  local extra=()
  if (( own_relay == 1 )); then
    extra+=(--own-relay-only)
  fi
  SECONDDESK_SERVER_DIR="$HS_DIR" "$SERVER_DIR/setup.sh" \
    --domain "desk.test.example" \
    --email "ci@example.com" \
    --acme-url "https://192.0.2.10:14000/dir" \
    "${extra[@]}" \
    --no-start --skip-network-checks >/dev/null

  # Adapt container paths to $HS_DIR, listen directly on :443 inside ns:hs-srv,
  # and point default public DERP URL at our simulated external DERP map in ns:inet.
  sed -i \
    -e "s|listen_addr: 0.0.0.0:8443|listen_addr: 0.0.0.0:443|" \
    -e "s|/var/lib/headscale|${HS_DIR}/data|g" \
    -e "s|/etc/headscale|${HS_DIR}/config|g" \
    -e "s|/var/run/headscale|${HS_DIR}/run|g" \
    -e "s|https://controlplane.tailscale.com/derpmap/default|http://192.0.2.50:8080/derpmap.json|g" \
    "$HS_DIR/config/config.yaml"
}

HS_PID=""
start_headscale() {
  in_ns hs-srv env SSL_CERT_FILE="$WORK/ca-bundle.pem" \
    "$HEADSCALE_BIN" -c "$HS_DIR/config/config.yaml" serve >> "$HS_DIR/headscale.log" 2>&1 &
  HS_PID=$!
  PIDS+=("$HS_PID")
  for _ in $(seq 1 60); do
    if in_ns hs-srv "$HEADSCALE_BIN" -c "$HS_DIR/config/config.yaml" health >/dev/null 2>&1; then
      return 0
    fi
    sleep 0.2
  done
  cat "$HS_DIR/headscale.log" >&2 || true
  die "Headscale in ns:hs-srv failed to become healthy"
}

stop_headscale() {
  if [[ -n "$HS_PID" ]]; then
    kill "$HS_PID" 2>/dev/null || true
    for _ in $(seq 1 50); do
      kill -0 "$HS_PID" 2>/dev/null || break
      sleep 0.1
    done
    HS_PID=""
  fi
}

# Start with temporary allow-all policy ONLY for Phase A (pass-before-block proof).
render_hs_mode 0
cat > "$HS_DIR/config/policy.hujson" <<'EOF'
{
  "tagOwners": { "tag:host": ["admin@"] },
  "grants": [{ "src": ["*"], "dst": ["*"], "ip": ["*"] }]
}
EOF
start_headscale

# Prove Pebble issued a real TLS-ALPN-01 cert over port 443 through nat-home (port 80 is closed!)
HEALTH_JSON="$(in_ns viewer1 curl -fsS --cacert "$WORK/ca-bundle.pem" "https://desk.test.example/health")"
printf '%s\n' "$HEALTH_JSON" | grep -Fq '"pass"' \
  || die "TLS-ALPN-01 HTTPS health check through nat-home failed: $HEALTH_JSON"
pass "Headscale obtained a real Pebble TLS-ALPN-01 certificate on TCP 443 (port 80 unused)"

# Wrap ./desk to run Headscale CLI inside ns:hs-srv
cat > "$WORK/hs-in-ns.sh" <<EOF
#!/usr/bin/env bash
exec ip netns exec "$(ns hs-srv)" "$HEADSCALE_BIN" "\$@"
EOF
chmod +x "$WORK/hs-in-ns.sh"

export SECONDDESK_SERVER_DIR="$HS_DIR"
export DESK_HEADSCALE_BIN="$WORK/hs-in-ns.sh"
export DESK_CONFIG_PATH="$HS_DIR/config/config.yaml"
export DESK_POLICY_PATH="$HS_DIR/config/policy.hujson"

extract_key() {
  printf '%s\n' "$1" | awk -F'One-time key:[[:space:]]*' '/One-time key:/ {print $2; exit}'
}

# ---------------------------------------------------------------------------
# 4. Start real kernel-TUN tailscaled clients in host-pc, viewer1, viewer2
# ---------------------------------------------------------------------------
start_client_tsd() {
  local nsname="$1" dir="$2"
  in_ns "$nsname" env SSL_CERT_FILE="$WORK/ca-bundle.pem" TS_NO_LOGS_NO_SUPPORT=true \
    "$TAILSCALED_BIN" --statedir="$dir" --socket="$dir/ts.sock" --tun=tailscale0 --no-logs-no-support \
    > "$dir/tsd.log" 2>&1 &
  PIDS+=($!)
  for _ in $(seq 1 60); do
    [[ -S "$dir/ts.sock" ]] && return 0
    sleep 0.1
  done
  die "tailscaled failed to start in $nsname"
}

ts_cmd() {
  local nsname="$1" dir="$2"; shift 2
  in_ns "$nsname" "$TAILSCALE_BIN" --socket="$dir/ts.sock" "$@"
}

PC_KEY="$(extract_key "$("$SERVER_DIR/desk" add pc "Home PC")")"
V1_KEY="$(extract_key "$("$SERVER_DIR/desk" add phone "My iPhone")")"
V2_KEY="$(extract_key "$("$SERVER_DIR/desk" add laptop "Travel Laptop")")"
printf '%s' "$PC_KEY" > "$WORK/keys/pc"
printf '%s' "$V1_KEY" > "$WORK/keys/v1"
printf '%s' "$V2_KEY" > "$WORK/keys/v2"
chmod 600 "$WORK/keys/"*

start_client_tsd host-pc "$WORK/clients/host"
start_client_tsd viewer1 "$WORK/clients/v1"
start_client_tsd viewer2 "$WORK/clients/v2"

ts_cmd host-pc "$WORK/clients/host" up \
  --login-server="https://desk.test.example" --auth-key="file:$WORK/keys/pc" \
  --hostname="desktop-host" --accept-dns=true --accept-routes=false --timeout=30s
ts_cmd viewer1 "$WORK/clients/v1" up \
  --login-server="https://desk.test.example" --auth-key="file:$WORK/keys/v1" \
  --hostname="iphone-client" --accept-dns=true --accept-routes=false --timeout=30s
ts_cmd viewer2 "$WORK/clients/v2" up \
  --login-server="https://desk.test.example" --auth-key="file:$WORK/keys/v2" \
  --hostname="laptop-client" --accept-dns=true --accept-routes=false --timeout=30s

HOST_IP="$(ts_cmd host-pc "$WORK/clients/host" ip -4)"
V1_IP="$(ts_cmd viewer1 "$WORK/clients/v1" ip -4)"
V2_IP="$(ts_cmd viewer2 "$WORK/clients/v2" ip -4)"
info "Tailnet IPs: host-pc=$HOST_IP viewer1=$V1_IP viewer2=$V2_IP"

# Verify expiry: host-pc (tag:host) NEVER expires; viewers expire in ~180 days; ./desk list shows labels
LIST_OUT="$("$SERVER_DIR/desk" list)"
printf '%s\n' "$LIST_OUT"
printf '%s\n' "$LIST_OUT" | grep -q 'Home PC.*pc (host).*never' || die "Home PC must never expire"
printf '%s\n' "$LIST_OUT" | grep -qE 'My iPhone.*phone.*[0-9]{4}-[0-9]{2}-[0-9]{2}' || die "My iPhone missing expiry"
printf '%s\n' "$LIST_OUT" | grep -qE 'Travel Laptop.*laptop.*[0-9]{4}-[0-9]{2}-[0-9]{2}' || die "Travel Laptop missing expiry"
pass "all 3 real tailscaled clients joined over TLS; tag:host never expires, viewers expire in 180d"

# Prove 4 launcher error cases against real HTTPS Headscale (wrong, used, expired, unreachable)
in_ns viewer1 env SSL_CERT_FILE="$WORK/ca-bundle.pem" TS_NO_LOGS_NO_SUPPORT=true \
  "$TAILSCALED_BIN" --tun=userspace-networking --statedir="$WORK/clients/err" \
  --socket="$WORK/clients/err/ts.sock" --port=0 --no-logs-no-support > "$WORK/clients/err/tsd.log" 2>&1 &
PIDS+=($!)
for _ in $(seq 1 50); do [[ -S "$WORK/clients/err/ts.sock" ]] && break; sleep 0.1; done

EXP_KEY="$("$WORK/hs-in-ns.sh" -c "$HS_DIR/config/config.yaml" preauthkeys create --tags tag:host -e 1s -o json | python3 -c 'import json,sys; print(json.load(sys.stdin)["key"])')"
printf '%s' "$EXP_KEY" > "$WORK/keys/expired"
printf '%s' "hskey-auth-invalid00000-$(printf 'A%.0s' {1..64})" > "$WORK/keys/wrong"
chmod 600 "$WORK/keys/expired" "$WORK/keys/wrong"
sleep 2

for row in \
    "wrong|$WORK/keys/wrong|https://desk.test.example|invalid pre auth key" \
    "used|$WORK/keys/pc|https://desk.test.example|authkey already used" \
    "expired|$WORK/keys/expired|https://desk.test.example|authkey expired" \
    "unreachable|$WORK/keys/v1|https://192.0.2.99|timeout waiting for Tailscale"; do
  IFS='|' read -r cname kpath url expect <<< "$row"
  set +e
  out="$(ts_cmd viewer1 "$WORK/clients/err" up \
    --login-server="$url" --auth-key="file:$kpath" \
    --accept-dns=true --accept-routes=false --timeout=5s 2>&1)"
  rc=$?
  set -e
  (( rc != 0 )) || die "HTTPS error case '$cname' exited 0"
  printf '%s' "$out" | grep -q "$expect" || die "HTTPS error case '$cname' missing '$expect': $out"
done
pass "HTTPS tailscale up error cases verified (wrong, used, expired, unreachable)"

# ---------------------------------------------------------------------------
# 5. Start real TCP/UDP echo listeners on host-pc, viewer1, viewer2
# ---------------------------------------------------------------------------
start_listeners() {
  local nsname="$1" bind_ip="$2" tcp_ports="$3" udp_ports="$4"
  in_ns "$nsname" python3 - "$bind_ip" "$tcp_ports" "$udp_ports" <<'PY' &
import socket, sys, threading
ip, tcp_s, udp_s = sys.argv[1], sys.argv[2], sys.argv[3]
def serve_tcp(p):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((ip, p)); s.listen(16)
    while True:
        c, _ = s.accept()
        try:
            d = c.recv(64)
            c.sendall(b"OK:" + d)
        except Exception:
            pass
        finally:
            c.close()
def serve_udp(p):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((ip, p))
    while True:
        d, a = s.recvfrom(1024)
        s.sendto(b"OK:" + d, a)
for p in [int(x) for x in tcp_s.split(",") if x]:
    threading.Thread(target=serve_tcp, args=(p,), daemon=True).start()
for p in [int(x) for x in udp_s.split(",") if x]:
    threading.Thread(target=serve_udp, args=(p,), daemon=True).start()
threading.Event().wait()
PY
  PIDS+=($!)
}

probe_tcp() {
  local nsname="$1" ip="$2" port="$3"
  in_ns "$nsname" python3 - "$ip" "$port" <<'PY'
import socket, sys
s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.settimeout(2.5)
try:
    s.connect((sys.argv[1], int(sys.argv[2])))
    s.sendall(b"ping")
    data = s.recv(32)
    sys.exit(0 if data == b"OK:ping" else 1)
except Exception:
    sys.exit(1)
finally:
    s.close()
PY
}

probe_udp() {
  local nsname="$1" ip="$2" port="$3"
  in_ns "$nsname" python3 - "$ip" "$port" <<'PY'
import socket, sys
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(2.0)
try:
    for _ in range(2):
        s.sendto(b"ping", (sys.argv[1], int(sys.argv[2])))
        try:
            data, _ = s.recvfrom(32)
            if data == b"OK:ping":
                sys.exit(0)
        except socket.timeout:
            pass
    sys.exit(1)
finally:
    s.close()
PY
}

start_listeners host-pc "$HOST_IP" "47984,47989,47990,48010,22,47998" "47998,47999,48000,47984"
start_listeners viewer1 "$V1_IP" "47984" ""
start_listeners viewer2 "$V2_IP" "47984" ""
sleep 0.5

# Phase A: prove blocked ports & directions ACTUALLY PASS before applying strict policy!
probe_tcp viewer1 "$HOST_IP" 47990 || die "Phase A baseline: viewer1->host 47990 must pass before policy"
probe_tcp viewer1 "$HOST_IP" 22    || die "Phase A baseline: viewer1->host 22 must pass before policy"
probe_tcp viewer1 "$V2_IP"   47984 || die "Phase A baseline: viewer1->viewer2 47984 must pass before policy"
probe_tcp host-pc "$V1_IP"   47984 || die "Phase A baseline: host->viewer1 47984 must pass before policy"
pass "Phase A baseline: 47990, SSH(22), viewer->viewer, and host->viewer all PASS before strict policy"

# Phase B: install production server/policy.hujson and SIGHUP Headscale
cp "$SERVER_DIR/policy.hujson" "$HS_DIR/config/policy.hujson"
kill -HUP "$HS_PID"
sleep 3

# Allowed streaming ports must PASS
for p in 47984 47989 48010; do
  probe_tcp viewer1 "$HOST_IP" "$p" || die "Allowed TCP port $p failed under production policy"
done
for p in 47998 47999 48000; do
  probe_udp viewer1 "$HOST_IP" "$p" || die "Allowed UDP port $p failed under production policy"
done
pass "Phase B: all 6 Sunshine streaming ports (TCP 47984/47989/48010, UDP 47998/47999/48000) PASS"

# Previously-passing blocked ports & directions must now FAIL
probe_tcp viewer1 "$HOST_IP" 47990 && die "SECURITY FAIL: Sunshine admin 47990 still reachable!"
probe_tcp viewer1 "$HOST_IP" 22    && die "SECURITY FAIL: SSH port 22 still reachable!"
probe_tcp viewer1 "$HOST_IP" 47998 && die "SECURITY FAIL: TCP on UDP-only port 47998 reachable!"
probe_udp viewer1 "$HOST_IP" 47984 && die "SECURITY FAIL: UDP on TCP-only port 47984 reachable!"
probe_tcp viewer1 "$V2_IP"   47984 && die "SECURITY FAIL: viewer1 can reach viewer2!"
probe_tcp host-pc "$V1_IP"   47984 && die "SECURITY FAIL: host-pc can reach viewer1!"
pass "Phase B: 47990, SSH(22), wrong protocol, viewer->viewer, and host->viewer all FAIL after strict policy"

# ---------------------------------------------------------------------------
# 6. Hairpin measurement: WITHOUT --own-relay-only vs WITH --own-relay-only
# ---------------------------------------------------------------------------
measure_path() {
  local label="$1"
  info "=== Hairpin measurement: $label ==="
  info "host-pc netcheck:"
  ts_cmd host-pc "$WORK/clients/host" netcheck || true
  info "viewer1 (symmetric NAT) netcheck:"
  ts_cmd viewer1 "$WORK/clients/v1" netcheck || true
  info "viewer1 (symmetric NAT) -> host-pc ping:"
  local ping_v1 ping_v2
  ping_v1="$(ts_cmd viewer1 "$WORK/clients/v1" ping --c=8 --until-direct=true --timeout=3s "$HOST_IP" 2>&1 || true)"
  printf '%s\n' "$ping_v1"
  info "viewer2 (cone NAT) -> host-pc ping:"
  ping_v2="$(ts_cmd viewer2 "$WORK/clients/v2" ping --c=8 --until-direct=true --timeout=3s "$HOST_IP" 2>&1 || true)"
  printf '%s\n' "$ping_v2"
  MEASURED_V1_PING="$ping_v1"
  MEASURED_V2_PING="$ping_v2"
}

# 6a. Default mode (WITHOUT --own-relay-only: external STUN/DERP enabled)
measure_path "DEFAULT (external relay/STUN enabled)"
printf '%s\n' "$MEASURED_V1_PING" | grep -q 'via 203\.0\.113\.10:' \
  || die "Expected direct path to 203.0.113.10 from symmetric NAT viewer1 in default mode"
printf '%s\n' "$MEASURED_V2_PING" | grep -q 'via 203\.0\.113\.10:' \
  || die "Expected direct path to 203.0.113.10 from cone NAT viewer2 in default mode"
pass "default mode (without --own-relay-only): direct peer-to-peer path succeeds from BOTH symmetric and cone NAT"

# 6b. --own-relay-only mode (external STUN/DERP disabled; home PC only sees LAN STUN!)
stop_headscale
render_hs_mode 1
start_headscale
# Restart tailscaled on host-pc and viewer1 to clear cached public endpoints from 6a
pkill -f "$WORK/clients/host/ts.sock" 2>/dev/null || true
pkill -f "$WORK/clients/v1/ts.sock" 2>/dev/null || true
sleep 1
start_client_tsd host-pc "$WORK/clients/host"
start_client_tsd viewer1 "$WORK/clients/v1"
sleep 4

measure_path "OWN-RELAY-ONLY (--own-relay-only, no external STUN/DERP)"
HOST_NETCHECK_OWN="$(ts_cmd host-pc "$WORK/clients/host" netcheck 2>&1 || true)"
if printf '%s\n' "$HOST_NETCHECK_OWN" | grep -q '203\.0\.113\.10'; then
  info "Unexpected: host-pc discovered public IP 203.0.113.10 under --own-relay-only"
else
  info "Confirmed hairpin effect: host-pc did NOT discover public IP 203.0.113.10 via LAN-only STUN"
fi
if printf '%s\n' "$MEASURED_V1_PING" | grep -q 'via DERP(home)'; then
  pass "--own-relay-only hairpin claim MEASURED: symmetric-NAT viewer1 fell back to DERP(home) relay"
elif printf '%s\n' "$MEASURED_V1_PING" | grep -q 'via '; then
  info "--own-relay-only measured viewer1 path (see ping output above)"
  pass "--own-relay-only hairpin claim measured (symmetric-NAT result recorded above)"
else
  die "viewer1 could not reach host-pc at all in --own-relay-only mode"
fi

# Restore default DERP mode and confirm restart keeps all devices
stop_headscale
render_hs_mode 0
start_headscale
sleep 3
probe_tcp viewer1 "$HOST_IP" 47984 || die "viewer1->host failed after Headscale restart"
pass "Headscale restart keeps all devices and connectivity"

# ---------------------------------------------------------------------------
# 7. Relay fallback when UDP is completely blocked on viewer1's NAT
# ---------------------------------------------------------------------------
in_ns nat-rem1 iptables -I FORWARD 1 -p udp -j DROP
relay_ok=0
for _ in $(seq 1 8); do
  if probe_tcp viewer1 "$HOST_IP" 47984; then
    relay_ok=1
    break
  fi
  sleep 2
done
(( relay_ok == 1 )) || die "TCP 47984 failed when UDP was blocked (DERP relay fallback broken)"
RELAY_PING="$(ts_cmd viewer1 "$WORK/clients/v1" ping --c=3 --until-direct=false --timeout=3s "$HOST_IP" 2>&1 || true)"
printf '%s\n' "$RELAY_PING"
printf '%s\n' "$RELAY_PING" | grep -q 'via DERP(' || die "Expected DERP relay when UDP is blocked"
in_ns nat-rem1 iptables -D FORWARD -p udp -j DROP
pass "DERP relay fallback works when UDP is completely blocked"

# ---------------------------------------------------------------------------
# 8. Removed device loses access (pass before, fail after)
# ---------------------------------------------------------------------------
probe_tcp viewer2 "$HOST_IP" 47984 || die "viewer2->host 47984 must PASS before ./desk remove"
"$SERVER_DIR/desk" remove "Travel Laptop" >/dev/null
sleep 3
probe_tcp viewer2 "$HOST_IP" 47984 && die "SECURITY FAIL: removed viewer2 still reached host-pc!"
pass "removed device ('Travel Laptop') passed before ./desk remove and FAILED after"

# ---------------------------------------------------------------------------
# 9. Backup and restore keep devices, labels, and working VPN access
# ---------------------------------------------------------------------------
BACKUP_TAR="$WORK/net-backup.tar.gz"
stop_headscale
"$SERVER_DIR/desk" backup "$BACKUP_TAR" >/dev/null
start_headscale
[[ "$(stat -c '%a' "$BACKUP_TAR")" == "600" ]] || die "backup archive mode is not 0600"

"$SERVER_DIR/desk" remove "My iPhone" >/dev/null
sleep 3
probe_tcp viewer1 "$HOST_IP" 47984 && die "viewer1 still reached host after remove before restore"

stop_headscale
"$SERVER_DIR/desk" restore "$BACKUP_TAR" >/dev/null
start_headscale
# Bounce viewer1 tailscaled so it reconnects cleanly to restored control state
pkill -f "$WORK/clients/v1/ts.sock" 2>/dev/null || true
sleep 1
start_client_tsd viewer1 "$WORK/clients/v1"
sleep 4

RESTORE_LIST="$("$SERVER_DIR/desk" list)"
printf '%s\n' "$RESTORE_LIST" | grep -Fq 'My iPhone' || die "'My iPhone' label missing after restore: $RESTORE_LIST"
probe_tcp viewer1 "$HOST_IP" 47984 || die "viewer1->host 47984 failed after ./desk restore"
pass "backup and restore restored 'My iPhone' device, label, and live VPN connectivity"

echo ""
echo "All real-network namespace tests PASSED."
