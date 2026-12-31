#!/usr/bin/env bash
# Offline and 127.0.0.1 tests for SecondDesk server configuration, policy, setup.sh, and ./desk.
# Runs without root. Uses real Headscale v0.29.9 (and optionally real Pebble + Tailscale on 127.0.0.1).

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

HEADSCALE_BIN="${HEADSCALE_BIN:-$(command -v headscale || true)}"
TAILSCALE_BIN="${TAILSCALE_BIN:-}"
TAILSCALED_BIN="${TAILSCALED_BIN:-}"
PEBBLE_BIN="${PEBBLE_BIN:-}"

die() { printf 'FAIL: %s\n' "$1" >&2; exit 1; }
pass() { printf 'PASS: %s\n' "$1"; }

[[ -n "$HEADSCALE_BIN" && -x "$HEADSCALE_BIN" ]] \
  || die "Set HEADSCALE_BIN to an executable headscale v0.29.9 binary."

WORK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/seconddesk-server-test.XXXXXX")"
PIDS=()
cleanup() {
  local p
  for p in "${PIDS[@]:-}"; do
    kill "$p" 2>/dev/null || true
  done
  wait 2>/dev/null || true
  rm -rf "$WORK_DIR"
}
trap cleanup EXIT

# ---------------------------------------------------------------------------
# 1. Verify compose.yaml structure, digest pinning, hardening, and ports
# ---------------------------------------------------------------------------
python3 - "$SERVER_DIR/compose.yaml" <<'PY'
import re, sys

text = open(sys.argv[1], encoding="utf-8").read()

try:
    import yaml  # type: ignore
    data = yaml.safe_load(text)
    svc = data["services"]["headscale"]
    assert re.search(r"@sha256:[0-9a-f]{64}$", svc["image"]), f"Image not pinned by digest: {svc['image']}"
    assert svc["read_only"] is True, "read_only must be true"
    assert "ALL" in svc["cap_drop"], "cap_drop must include ALL"
    assert "cap_add" not in svc or not svc["cap_add"], "no extra capabilities needed"
    assert "no-new-privileges:true" in svc["security_opt"], "missing no-new-privileges"
    assert svc["user"] != "0:0" and svc["user"] != "root", "must not run as root"
    ports = sorted(svc["ports"])
    assert ports == ["443:8443/tcp"], f"unexpected published ports: {ports}"
    assert svc["logging"]["options"]["max-size"], "missing log rotation max-size"
    assert svc["logging"]["options"]["max-file"], "missing log rotation max-file"
except ImportError:
    assert re.search(r"image:\s+\S+@sha256:[0-9a-f]{64}", text), "Image not pinned by digest"
    assert re.search(r"read_only:\s+true", text), "read_only must be true"
    assert "no-new-privileges:true" in text, "missing no-new-privileges"
    assert '"443:8443/tcp"' in text, "missing 443/tcp port"
    for bad in ("80:", "3478:", "8080:", "9090:", "50443:"):
        assert f'"{bad}' not in text, f"forbidden port published: {bad}"
PY
pass "compose.yaml hardening, digest pin, log rotation, and port (443/tcp only)"

# ---------------------------------------------------------------------------
# 2. Verify setup.sh argument validation
# ---------------------------------------------------------------------------
SANDBOX="$WORK_DIR/setup-sandbox"
mkdir -p "$SANDBOX"

for bad_domain in "https://desk.example.com" "desk.example.com:443" "bad domain" "a.seconddesk.internal"; do
  if SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
      --domain "$bad_domain" --email "user@example.com" --no-start --skip-network-checks >/dev/null 2>&1; then
    die "setup.sh accepted invalid domain: $bad_domain"
  fi
done
for bad_email in "not-an-email" 'bad"quote@example.com'; do
  if SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
      --domain "desk.example.com" --email "$bad_email" --no-start --skip-network-checks >/dev/null 2>&1; then
    die "setup.sh accepted invalid email: $bad_email"
  fi
done
if SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
    --domain "desk.example.com" --email "user@example.com" --acme-url "http://insecure.local" \
    --no-start --skip-network-checks >/dev/null 2>&1; then
  die "setup.sh accepted non-HTTPS --acme-url"
fi
if SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
    --domain "desk.example.com" --email "user@example.com" --own-relay-only \
    --no-start --skip-network-checks >/dev/null 2>&1; then
  die "setup.sh unexpectedly accepted removed --own-relay-only flag"
fi
pass "setup.sh rejects invalid domains, emails, non-HTTPS ACME URLs, and removed --own-relay-only"

# ---------------------------------------------------------------------------
# 3. Verify setup.sh config + derp.yaml rendering & safe rerun
# ---------------------------------------------------------------------------
SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
  --domain "Desk.Example.COM" --email "user@example.com" --no-start --skip-network-checks >/dev/null

grep -q '^server_url: https://desk.example.com$' "$SANDBOX/config/config.yaml" \
  || die "domain was not lowercased in config.yaml"
grep -q 'automatically_add_embedded_derp_region: false' "$SANDBOX/config/config.yaml" \
  || die "config.yaml must set automatically_add_embedded_derp_region: false"
grep -q 'stun_listen_addr: "127.0.0.1:3478"' "$SANDBOX/config/config.yaml" \
  || die "config.yaml must bind STUN to 127.0.0.1:3478 only"
grep -q '^  urls: \[\]$' "$SANDBOX/config/config.yaml" \
  || die "config.yaml must set derp.urls: []"
grep -q '/etc/headscale/derp.yaml' "$SANDBOX/config/config.yaml" \
  || die "config.yaml must reference /etc/headscale/derp.yaml"
grep -q '^  expiry: 180d$' "$SANDBOX/config/config.yaml" \
  || die "node.expiry must be 180d"
grep -q '^tls_letsencrypt_challenge_type: TLS-ALPN-01$' "$SANDBOX/config/config.yaml" \
  || die "challenge type must be TLS-ALPN-01"

# Verify rendered derp.yaml has the 3 expected nodes in order
python3 - "$SANDBOX/config/derp.yaml" <<'PY'
import sys, yaml
doc = yaml.safe_load(open(sys.argv[1], encoding="utf-8"))
reg = doc["regions"][999]
assert reg["regioncode"] == "home"
nodes = reg["nodes"]
assert len(nodes) == 3, nodes
assert nodes[0]["hostname"] == "stun.cloudflare.com" and nodes[0]["stunonly"] is True and nodes[0]["stunport"] == 3478
assert nodes[1]["hostname"] == "stun.l.google.com" and nodes[1]["stunonly"] is True and nodes[1]["stunport"] == 19302
assert nodes[2]["hostname"] == "desk.example.com" and nodes[2]["derpport"] == 443 and nodes[2]["stunport"] == -1
assert not nodes[2].get("stunonly", False)
PY

# Validate rendered config + derp.yaml with real headscale configtest
sed -e "s|/var/lib/headscale|${SANDBOX}/data|g" \
    -e "s|/etc/headscale|${SANDBOX}/config|g" \
    -e "s|/var/run/headscale|${SANDBOX}/run|g" \
    "$SANDBOX/config/config.yaml" > "$SANDBOX/config/config-local.yaml"
mkdir -p "$SANDBOX/run"
"$HEADSCALE_BIN" -c "$SANDBOX/config/config-local.yaml" configtest >/dev/null
pass "rendered config.yaml and derp.yaml pass real headscale v0.29.9 configtest"

# Record hashes of generated keys, DB, policy, and custom derp.yaml, then rerun setup.sh
HASH_BEFORE="$(sha256sum "$SANDBOX/data/db.sqlite" "$SANDBOX/data/noise_private.key" "$SANDBOX/data/derp_server_private.key")"
printf '// custom-comment\n' >> "$SANDBOX/config/policy.hujson"
printf '# custom-stun-note\n' >> "$SANDBOX/config/derp.yaml"
POLICY_BEFORE="$(sha256sum "$SANDBOX/config/policy.hujson")"
DERP_BEFORE="$(sha256sum "$SANDBOX/config/derp.yaml")"

SECONDDESK_SERVER_DIR="$SANDBOX" "$SERVER_DIR/setup.sh" \
  --domain "desk.example.com" --email "user@example.com" --no-start --skip-network-checks >/dev/null

HASH_AFTER="$(sha256sum "$SANDBOX/data/db.sqlite" "$SANDBOX/data/noise_private.key" "$SANDBOX/data/derp_server_private.key")"
POLICY_AFTER="$(sha256sum "$SANDBOX/config/policy.hujson")"
DERP_AFTER="$(sha256sum "$SANDBOX/config/derp.yaml")"
[[ "$HASH_BEFORE" == "$HASH_AFTER" ]] || die "rerunning setup.sh modified existing keys or database!"
[[ "$POLICY_BEFORE" == "$POLICY_AFTER" ]] || die "rerunning setup.sh overwrote existing policy.hujson!"
[[ "$DERP_BEFORE" == "$DERP_AFTER" ]] || die "rerunning setup.sh overwrote existing derp.yaml!"

for sf in "$SANDBOX/.env" "$SANDBOX/data/db.sqlite" "$SANDBOX/data/noise_private.key" "$SANDBOX/data/derp_server_private.key"; do
  mode="$(stat -c '%a' "$sf")"
  [[ "$mode" == "600" ]] || die "$sf has mode $mode, expected 600"
done
pass "rerun preserves keys, DB, policy.hujson, and custom derp.yaml; secrets are mode 0600"

# ---------------------------------------------------------------------------
# 4. Verify production policy.hujson with real headscale policy check + tests
# ---------------------------------------------------------------------------
"$HEADSCALE_BIN" -c "$SANDBOX/config/config-local.yaml" --force policy check \
  --bypass-grpc-and-access-database-directly \
  -f "$SERVER_DIR/policy.hujson" >/dev/null
pass "policy.hujson passes headscale policy check on empty DB"

# Seed a copy of the SQLite DB with admin, viewer (2 nodes), and tag:host (2 nodes)
cp "$SANDBOX/data/db.sqlite" "$SANDBOX/data/db-seeded.sqlite"
python3 - "$SANDBOX/data/db-seeded.sqlite" <<'PY'
import sqlite3, sys
con = sqlite3.connect(sys.argv[1])
cur = con.cursor()
now = "2026-12-31 00:00:00+00:00"
cur.execute("INSERT INTO users (id, created_at, updated_at, name) VALUES (1, ?, ?, 'admin')", (now, now))
cur.execute("INSERT INTO users (id, created_at, updated_at, name) VALUES (2, ?, ?, 'viewer')", (now, now))
nodes = [
    (1, "mkey:" + "0"*63 + "1", "nodekey:" + "0"*63 + "1", "discokey:" + "0"*63 + "1", "100.64.0.1", "fd7a:115c:a1e0::1", "phone1", "phone1", 2, None),
    (2, "mkey:" + "0"*63 + "2", "nodekey:" + "0"*63 + "2", "discokey:" + "0"*63 + "2", "100.64.0.2", "fd7a:115c:a1e0::2", "laptop2", "laptop2", 2, None),
    (3, "mkey:" + "0"*63 + "3", "nodekey:" + "0"*63 + "3", "discokey:" + "0"*63 + "3", "100.64.0.3", "fd7a:115c:a1e0::3", "pc1", "pc1", None, '["tag:host"]'),
    (4, "mkey:" + "0"*63 + "4", "nodekey:" + "0"*63 + "4", "discokey:" + "0"*63 + "4", "100.64.0.4", "fd7a:115c:a1e0::4", "pc2", "pc2", None, '["tag:host"]'),
    (5, "mkey:" + "0"*63 + "5", "nodekey:" + "0"*63 + "5", "discokey:" + "0"*63 + "5", "100.64.0.5", "fd7a:115c:a1e0::5", "admin1", "admin1", 1, None),
]
for nid, mk, nk, dk, v4, v6, hn, gn, uid, tags in nodes:
    cur.execute(
        "INSERT INTO nodes (id, machine_key, node_key, disco_key, endpoints, host_info, ipv4, ipv6, "
        "hostname, given_name, user_id, register_method, tags, created_at, updated_at) "
        "VALUES (?, ?, ?, ?, '[]', '{}', ?, ?, ?, ?, ?, 'authkey', ?, ?, ?)",
        (nid, mk, nk, dk, v4, v6, hn, gn, uid, tags, now, now),
    )
con.commit()
con.close()
PY

sed "s|db.sqlite|db-seeded.sqlite|" "$SANDBOX/config/config-local.yaml" > "$SANDBOX/config/config-seeded.yaml"

python3 - "$SERVER_DIR/policy.hujson" "$SANDBOX/config/policy-tests.hujson" <<'PY'
import sys
src = open(sys.argv[1], encoding="utf-8").read()
tests_block = """,
  "tests": [
    {
      "src": "viewer@",
      "proto": "tcp",
      "accept": ["tag:host:47984", "tag:host:47989", "tag:host:48010"],
      "deny": [
        "tag:host:47990",
        "tag:host:22",
        "tag:host:80",
        "tag:host:443",
        "tag:host:445",
        "tag:host:3389",
        "tag:host:47998",
        "tag:host:47999",
        "tag:host:48000",
        "100.64.0.2:47984",
        "100.64.0.2:22",
        "admin@:47984"
      ]
    },
    {
      "src": "viewer@",
      "proto": "udp",
      "accept": ["tag:host:47998", "tag:host:47999", "tag:host:48000"],
      "deny": [
        "tag:host:47984",
        "tag:host:47989",
        "tag:host:47990",
        "tag:host:48010",
        "tag:host:53",
        "100.64.0.2:47998"
      ]
    },
    {
      "src": "tag:host",
      "proto": "tcp",
      "deny": ["viewer@:47984", "viewer@:47989", "viewer@:22", "100.64.0.4:47984", "admin@:22"]
    },
    {
      "src": "tag:host",
      "proto": "udp",
      "deny": ["viewer@:47998", "viewer@:47999", "viewer@:48000", "100.64.0.4:47998"]
    },
    {
      "src": "admin@",
      "proto": "tcp",
      "deny": ["tag:host:47984", "tag:host:47990", "viewer@:22"]
    }
  ]
}
"""
idx = src.rfind("}")
open(sys.argv[2], "w", encoding="utf-8").write(src[:idx] + tests_block)
PY

"$HEADSCALE_BIN" -c "$SANDBOX/config/config-seeded.yaml" --force policy check \
  --bypass-grpc-and-access-database-directly \
  -f "$SANDBOX/config/policy-tests.hujson" >/dev/null
pass "policy.hujson passes all positive and negative headscale policy tests"

# Negative control: asserting TCP 47990 allowed must FAIL
sed 's|"accept": \["tag:host:47984", "tag:host:47989", "tag:host:48010"\],|"accept": ["tag:host:47984", "tag:host:47989", "tag:host:47990", "tag:host:48010"],|' \
  "$SANDBOX/config/policy-tests.hujson" > "$SANDBOX/config/policy-neg-control.hujson"
if "$HEADSCALE_BIN" -c "$SANDBOX/config/config-seeded.yaml" --force policy check \
    --bypass-grpc-and-access-database-directly \
    -f "$SANDBOX/config/policy-neg-control.hujson" >/dev/null 2>&1; then
  die "negative policy control unexpectedly passed for port 47990!"
fi
pass "policy negative control fails when 47990 is asserted allowed"

# ---------------------------------------------------------------------------
# 5. Live 127.0.0.1 Headscale + ./desk CLI tests (add, list, remove, backup, restore, check)
# ---------------------------------------------------------------------------
LIVE="$WORK_DIR/live"
mkdir -p "$LIVE"/{config,data,run,ts_host,ts_viewer,ts_err,keys}
cp "$SERVER_DIR/policy.hujson" "$LIVE/config/policy.hujson"
cp "$SERVER_DIR/compose.yaml" "$LIVE/compose.yaml"

read -r HS_PORT GRPC_PORT DEAD_PORT < <(python3 -c '
import socket
socks, ports = [], []
for _ in range(3):
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    ports.append(s.getsockname()[1])
    socks.append(s)
for s in socks: s.close()
print(*ports)
')

# Use the real rendered derp.yaml from setup.sh so we verify Headscale serves it verbatim to clients.
cp "$SANDBOX/config/derp.yaml" "$LIVE/config/derp.yaml"

cat > "$LIVE/config/config.yaml" <<EOF
server_url: http://127.0.0.1:${HS_PORT}
listen_addr: 127.0.0.1:${HS_PORT}
metrics_listen_addr: ""
grpc_listen_addr: 127.0.0.1:${GRPC_PORT}
grpc_allow_insecure: false
noise:
  private_key_path: ${LIVE}/data/noise_private.key
prefixes:
  v4: 100.64.0.0/10
  v6: fd7a:115c:a1e0::/48
  allocation: sequential
derp:
  server:
    enabled: false
  urls: []
  paths:
    - ${LIVE}/config/derp.yaml
  auto_update_enabled: false
disable_check_updates: true
node:
  expiry: 180d
database:
  type: sqlite
  sqlite:
    path: ${LIVE}/data/db.sqlite
    write_ahead_log: true
log:
  level: warn
policy:
  mode: file
  path: ${LIVE}/config/policy.hujson
dns:
  magic_dns: true
  base_domain: seconddesk.internal
  override_local_dns: false
  nameservers:
    global: []
unix_socket: ${LIVE}/run/headscale.sock
unix_socket_permission: "0770"
logtail:
  enabled: false
taildrop:
  enabled: false
auto_update:
  enabled: false
EOF

"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" serve > "$LIVE/headscale.log" 2>&1 &
HS_PID=$!
PIDS+=("$HS_PID")

for _ in $(seq 1 50); do
  if [[ -S "$LIVE/run/headscale.sock" ]] && "$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null 2>&1; then
    break
  fi
  sleep 0.1
done
"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null || die "127.0.0.1 Headscale failed to start"
chmod 600 "$LIVE/data/db.sqlite" "$LIVE/data/noise_private.key"

export SECONDDESK_SERVER_DIR="$LIVE"
export DESK_HEADSCALE_BIN="$HEADSCALE_BIN"
export DESK_CONFIG_PATH="$LIVE/config/config.yaml"
export DESK_POLICY_PATH="$LIVE/config/policy.hujson"

"$SERVER_DIR/desk" check >/dev/null
pass "./desk check passes against live 127.0.0.1 Headscale v0.29.9"

UPDATE_OUT="$("$SERVER_DIR/desk" update)"
printf '%s\n' "$UPDATE_OUT" | grep -Fq 'hskey-auth-<12>-<64>' \
  || die "./desk update output missing launcher key-format compatibility note"
pass "./desk update prints pinned digest and launcher key-format note"

# Test ./desk add for pc, phone, laptop
PC_OUT="$("$SERVER_DIR/desk" add pc "Home PC")"
PHONE_OUT="$("$SERVER_DIR/desk" add phone "My iPhone")"
LAPTOP_OUT="$("$SERVER_DIR/desk" add laptop "Work Laptop")"

extract_key() {
  printf '%s\n' "$1" | awk -F'One-time key:[[:space:]]*' '/One-time key:/ {print $2; exit}'
}

PC_KEY="$(extract_key "$PC_OUT")"
PHONE_KEY="$(extract_key "$PHONE_OUT")"
LAPTOP_KEY="$(extract_key "$LAPTOP_OUT")"

KEY_RE='^hskey-auth-[A-Za-z0-9_-]{12}-[A-Za-z0-9_-]{64}$'
for k in "$PC_KEY" "$PHONE_KEY" "$LAPTOP_KEY"; do
  [[ "${#k}" -eq 88 && "$k" =~ $KEY_RE ]] || die "Generated key does not match hskey-auth-<12>-<64> format"
done

if "$SERVER_DIR/desk" add tablet "Bad Kind" >/dev/null 2>&1; then
  die "./desk add accepted unknown device kind 'tablet'"
fi
pass "./desk add pc/phone/laptop emit valid 88-char hskey-auth-<12>-<64> keys"

# Backup + EXIT/INT/TERM restart-on-failure test (unwritable target AND /dev/full disk full)
HS_PID_FILE="$LIVE/hs.pid"
printf '%s\n' "$HS_PID" > "$HS_PID_FILE"

cat > "$LIVE/stop-hs.sh" <<EOF
#!/usr/bin/env bash
set -euo pipefail
if [[ -f "$HS_PID_FILE" ]]; then
  p="\$(cat "$HS_PID_FILE")"
  kill "\$p" 2>/dev/null || true
  for _ in \$(seq 1 40); do
    kill -0 "\$p" 2>/dev/null || break
    sleep 0.05
  done
fi
EOF
cat > "$LIVE/start-hs.sh" <<EOF
#!/usr/bin/env bash
set -euo pipefail
"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" serve >> "$LIVE/headscale.log" 2>&1 &
echo \$! > "$HS_PID_FILE"
for _ in \$(seq 1 50); do
  if [[ -S "$LIVE/run/headscale.sock" ]] && "$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null 2>&1; then
    exit 0
  fi
  sleep 0.1
done
exit 1
EOF
chmod +x "$LIVE/stop-hs.sh" "$LIVE/start-hs.sh"
export DESK_STOP_CMD="$LIVE/stop-hs.sh"
export DESK_START_CMD="$LIVE/start-hs.sh"

# Test A: normal backup succeeds, creates mode 0600, and restarts Headscale
BACKUP_FILE="$LIVE/test-backup.tar.gz"
"$SERVER_DIR/desk" backup "$BACKUP_FILE" >/dev/null
HS_PID="$(cat "$HS_PID_FILE")"; PIDS+=("$HS_PID")
[[ "$(stat -c '%a' "$BACKUP_FILE")" == "600" ]] || die "backup archive is not mode 0600"
"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null || die "Headscale not healthy after backup"

# Test B: unwritable target directory fails AND leaves Headscale running
RO_DIR="$LIVE/readonly-dir"
mkdir -p "$RO_DIR"
chmod 500 "$RO_DIR"
if "$SERVER_DIR/desk" backup "$RO_DIR/out.tar.gz" >/dev/null 2>&1; then
  chmod 700 "$RO_DIR"
  die "./desk backup unexpectedly succeeded on unwritable directory"
fi
chmod 700 "$RO_DIR"
"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null \
  || die "Headscale stayed stopped after unwritable backup failure"

# Test C: disk full (/dev/full) fails mid-tar AND EXIT trap restarts Headscale
if [[ -c /dev/full ]]; then
  if "$SERVER_DIR/desk" backup /dev/full >/dev/null 2>&1; then
    die "./desk backup /dev/full unexpectedly succeeded"
  fi
  HS_PID="$(cat "$HS_PID_FILE")"; PIDS+=("$HS_PID")
  "$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null \
    || die "Headscale stayed stopped after /dev/full disk-full backup failure!"
fi
pass "./desk backup restarts Headscale after unwritable target and /dev/full disk-full failures"

# Create malicious tar archive with ../ traversal and confirm ./desk restore refuses it
EVIL_TAR="$WORK_DIR/evil.tar.gz"
python3 - "$EVIL_TAR" <<'PY'
import io, sys, tarfile
with tarfile.open(sys.argv[1], "w:gz") as tf:
    for name, body in [("config/config.yaml", b"x"), ("data/db.sqlite", b"x"), ("../escape.txt", b"bad")]:
        ti = tarfile.TarInfo(name)
        ti.size = len(body)
        tf.addfile(ti, io.BytesIO(body))
PY
if "$SERVER_DIR/desk" restore "$EVIL_TAR" >/dev/null 2>&1; then
  die "./desk restore accepted path-traversal archive!"
fi
"$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" health >/dev/null || die "Headscale not healthy after rejected restore"
pass "./desk restore rejects path traversal without disturbing running server"

# LAN hairpin warning check in ./desk check (unreachable HTTPS public URL while local health passes)
sed "s|^server_url: .*|server_url: https://127.0.0.1:${DEAD_PORT}|" \
  "$LIVE/config/config.yaml" > "$LIVE/config/config-hairpin-check.yaml"
HAIRPIN_CHECK_OUT="$(DESK_CONFIG_PATH="$LIVE/config/config-hairpin-check.yaml" "$SERVER_DIR/desk" check 2>&1 || true)"
printf '%s\n' "$HAIRPIN_CHECK_OUT" | grep -q 'hairpin NAT' \
  || die "./desk check did not warn on unreachable public HTTPS URL from LAN: $HAIRPIN_CHECK_OUT"
pass "./desk check detects and explains LAN TCP 443 hairpin NAT failure"

# ---------------------------------------------------------------------------
# 6. Optional loopback tailscaled tests (labels, expiry, 14-day warn, unused key revoke,
#    ambiguous label refusal, 4 error cases, remove by label, backup/restore labels)
# ---------------------------------------------------------------------------
if [[ -n "$TAILSCALE_BIN" && -x "$TAILSCALE_BIN" && -n "$TAILSCALED_BIN" && -x "$TAILSCALED_BIN" ]]; then
  start_tsd() {
    local d="$1"
    mkdir -p "$d"
    TS_NO_LOGS_NO_SUPPORT=true "$TAILSCALED_BIN" \
      --tun=userspace-networking --statedir="$d" --socket="$d/ts.sock" --port=0 --no-logs-no-support \
      > "$d/tsd.log" 2>&1 &
    PIDS+=($!)
    for _ in $(seq 1 50); do [[ -S "$d/ts.sock" ]] && break; sleep 0.1; done
  }

  printf '%s' "$PC_KEY" > "$LIVE/keys/pc"
  printf '%s' "$PHONE_KEY" > "$LIVE/keys/phone"
  chmod 600 "$LIVE/keys/pc" "$LIVE/keys/phone"

  # Join with hostnames deliberately DIFFERENT from the ./desk add labels ("Home PC", "My iPhone")
  start_tsd "$LIVE/ts_host"
  "$TAILSCALE_BIN" --socket="$LIVE/ts_host/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/pc" \
    --hostname="desktop-9x8y" --accept-dns=true --accept-routes=false --timeout=15s

  # Verify Headscale v0.29.9 serves the exact expected DERP map to the real Tailscale client
  DERP_JSON="$("$TAILSCALE_BIN" --socket="$LIVE/ts_host/ts.sock" debug derp-map)"
  printf '%s' "$DERP_JSON" | python3 -c '
import json, sys
dm = json.load(sys.stdin)
assert list(dm["Regions"].keys()) == ["999"], dm
reg = dm["Regions"]["999"]
assert reg["RegionID"] == 999 and reg["RegionCode"] == "home"
by_host = {n["HostName"]: n for n in reg["Nodes"]}
assert set(by_host.keys()) == {"stun.cloudflare.com", "stun.l.google.com", "desk.example.com"}, by_host
assert by_host["stun.cloudflare.com"].get("STUNOnly") is True and by_host["stun.cloudflare.com"].get("STUNPort") == 3478
assert by_host["stun.l.google.com"].get("STUNOnly") is True and by_host["stun.l.google.com"].get("STUNPort") == 19302
relay = by_host["desk.example.com"]
assert not relay.get("STUNOnly", False) and relay.get("DERPPort") == 443 and relay.get("STUNPort") == -1
'
  pass "Headscale v0.29.9 serves exact derp.yaml (2 STUN-only + 1 TCP-443 home relay) via tailscale debug derp-map"

  start_tsd "$LIVE/ts_viewer"
  "$TAILSCALE_BIN" --socket="$LIVE/ts_viewer/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/phone" \
    --hostname="iphone-44ab" --accept-dns=true --accept-routes=false --timeout=15s

  LIST_OUT="$("$SERVER_DIR/desk" list)"
  printf '%s\n' "$LIST_OUT" | grep -q 'Home PC.*desktop-9x8y.*pc (host).*never' \
    || die "Home PC label/hostname/role/never mismatch: $LIST_OUT"
  printf '%s\n' "$LIST_OUT" | grep -qE 'My iPhone.*iphone-44ab.*phone.*[0-9]{4}-[0-9]{2}-[0-9]{2}' \
    || die "My iPhone label/hostname/expiry mismatch: $LIST_OUT"
  pass "saved device labels map by pre_auth_key.id; host never expires, phone expires in 180d"

  # Verify 14-day expiry warning uses the saved label and exact device kind
  SOON_ISO="$(python3 -c 'import datetime; print((datetime.datetime.now(datetime.timezone.utc)+datetime.timedelta(days=5)).strftime("%Y-%m-%dT%H:%M:%SZ"))')"
  VIEWER_ID="$("$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" nodes list -o json | python3 -c 'import json,sys; print([n["id"] for n in json.load(sys.stdin) if n.get("name")=="iphone-44ab"][0])')"
  "$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" nodes expire -i "$VIEWER_ID" -e "$SOON_ISO" >/dev/null
  WARN_OUT="$("$SERVER_DIR/desk" list)"
  printf '%s\n' "$WARN_OUT" | grep -Eq 'WARNING:.*My iPhone.*expires in.*./desk add phone "My iPhone"' \
    || die "./desk list warning missing label or renewal command: $WARN_OUT"
  pass "./desk list 14-day expiry warning uses saved label and renewal command"

  # Test unused key revocation via ./desk remove "<label>"
  UNUSED_OUT="$("$SERVER_DIR/desk" add phone "Unused Invite")"
  UNUSED_KEY="$(extract_key "$UNUSED_OUT")"
  printf '%s' "$UNUSED_KEY" > "$LIVE/keys/unused_revoked"
  chmod 600 "$LIVE/keys/unused_revoked"
  "$SERVER_DIR/desk" remove "Unused Invite" >/dev/null
  start_tsd "$LIVE/ts_err"
  set +e
  "$TAILSCALE_BIN" --socket="$LIVE/ts_err/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/unused_revoked" \
    --accept-dns=true --accept-routes=false --timeout=5s >/dev/null 2>&1
  REV_RC=$?
  set -e
  (( REV_RC != 0 )) || die "Revoked unused key was still accepted by Headscale!"
  pass "./desk remove revokes unused one-time keys for a label"

  # Test all 4 error cases (wrong key, used key, expired key, unreachable server)
  EXP_KEY="$("$HEADSCALE_BIN" -c "$LIVE/config/config.yaml" preauthkeys create --tags tag:host -e 1s -o json | python3 -c 'import json,sys; print(json.load(sys.stdin)["key"])')"
  printf '%s' "$EXP_KEY" > "$LIVE/keys/expired"
  printf '%s' "hskey-auth-invalid00000-$(printf 'A%.0s' {1..64})" > "$LIVE/keys/wrong"
  chmod 600 "$LIVE/keys/expired" "$LIVE/keys/wrong"
  sleep 2

  for pair in \
      "wrong:$LIVE/keys/wrong:http://127.0.0.1:${HS_PORT}:invalid pre auth key" \
      "used:$LIVE/keys/pc:http://127.0.0.1:${HS_PORT}:authkey already used" \
      "expired:$LIVE/keys/expired:http://127.0.0.1:${HS_PORT}:authkey expired" \
      "unreachable:$LIVE/keys/phone:http://127.0.0.1:${DEAD_PORT}:timeout waiting for Tailscale"; do
    cname="${pair%%:*}"
    rest="${pair#*:}"
    kpath="${rest%%:*}"
    rest2="${rest#*:}"
    url="${rest2%:*}"
    expect="${rest2##*:}"
    set +e
    out="$("$TAILSCALE_BIN" --socket="$LIVE/ts_err/ts.sock" up \
      --login-server="$url" --auth-key="file:$kpath" \
      --accept-dns=true --accept-routes=false --timeout=4s 2>&1)"
    rc=$?
    set -e
    (( rc != 0 )) || die "Error case '$cname' unexpectedly exited 0"
    printf '%s' "$out" | grep -q "$expect" || die "Error case '$cname' missing '$expect': $out"
  done
  pass "tailscale up error cases verified on 127.0.0.1 (wrong, used, expired, unreachable)"

  # Test ambiguous label refusal: two devices with the same label "Dup Phone"
  DUP1_KEY="$(extract_key "$("$SERVER_DIR/desk" add phone "Dup Phone")")"
  DUP2_KEY="$(extract_key "$("$SERVER_DIR/desk" add phone "Dup Phone")")"
  printf '%s' "$DUP1_KEY" > "$LIVE/keys/dup1"
  printf '%s' "$DUP2_KEY" > "$LIVE/keys/dup2"
  chmod 600 "$LIVE/keys/dup1" "$LIVE/keys/dup2"
  start_tsd "$LIVE/ts_dup1"
  "$TAILSCALE_BIN" --socket="$LIVE/ts_dup1/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/dup1" \
    --hostname="dup-a" --accept-dns=true --accept-routes=false --timeout=15s
  start_tsd "$LIVE/ts_dup2"
  "$TAILSCALE_BIN" --socket="$LIVE/ts_dup2/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/dup2" \
    --hostname="dup-b" --accept-dns=true --accept-routes=false --timeout=15s
  if "$SERVER_DIR/desk" remove "Dup Phone" >/dev/null 2>&1; then
    die "./desk remove acted on ambiguous label 'Dup Phone'!"
  fi
  DUP_LIST="$("$SERVER_DIR/desk" list)"
  if ! printf '%s\n' "$DUP_LIST" | grep -Fq 'dup-a' || ! printf '%s\n' "$DUP_LIST" | grep -Fq 'dup-b'; then
    die "ambiguous remove deleted a device!"
  fi
  pass "./desk remove refuses to act on ambiguous label"

  # Backup (including labels!), add an extra unused key for "My iPhone", remove "My iPhone" by LABEL,
  # verify BOTH node and extra unused key are gone, then restore and verify label + device return!
  "$SERVER_DIR/desk" backup "$LIVE/full-backup.tar.gz" >/dev/null
  HS_PID="$(cat "$HS_PID_FILE")"; PIDS+=("$HS_PID")
  EXTRA_KEY="$(extract_key "$("$SERVER_DIR/desk" add phone "My iPhone")")"
  printf '%s' "$EXTRA_KEY" > "$LIVE/keys/extra_iphone"
  chmod 600 "$LIVE/keys/extra_iphone"

  "$SERVER_DIR/desk" remove "My iPhone" >/dev/null
  AFTER_RM="$("$SERVER_DIR/desk" list)"
  if printf '%s\n' "$AFTER_RM" | grep -Fq 'My iPhone'; then
    die "My iPhone still present after ./desk remove 'My iPhone'"
  fi
  set +e
  "$TAILSCALE_BIN" --socket="$LIVE/ts_err/ts.sock" up \
    --login-server="http://127.0.0.1:${HS_PORT}" --auth-key="file:$LIVE/keys/extra_iphone" \
    --accept-dns=true --accept-routes=false --timeout=5s >/dev/null 2>&1
  EXTRA_RC=$?
  set -e
  (( EXTRA_RC != 0 )) || die "Extra unused key for removed label 'My iPhone' was not revoked!"

  "$SERVER_DIR/desk" restore "$LIVE/full-backup.tar.gz" >/dev/null
  HS_PID="$(cat "$HS_PID_FILE")"; PIDS+=("$HS_PID")
  AFTER_RESTORE="$("$SERVER_DIR/desk" list)"
  printf '%s\n' "$AFTER_RESTORE" | grep -q 'My iPhone.*iphone-44ab' \
    || die "My iPhone label or device missing after ./desk restore: $AFTER_RESTORE"
  pass "./desk remove by label revokes node + unused keys, and ./desk restore brings back device + labels"
fi

# ---------------------------------------------------------------------------
# 7. Optional loopback Pebble ACME TLS-ALPN-01 test
# ---------------------------------------------------------------------------
if [[ -n "$PEBBLE_BIN" && -x "$PEBBLE_BIN" ]] && command -v openssl >/dev/null 2>&1; then
  PB="$WORK_DIR/pebble"
  mkdir -p "$PB"/{p,hs/cache}
  read -r ACME_PORT MGMT_PORT TLS_PORT PB_GRPC DNS_PORT < <(python3 -c '
import socket
socks, ports = [], []
for _ in range(5):
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    ports.append(s.getsockname()[1])
    socks.append(s)
for s in socks: s.close()
print(*ports)
')
  openssl req -x509 -newkey rsa:2048 -nodes -days 1 \
    -keyout "$PB/p/key.pem" -out "$PB/p/cert.pem" \
    -subj "/CN=127.0.0.1" -addext "subjectAltName=IP:127.0.0.1,DNS:localhost" 2>/dev/null
  cat > "$PB/p/config.json" <<EOF
{
  "pebble": {
    "listenAddress": "127.0.0.1:${ACME_PORT}",
    "managementListenAddress": "127.0.0.1:${MGMT_PORT}",
    "certificate": "${PB}/p/cert.pem",
    "privateKey": "${PB}/p/key.pem",
    "httpPort": 18080,
    "tlsPort": ${TLS_PORT},
    "ocspResponderURL": "",
    "externalAccountBindingRequired": false
  }
}
EOF
  python3 - "$DNS_PORT" <<'PY' &
import socket, struct, sys, threading
port = int(sys.argv[1])
def build(data):
    if len(data) < 12: return b""
    txid = struct.unpack("!H", data[:2])[0]
    idx = 12
    labels = []
    while idx < len(data) and data[idx] != 0:
        ln = data[idx]; labels.append(data[idx+1:idx+1+ln].decode("ascii", "replace")); idx += 1 + ln
    qend = idx + 5
    qtype = struct.unpack("!H", data[idx+1:idx+3])[0]
    qname = ".".join(labels).lower()
    ans = struct.pack("!HHHLH", 0xC00C, 1, 1, 60, 4) + socket.inet_aton("127.0.0.1") if (qtype == 1 and qname == "desk.test.example") else b""
    return struct.pack("!HHHHHH", txid, 0x8180, 1, 1 if ans else 0, 0, 0) + data[12:qend] + ans
def udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("127.0.0.1", port))
    while True:
        d, a = s.recvfrom(4096); r = build(d)
        if r: s.sendto(r, a)
def tcp():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("127.0.0.1", port)); s.listen(16)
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
  sleep 0.2
  PEBBLE_VA_NOSLEEP=1 PEBBLE_WFE_NONCEREJECT=0 "$PEBBLE_BIN" \
    -config "$PB/p/config.json" -dnsserver "127.0.0.1:${DNS_PORT}" > "$PB/p/pebble.log" 2>&1 &
  PIDS+=($!)
  for _ in $(seq 1 40); do
    curl -fsS --cacert "$PB/p/cert.pem" "https://127.0.0.1:${MGMT_PORT}/roots/0" -o "$PB/p/root.pem" 2>/dev/null && break
    sleep 0.2
  done
  cat "$PB/p/cert.pem" "$PB/p/root.pem" > "$PB/p/ca.pem"
  cp "$LIVE/config/derp.yaml" "$PB/hs/derp.yaml"
  cat > "$PB/hs/config.yaml" <<EOF
server_url: https://desk.test.example:${TLS_PORT}
listen_addr: 127.0.0.1:${TLS_PORT}
metrics_listen_addr: ""
grpc_listen_addr: 127.0.0.1:${PB_GRPC}
grpc_allow_insecure: false
noise:
  private_key_path: ${PB}/hs/noise_private.key
prefixes:
  v4: 100.64.0.0/10
  v6: fd7a:115c:a1e0::/48
  allocation: sequential
derp:
  server:
    enabled: false
  urls: []
  paths:
    - ${PB}/hs/derp.yaml
  auto_update_enabled: false
disable_check_updates: true
database:
  type: sqlite
  sqlite:
    path: ${PB}/hs/db.sqlite
acme_url: https://127.0.0.1:${ACME_PORT}/dir
acme_email: "test@example.com"
tls_letsencrypt_hostname: "desk.test.example"
tls_letsencrypt_cache_dir: ${PB}/hs/cache
tls_letsencrypt_challenge_type: TLS-ALPN-01
log:
  level: warn
dns:
  magic_dns: true
  base_domain: seconddesk.internal
  override_local_dns: false
  nameservers:
    global: []
unix_socket: ${PB}/hs/headscale.sock
logtail:
  enabled: false
taildrop:
  enabled: false
auto_update:
  enabled: false
EOF
  SSL_CERT_FILE="$PB/p/ca.pem" "$HEADSCALE_BIN" -c "$PB/hs/config.yaml" serve > "$PB/hs/hs.log" 2>&1 &
  PIDS+=($!)
  for _ in $(seq 1 40); do
    [[ -S "$PB/hs/headscale.sock" ]] && "$HEADSCALE_BIN" -c "$PB/hs/config.yaml" health >/dev/null 2>&1 && break
    sleep 0.2
  done
  curl -fsS --cacert "$PB/p/ca.pem" \
    --resolve "desk.test.example:${TLS_PORT}:127.0.0.1" \
    "https://desk.test.example:${TLS_PORT}/health" | grep -q '"pass"' \
    || die "Pebble TLS-ALPN-01 HTTPS health check failed"
  pass "real Pebble ACME TLS-ALPN-01 certificate issuance works with Headscale v0.29.9"
fi

echo ""
echo "All config, policy, setup.sh, and ./desk tests PASSED."
