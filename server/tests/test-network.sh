#!/usr/bin/env bash
# End-to-end Linux network-namespace test for the SecondDesk home server.
# Requires root (run in GitHub Actions ubuntu-latest).
#
# Topology:
#   ns:inet      Simulated internet routing between WAN subnets + services:
#                Pebble ACME (192.0.2.10), UDP+TCP DNS (192.0.2.10:53),
#                and two public STUN-only servers (192.0.2.51:3478, 192.0.2.52:19302).
#   ns:nat-home  Home router (WAN 203.0.113.10, LAN 192.168.10.1/24).
#                Cone NAT (iptables MASQUERADE) + DNAT TCP 443 ONLY -> hs-srv.
#                No hairpin NAT. Optional NAT-PMP (RFC 6886) responder on 192.168.10.1:5351.
#   ns:hs-srv    Headscale v0.29.9 + embedded DERP relay (192.168.10.2, TCP 443 only).
#   ns:host-pc   Home PC behind nat-home (192.168.10.10), tailscaled (tag:host).
#                Split DNS: desk.test.example -> 192.168.10.2 (no hairpin).
#   ns:nat-rem1  Remote router 1 (WAN 198.51.100.20, LAN 192.168.20.1/24),
#                SYMMETRIC NAT (MASQUERADE --random-fully).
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
  local p n pf
  set +e
  for p in "${PIDS[@]:-}"; do
    kill "$p" 2>/dev/null || true
  done
  for pf in "$WORK"/clients/*/tsd.pid "$WORK/natpmp.pid"; do
    if [[ -f "$pf" ]]; then
      kill "$(cat "$pf")" 2>/dev/null || true
    fi
  done
  sleep 1
  # Whatever ignores the polite request must not keep the job running.
  for n in "${NS_LIST[@]}"; do
    ip netns pids "$(ns "$n")" 2>/dev/null | xargs -r kill -9 2>/dev/null || true
  done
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

# Home LAN uses split-DNS (192.168.10.2) to model a router without hairpin NAT;
# all external namespaces resolve desk.test.example -> 203.0.113.10.
for n in inet nat-home nat-rem1 viewer1 nat-rem2 viewer2; do
  cat > "/etc/netns/$(ns "$n")/hosts" <<'EOF'
127.0.0.1 localhost
203.0.113.10 desk.test.example
192.0.2.51 stun1.test.example
192.0.2.52 stun2.test.example
EOF
done
for n in hs-srv host-pc; do
  cat > "/etc/netns/$(ns "$n")/hosts" <<'EOF'
127.0.0.1 localhost
192.168.10.2 desk.test.example
192.0.2.51 stun1.test.example
192.0.2.52 stun2.test.example
EOF
done

add_link() {
  local ns1="$1" if1="$2" ns2="$3" if2="$4"
  ip link add "$if1" netns "$(ns "$ns1")" type veth peer name "$if2" netns "$(ns "$ns2")"
  in_ns "$ns1" ip link set "$if1" up
  in_ns "$ns2" ip link set "$if2" up
}

# ns:inet routes between the three WAN subnets + services (192.0.2.0/24).
in_ns inet sysctl -qw net.ipv4.ip_forward=1
in_ns inet ip addr add 192.0.2.10/24 dev lo
in_ns inet ip addr add 192.0.2.51/24 dev lo
in_ns inet ip addr add 192.0.2.52/24 dev lo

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

# Home NAT: MASQUERADE outbound + DNAT TCP 443 ONLY -> 192.168.10.2 (no UDP 3478).
# Dedicated NATPMP chains allow clean toggling of NAT-PMP port mappings later.
in_ns nat-home iptables -t nat -N NATPMP_PREROUTING
in_ns nat-home iptables -N NATPMP_FORWARD
in_ns nat-home iptables -t nat -A POSTROUTING -o wan -j MASQUERADE
in_ns nat-home iptables -t nat -A PREROUTING -i wan -p tcp --dport 443 -j DNAT --to-destination 192.168.10.2:443
in_ns nat-home iptables -t nat -A PREROUTING -i wan -j NATPMP_PREROUTING
in_ns nat-home iptables -P FORWARD DROP
in_ns nat-home iptables -A FORWARD -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
in_ns nat-home iptables -A FORWARD -i br-lan -o wan -j ACCEPT
in_ns nat-home iptables -A FORWARD -i br-lan -o br-lan -j ACCEPT
in_ns nat-home iptables -A FORWARD -i wan -d 192.168.10.2 -p tcp --dport 443 -j ACCEPT
in_ns nat-home iptables -A FORWARD -i wan -j NATPMP_FORWARD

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

# Routers drop packets that nobody asked for. This matters for more than safety:
# if Linux delivers such a packet to the router itself, its connection table keeps
# the entry, and the PC's own packet to the same peer then gets another source
# port. Direct connections would fail here although they work at home.
for n in nat-home nat-rem1 nat-rem2; do
  in_ns "$n" iptables -A INPUT -i wan -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT
  in_ns "$n" iptables -A INPUT -i wan -j DROP
done

pass "network namespaces, home NAT (TCP 443 only, no hairpin), symmetric remote NAT 1, and cone remote NAT 2 ready"

# ---------------------------------------------------------------------------
# 2. Start DNS, Pebble ACME (TLS-ALPN-01 on :443), and two public STUN servers
# ---------------------------------------------------------------------------
mkdir -p "$WORK"/{pebble,stun,hs/config,hs/data/cache,hs/run,clients/host,clients/v1,clients/v2,clients/err,keys}

# UDP+TCP DNS in ns:inet answering desk.test.example and the two public STUN names
in_ns inet python3 - <<'PY' > "$WORK/dns.log" 2>&1 &
import socket, struct, threading
RECORDS = {
    "desk.test.example": "203.0.113.10",
    "stun1.test.example": "192.0.2.51",
    "stun2.test.example": "192.0.2.52",
}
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

# Two minimal RFC 5389 STUN-only UDP servers on two distinct public IPs in ns:inet
cat > "$WORK/stun/stun.py" <<'PY'
#!/usr/bin/env python3
"""Minimal RFC 5389 STUN Binding responder (XOR-MAPPED-ADDRESS + FINGERPRINT)."""
import socket, struct, sys, zlib

MAGIC = 0x2112A442
bind_ip, bind_port = sys.argv[1], int(sys.argv[2])
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind((bind_ip, bind_port))
print(f"STUN listening on {bind_ip}:{bind_port}", flush=True)

while True:
    data, addr = sock.recvfrom(2048)
    if len(data) < 20:
        continue
    mtype, _mlen, magic = struct.unpack("!HHI", data[:8])
    if mtype != 0x0001 or magic != MAGIC:
        continue
    txid = data[8:20]
    ip_int = struct.unpack("!I", socket.inet_aton(addr[0]))[0]
    xport = addr[1] ^ (MAGIC >> 16)
    xip = ip_int ^ MAGIC
    attr_xma = struct.pack("!HHBBHI", 0x0020, 8, 0, 1, xport, xip)
    hdr = struct.pack("!HHI12s", 0x0101, len(attr_xma) + 8, MAGIC, txid)
    fp = (zlib.crc32(hdr + attr_xma) & 0xFFFFFFFF) ^ 0x5354554E
    resp = hdr + attr_xma + struct.pack("!HHI", 0x8028, 4, fp)
    sock.sendto(resp, addr)
PY

in_ns inet python3 "$WORK/stun/stun.py" 192.0.2.51 3478 > "$WORK/stun/stun1.log" 2>&1 &
PIDS+=($!)
in_ns inet python3 "$WORK/stun/stun.py" 192.0.2.52 19302 > "$WORK/stun/stun2.log" 2>&1 &
PIDS+=($!)

wait_stun() {
  local ip="$1" port="$2" logf="$3" ok=0
  for _ in $(seq 1 30); do
    if in_ns inet python3 - "$ip" "$port" <<'PY' 2>/dev/null
import os, socket, struct, sys
ip, port = sys.argv[1], int(sys.argv[2])
tx = os.urandom(12)
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(0.5)
s.sendto(struct.pack("!HHI12s", 0x0001, 0, 0x2112A442, tx), (ip, port))
r, _ = s.recvfrom(512)
s.close()
assert len(r) >= 20 and struct.unpack("!HHI", r[:8])[:1] == (0x0101,) and r[8:20] == tx
PY
    then
      ok=1
      break
    fi
    sleep 0.1
  done
  if (( ok == 0 )); then
    cat "$logf" >&2 || true
    die "STUN server ${ip}:${port} did not answer within timeout"
  fi
}

wait_stun 192.0.2.51 3478  "$WORK/stun/stun1.log"
wait_stun 192.0.2.52 19302 "$WORK/stun/stun2.log"

# Pebble HTTPS cert + config (tlsPort=443 so TLS-ALPN-01 validates real port 443 through nat-home)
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

pebble_ok=0
for _ in $(seq 1 50); do
  if in_ns inet curl -fsS --cacert "$WORK/pebble/cert.pem" "https://192.0.2.10:15000/roots/0" \
      -o "$WORK/pebble/root.pem" 2>/dev/null; then
    pebble_ok=1
    break
  fi
  sleep 0.2
done
if (( pebble_ok == 0 )) || [[ ! -s "$WORK/pebble/root.pem" ]]; then
  cat "$WORK/pebble/pebble.log" >&2 || true
  die "Pebble failed to start within timeout"
fi

cat "$WORK/pebble/cert.pem" "$WORK/pebble/root.pem" > "$WORK/ca-bundle.pem"
pass "Pebble ACME (TLS-ALPN-01 on :443) and two simulated public STUN servers (192.0.2.51:3478, 192.0.2.52:19302) healthy"

# ---------------------------------------------------------------------------
# 3. Render Headscale config + derp.yaml via setup.sh and start Headscale
# ---------------------------------------------------------------------------
HS_DIR="$WORK/hs"
cp "$SERVER_DIR/compose.yaml" "$HS_DIR/compose.yaml"

SECONDDESK_SERVER_DIR="$HS_DIR" "$SERVER_DIR/setup.sh" \
  --domain "desk.test.example" \
  --email "ci@example.com" \
  --acme-url "https://192.0.2.10:14000/dir" \
  --no-start --skip-network-checks >/dev/null

sed -i \
  -e "s|listen_addr: 0.0.0.0:8443|listen_addr: 0.0.0.0:443|" \
  -e "s|/var/lib/headscale|${HS_DIR}/data|g" \
  -e "s|/etc/headscale|${HS_DIR}/config|g" \
  -e "s|/var/run/headscale|${HS_DIR}/run|g" \
  "$HS_DIR/config/config.yaml"

# Point the two STUN-only entries in derp.yaml at our simulated STUN servers in ns:inet.
sed -i \
  -e "s|stun.cloudflare.com|stun1.test.example|g" \
  -e "s|stun.l.google.com|stun2.test.example|g" \
  "$HS_DIR/config/derp.yaml"

HS_PID=""
start_headscale() {
  rm -f "$HS_DIR/run/headscale.sock"
  in_ns hs-srv env SSL_CERT_FILE="$WORK/ca-bundle.pem" \
    "$HEADSCALE_BIN" -c "$HS_DIR/config/config.yaml" serve >> "$HS_DIR/headscale.log" 2>&1 &
  HS_PID=$!
  PIDS+=("$HS_PID")
  for _ in $(seq 1 60); do
    if [[ -S "$HS_DIR/run/headscale.sock" ]] && in_ns hs-srv "$HEADSCALE_BIN" -c "$HS_DIR/config/config.yaml" health >/dev/null 2>&1; then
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
cat > "$HS_DIR/config/policy.hujson" <<'EOF'
{
  "tagOwners": { "tag:host": ["admin@"] },
  "grants": [{ "src": ["*"], "dst": ["*"], "ip": ["*"] }]
}
EOF
start_headscale

HEALTH_JSON="$(in_ns viewer1 curl -fsS --cacert "$WORK/ca-bundle.pem" "https://desk.test.example/health")"
printf '%s\n' "$HEALTH_JSON" | grep -Fq '"pass"' \
  || { cat "$HS_DIR/headscale.log" >&2 || true; die "TLS-ALPN-01 HTTPS health check through nat-home failed: $HEALTH_JSON"; }
pass "Headscale obtained a real Pebble TLS-ALPN-01 certificate on TCP 443 (port 80 and UDP 3478 unused)"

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
  rm -f "$dir/ts.sock"
  in_ns "$nsname" env SSL_CERT_FILE="$WORK/ca-bundle.pem" TS_NO_LOGS_NO_SUPPORT=true \
    "$TAILSCALED_BIN" --statedir="$dir" --socket="$dir/ts.sock" --tun=tailscale0 --no-logs-no-support \
    --verbose=2 >> "$dir/tsd.log" 2>&1 &
  echo $! > "$dir/tsd.pid"
  for _ in $(seq 1 60); do
    if [[ -S "$dir/ts.sock" ]]; then
      return 0
    fi
    sleep 0.1
  done
  cat "$dir/tsd.log" >&2 || true
  die "tailscaled failed to start in $nsname"
}

stop_client_tsd() {
  local dir="$1" pid
  if [[ -f "$dir/tsd.pid" ]]; then
    pid="$(cat "$dir/tsd.pid")"
    kill "$pid" 2>/dev/null || true
    for _ in $(seq 1 50); do
      kill -0 "$pid" 2>/dev/null || break
      sleep 0.1
    done
    kill -9 "$pid" 2>/dev/null || true
    rm -f "$dir/tsd.pid" "$dir/ts.sock"
  fi
}

ts_cmd() {
  local nsname="$1" dir="$2"; shift 2
  in_ns "$nsname" timeout --kill-after=5 90 "$TAILSCALE_BIN" --socket="$dir/ts.sock" "$@"
}

wait_client_running() {
  local nsname="$1" dir="$2" st=""
  for _ in $(seq 1 50); do
    st="$(ts_cmd "$nsname" "$dir" status --json 2>/dev/null | python3 -c 'import json,sys; print(json.load(sys.stdin).get("BackendState",""))' 2>/dev/null || true)"
    if [[ "$st" == "Running" ]]; then
      return 0
    fi
    sleep 0.2
  done
  cat "$dir/tsd.log" >&2 || true
  die "tailscaled in $nsname did not reach Running state (last state: '$st')"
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

LIST_OUT="$("$SERVER_DIR/desk" list)"
printf '%s\n' "$LIST_OUT"
printf '%s\n' "$LIST_OUT" | grep -q 'Home PC.*pc (host).*never' || die "Home PC must never expire"
printf '%s\n' "$LIST_OUT" | grep -qE 'My iPhone.*phone.*[0-9]{4}-[0-9]{2}-[0-9]{2}' || die "My iPhone missing expiry"
printf '%s\n' "$LIST_OUT" | grep -qE 'Travel Laptop.*laptop.*[0-9]{4}-[0-9]{2}-[0-9]{2}' || die "Travel Laptop missing expiry"
pass "all 3 real tailscaled clients joined over TLS; tag:host never expires, viewers expire in 180d"

# Prove 4 launcher error cases against real HTTPS Headscale
in_ns viewer1 env SSL_CERT_FILE="$WORK/ca-bundle.pem" TS_NO_LOGS_NO_SUPPORT=true \
  "$TAILSCALED_BIN" --tun=userspace-networking --statedir="$WORK/clients/err" \
  --socket="$WORK/clients/err/ts.sock" --port=0 --no-logs-no-support > "$WORK/clients/err/tsd.log" 2>&1 &
PIDS+=($!)
err_tsd_ok=0
for _ in $(seq 1 50); do
  if [[ -S "$WORK/clients/err/ts.sock" ]]; then
    err_tsd_ok=1
    break
  fi
  sleep 0.1
done
(( err_tsd_ok == 1 )) || { cat "$WORK/clients/err/tsd.log" >&2 || true; die "err tailscaled failed to start"; }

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
  # tailscaled sometimes reports the error of the attempt before. Ask again then.
  for _ in 1 2 3; do
    set +e
    out="$(ts_cmd viewer1 "$WORK/clients/err" up \
      --login-server="$url" --auth-key="file:$kpath" \
      --accept-dns=true --accept-routes=false --timeout=5s 2>&1)"
    rc=$?
    set -e
    (( rc != 0 )) || die "HTTPS error case '$cname' exited 0"
    printf '%s' "$out" | grep -q "$expect" && break
    sleep 2
  done
  printf '%s' "$out" | grep -q "$expect" || die "HTTPS error case '$cname' missing '$expect': $out"
done
pass "HTTPS tailscale up error cases verified (wrong, used, expired, unreachable)"

# ---------------------------------------------------------------------------
# 5. Real TCP/UDP listeners + pass-before-fail ACL policy proof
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

probe_tcp viewer1 "$HOST_IP" 47990 || die "Phase A baseline: viewer1->host 47990 must pass before policy"
probe_tcp viewer1 "$HOST_IP" 22    || die "Phase A baseline: viewer1->host 22 must pass before policy"
probe_tcp viewer1 "$V2_IP"   47984 || die "Phase A baseline: viewer1->viewer2 47984 must pass before policy"
probe_tcp host-pc "$V1_IP"   47984 || die "Phase A baseline: host->viewer1 47984 must pass before policy"
pass "Phase A baseline: 47990, SSH(22), viewer->viewer, and host->viewer all PASS before strict policy"

cp "$SERVER_DIR/policy.hujson" "$HS_DIR/config/policy.hujson"
kill -HUP "$HS_PID"
sleep 3

for p in 47984 47989 48010; do
  probe_tcp viewer1 "$HOST_IP" "$p" || die "Allowed TCP port $p failed under production policy"
done
for p in 47998 47999 48000; do
  probe_udp viewer1 "$HOST_IP" "$p" || die "Allowed UDP port $p failed under production policy"
done
pass "Phase B: all 6 Sunshine streaming ports (TCP 47984/47989/48010, UDP 47998/47999/48000) PASS"

probe_tcp viewer1 "$HOST_IP" 47990 && die "SECURITY FAIL: Sunshine admin 47990 still reachable!"
probe_tcp viewer1 "$HOST_IP" 22    && die "SECURITY FAIL: SSH port 22 still reachable!"
probe_tcp viewer1 "$HOST_IP" 47998 && die "SECURITY FAIL: TCP on UDP-only port 47998 reachable!"
probe_udp viewer1 "$HOST_IP" 47984 && die "SECURITY FAIL: UDP on TCP-only port 47984 reachable!"
probe_tcp viewer1 "$V2_IP"   47984 && die "SECURITY FAIL: viewer1 can reach viewer2!"
probe_tcp host-pc "$V1_IP"   47984 && die "SECURITY FAIL: host-pc can reach viewer1!"
pass "Phase B: 47990, SSH(22), wrong protocol, viewer->viewer, and host->viewer all FAIL after strict policy"

# ---------------------------------------------------------------------------
# 6. Connectivity matrix: {cone viewer2, symmetric viewer1} x {none, nat-pmp}
# ---------------------------------------------------------------------------
cat > "$WORK/natpmp.py" <<'PY'
#!/usr/bin/env python3
"""Minimal RFC 6886 NAT-PMP responder for ns:nat-home (192.168.10.1:5351/udp)."""
import socket, struct, subprocess, sys, time

LISTEN_IP = sys.argv[1]
WAN_IP = sys.argv[2]
START = time.monotonic()
MAPPINGS = {}  # (client_ip, int_port) -> ext_port


def ipt(*args):
    return subprocess.run(["iptables", *args], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def ensure_rule(client_ip, int_port, ext_port):
    dnat = ["-t", "nat", "-C", "NATPMP_PREROUTING", "-p", "udp", "--dport", str(ext_port),
            "-j", "DNAT", "--to-destination", f"{client_ip}:{int_port}"]
    if ipt(*dnat).returncode != 0:
        ipt("-t", "nat", "-A", "NATPMP_PREROUTING", "-p", "udp", "--dport", str(ext_port),
            "-j", "DNAT", "--to-destination", f"{client_ip}:{int_port}")
    fwd = ["-C", "NATPMP_FORWARD", "-d", client_ip, "-p", "udp", "--dport", str(int_port), "-j", "ACCEPT"]
    if ipt(*fwd).returncode != 0:
        ipt("-A", "NATPMP_FORWARD", "-d", client_ip, "-p", "udp", "--dport", str(int_port), "-j", "ACCEPT")


def del_rule(client_ip, int_port, ext_port):
    ipt("-t", "nat", "-D", "NATPMP_PREROUTING", "-p", "udp", "--dport", str(ext_port),
        "-j", "DNAT", "--to-destination", f"{client_ip}:{int_port}")
    ipt("-D", "NATPMP_FORWARD", "-d", client_ip, "-p", "udp", "--dport", str(int_port), "-j", "ACCEPT")


sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind((LISTEN_IP, 5351))
print(f"NAT-PMP listening on {LISTEN_IP}:5351 advertising WAN {WAN_IP}", flush=True)

while True:
    data, addr = sock.recvfrom(512)
    if len(data) < 2:
        continue
    ver, op = data[0], data[1]
    uptime = int(time.monotonic() - START)
    if ver != 0:
        sock.sendto(struct.pack("!BBHI", 0, (op | 128) & 0xFF, 1, uptime), addr)
        continue
    if op == 0:
        resp = struct.pack("!BBHI4s", 0, 128, 0, uptime, socket.inet_aton(WAN_IP))
        sock.sendto(resp, addr)
    elif op == 1 and len(data) >= 12:
        _, _, _, int_port, req_ext, lifetime = struct.unpack("!BBHHHI", data[:12])
        client_ip = addr[0]
        key = (client_ip, int_port)
        if lifetime == 0:
            old = MAPPINGS.pop(key, None)
            if old:
                del_rule(client_ip, int_port, old)
            resp = struct.pack("!BBHIHHI", 0, 129, 0, uptime, int_port, 0, 0)
            sock.sendto(resp, addr)
        else:
            ext_port = req_ext if req_ext > 0 else int_port
            if ext_port == 443:
                ext_port = 41642
            old = MAPPINGS.get(key)
            if old and old != ext_port:
                del_rule(client_ip, int_port, old)
            ensure_rule(client_ip, int_port, ext_port)
            MAPPINGS[key] = ext_port
            print(f"NAT-PMP mapped UDP {WAN_IP}:{ext_port} -> {client_ip}:{int_port} ({lifetime}s)", flush=True)
            resp = struct.pack("!BBHIHHI", 0, 129, 0, uptime, int_port, ext_port, lifetime)
            sock.sendto(resp, addr)
    else:
        sock.sendto(struct.pack("!BBHI", 0, (op | 128) & 0xFF, 5, uptime), addr)
PY
chmod +x "$WORK/natpmp.py"

start_natpmp() {
  in_ns nat-home python3 "$WORK/natpmp.py" 192.168.10.1 203.0.113.10 > "$WORK/natpmp.log" 2>&1 &
  echo $! > "$WORK/natpmp.pid"
  local ok=0
  for _ in $(seq 1 30); do
    if grep -q 'NAT-PMP listening' "$WORK/natpmp.log" 2>/dev/null; then
      ok=1
      break
    fi
    sleep 0.1
  done
  (( ok == 1 )) || { cat "$WORK/natpmp.log" >&2 || true; die "NAT-PMP responder failed to start"; }
}

stop_natpmp() {
  if [[ -f "$WORK/natpmp.pid" ]]; then
    kill "$(cat "$WORK/natpmp.pid")" 2>/dev/null || true
    rm -f "$WORK/natpmp.pid"
  fi
  in_ns nat-home iptables -t nat -F NATPMP_PREROUTING
  in_ns nat-home iptables -F NATPMP_FORWARD
}

bounce_all_clients() {
  stop_client_tsd "$WORK/clients/host"
  stop_client_tsd "$WORK/clients/v1"
  stop_client_tsd "$WORK/clients/v2"
  start_client_tsd host-pc "$WORK/clients/host"
  start_client_tsd viewer1 "$WORK/clients/v1"
  start_client_tsd viewer2 "$WORK/clients/v2"
  wait_client_running host-pc "$WORK/clients/host"
  wait_client_running viewer1 "$WORK/clients/v1"
  wait_client_running viewer2 "$WORK/clients/v2"
  sleep 2
}

# Shows why two devices do or do not find a direct path (called only on failure).
explain_path() {
  info "=== Evidence: $1 ==="
  local pair cname cdir peer n
  for pair in "host-pc:$WORK/clients/host:$V2_IP" "viewer2:$WORK/clients/v2:$HOST_IP"; do
    IFS=: read -r cname cdir peer <<< "$pair"
    info "$cname: what it knows about $peer"
    ts_cmd "$cname" "$cdir" status --json \
      | jq -c --arg ip "$peer" '{self: .Self.Addrs}, (.Peer[]? | select(.TailscaleIPs | index($ip)) | {Addrs, CurAddr, Relay, Active})' || true
    ts_cmd "$cname" "$cdir" debug peer-endpoint-changes "$peer" 2>&1 | tail -n 40 || true
    grep -E 'disco|endpoint|magicsock' "$cdir/tsd.log" | tail -n 25 || true
  done
  for n in nat-home nat-rem2; do
    info "$n: UDP connections"
    in_ns "$n" conntrack -L -p udp 2>/dev/null | grep -E 'src=(203|198|192\.168\.(10\.10|30\.10))' | head -n 20 || true
    in_ns "$n" iptables -nvL | grep -vE '^ +0 +0 ' || true
  done
}

# Asks both address services from one socket and prints "cone" when both see the same
# address and port, else "symmetric". netcheck cannot tell: with a single region it
# stops after the first answer.
nat_type() {
  in_ns "$1" python3 - <<'PY'
import os, socket, struct
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.settimeout(1)
seen = []
for server in (("192.0.2.51", 3478), ("192.0.2.52", 19302)):
    for _ in range(5):
        s.sendto(struct.pack("!HHI", 1, 0, 0x2112A442) + os.urandom(12), server)
        try:
            data = s.recv(1500)
        except socket.timeout:
            continue
        at = 20
        while at + 4 <= len(data):
            kind, size = struct.unpack("!HH", data[at:at + 4])
            if kind == 0x20:
                port, address = struct.unpack("!HI", data[at + 6:at + 12])
                seen.append((address ^ 0x2112A442, port ^ 0x2112))
                break
            at += 4 + size + (-size % 4)
        break
print("no answer" if len(seen) != 2 else "cone" if seen[0] == seen[1] else "symmetric")
PY
}

# Preconditions before measuring: the PC learns its public address, not the one on the
# home network, and the simulated routers are of the kind the table says.
for pair in "host-pc:$WORK/clients/host" "viewer1:$WORK/clients/v1" "viewer2:$WORK/clients/v2"; do
  cname="${pair%%:*}"
  cdir="${pair#*:}"
  nc_out="$(ts_cmd "$cname" "$cdir" netcheck 2>&1)"
  info "$cname initial netcheck:"
  printf '%s\n' "$nc_out"
  printf '%s\n' "$nc_out" | grep -Eq 'home:[[:space:]]+[0-9.]+' \
    || die "Precondition failed: $cname netcheck has no latency for region 'home'"
  if [[ "$cname" == "host-pc" ]]; then
    printf '%s\n' "$nc_out" | grep -Fq '203.0.113.10:' \
      || die "Precondition failed: host-pc netcheck did not report 203.0.113.10"
    ! printf '%s\n' "$nc_out" | grep -Fq 'MappingVariesByDestIP: true' \
      || die "Precondition failed: host-pc takes its ordinary router for a difficult one"
  fi
done
for want in host-pc:cone viewer1:symmetric viewer2:cone; do
  got="$(nat_type "${want%%:*}")"
  [[ "$got" == "${want#*:}" ]] || die "Precondition failed: ${want%%:*} is behind '$got', expected '${want#*:}'"
done
pass "the PC learns its public address; the phone network is symmetric, the other two are cone"

RESULTS_FILE="$WORK/matrix-results.tsv"
: > "$RESULTS_FILE"

measure_one() {
  local viewer_kind="$1" nsname="$2" cdir="$3" portmap_mode="$4"
  local ping_out direct_line relay_line began=$SECONDS

  # Traffic starts through the relay and moves to the direct path once both sides have
  # found each other, so give that half a minute and note how long it took.
  ping_out="$(ts_cmd "$nsname" "$cdir" ping --c=30 --until-direct=true --timeout=3s "$HOST_IP" 2>&1 || true)"
  info "[$viewer_kind | $portmap_mode] ping:"
  printf '%s\n' "$ping_out"

  # Every case must still carry real TCP 47984 traffic (direct or relayed).
  probe_tcp "$nsname" "$HOST_IP" 47984 \
    || die "TCP 47984 failed for ($viewer_kind, $portmap_mode)"

  direct_line="$(printf '%s\n' "$ping_out" | grep -E 'pong from .* via [0-9]+\.[0-9]+\.[0-9]+\.[0-9]+:[0-9]+' | tail -n 1 || true)"
  relay_line="$(printf '%s\n' "$ping_out" | grep -E 'pong from .* via DERP\(' | tail -n 1 || true)"

  if [[ -n "$direct_line" ]]; then
    LAST_PATH_KIND="direct"
    LAST_DETAIL="$(printf '%s' "$direct_line" | sed -n 's/.*\(via .*\)/\1/p') after $((SECONDS - began)) s"
  elif [[ -n "$relay_line" ]]; then
    LAST_PATH_KIND="relay"
    LAST_DETAIL="$(printf '%s' "$relay_line" | sed -n 's/.*\(via .*\)/\1/p')"
  else
    LAST_PATH_KIND="unknown"
    LAST_DETAIL="TCP passed but tailscale ping returned no pong"
  fi
}

# Row 1 (cone / none): prove direct in 5 of 5 consecutive client restarts (was the flaky case!)
cone_direct_count=0
cone_last_detail=""
for run in 1 2 3 4 5; do
  info "=== cone / none stability run ${run}/5 ==="
  bounce_all_clients
  measure_one "cone" viewer2 "$WORK/clients/v2" "none"
  if [[ "$LAST_PATH_KIND" == "direct" ]]; then
    cone_direct_count=$((cone_direct_count + 1))
    cone_last_detail+="${cone_last_detail:+; }${LAST_DETAIL##* after }"
  else
    explain_path "cone/none run ${run}/5 was ${LAST_PATH_KIND} instead of direct"
    die "Expected cone/none to be direct in 5/5 client restarts (failed on run ${run}/5: ${LAST_PATH_KIND})"
  fi
done
printf 'cone\tnone\tdirect\t5/5 direct, after: %s\n' "$cone_last_detail" >> "$RESULTS_FILE"
pass "cone / none connected directly in ${cone_direct_count}/5 consecutive client restarts"

# Row 2 (symmetric / none): measure and record honestly
measure_one "symmetric" viewer1 "$WORK/clients/v1" "none"
printf 'symmetric\tnone\t%s\t%s\n' "$LAST_PATH_KIND" "$LAST_DETAIL" >> "$RESULTS_FILE"

# Rows 3 & 4 (cone / nat-pmp and symmetric / nat-pmp)
start_natpmp
bounce_all_clients
host_nc="$(ts_cmd host-pc "$WORK/clients/host" netcheck 2>&1 || true)"
info "host-pc netcheck (nat-pmp):"
printf '%s\n' "$host_nc"
printf '%s\n' "$host_nc" | grep -Fq 'PortMapping: NAT-PMP' \
  || { cat "$WORK/natpmp.log" >&2 || true; die "host-pc netcheck did not report 'PortMapping: NAT-PMP'"; }

natpmp_mapped=0
for _ in $(seq 1 20); do
  if in_ns nat-home iptables -t nat -S NATPMP_PREROUTING | grep -Fq '192.168.10.10:'; then
    natpmp_mapped=1
    break
  fi
  sleep 0.25
done
if (( natpmp_mapped == 0 )); then
  cat "$WORK/natpmp.log" >&2 || true
  die "nat-home has no NAT-PMP DNAT rule for host-pc within 5s"
fi

measure_one "cone" viewer2 "$WORK/clients/v2" "nat-pmp"
printf 'cone\tnat-pmp\t%s\t%s\n' "$LAST_PATH_KIND" "$LAST_DETAIL" >> "$RESULTS_FILE"

measure_one "symmetric" viewer1 "$WORK/clients/v1" "nat-pmp"
printf 'symmetric\tnat-pmp\t%s\t%s\n' "$LAST_PATH_KIND" "$LAST_DETAIL" >> "$RESULTS_FILE"

# Turn NAT-PMP back off and prove Headscale restart keeps all devices
stop_natpmp
stop_headscale
start_headscale
bounce_all_clients
probe_tcp viewer1 "$HOST_IP" 47984 || die "viewer1->host failed after Headscale restart"
pass "4-row connectivity matrix measured and Headscale restart keeps all devices"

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
(( relay_ok == 1 )) || die "TCP 47984 failed when UDP was blocked (home DERP relay fallback broken)"
RELAY_PING="$(ts_cmd viewer1 "$WORK/clients/v1" ping --c=3 --until-direct=false --timeout=3s "$HOST_IP" 2>&1 || true)"
printf '%s\n' "$RELAY_PING"
printf '%s\n' "$RELAY_PING" | grep -Fq 'via DERP(home)' || die "Expected DERP(home) relay when UDP is blocked"
in_ns nat-rem1 iptables -D FORWARD -p udp -j DROP
pass "home DERP(home) relay fallback works when UDP is completely blocked"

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
stop_client_tsd "$WORK/clients/v1"
start_client_tsd viewer1 "$WORK/clients/v1"
wait_client_running viewer1 "$WORK/clients/v1"
sleep 2

RESTORE_LIST="$("$SERVER_DIR/desk" list)"
printf '%s\n' "$RESTORE_LIST" | grep -Fq 'My iPhone' || die "'My iPhone' label missing after restore: $RESTORE_LIST"
probe_tcp viewer1 "$HOST_IP" 47984 || die "viewer1->host 47984 failed after ./desk restore"
pass "backup and restore restored 'My iPhone' device, label, and live VPN connectivity"

# ---------------------------------------------------------------------------
# Final Connectivity Summary Table (2 phone networks x 2 port-mapping modes)
# ---------------------------------------------------------------------------
printf '\n=== Connectivity Summary (viewer x port mapping) ===\n'
printf '%-10s  %-12s  %-7s  %s\n' "VIEWER" "PORT MAPPING" "PATH" "DETAIL"
printf '%-10s  %-12s  %-7s  %s\n' "----------" "------------" "-------" "------------------------------"
while IFS=$'\t' read -r v pm p d; do
  printf '%-10s  %-12s  %-7s  %s\n' "$v" "$pm" "$p" "$d"
done < "$RESULTS_FILE"

echo ""
echo "All real-network namespace tests PASSED."
