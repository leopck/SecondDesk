# Tests the launcher's "Away from home" tab against the real Tailscale app and a
# real Headscale server. The server runs in WSL on this PC, for the test only.
param(
    [Parameter(Mandatory = $true)][string]$Launcher,
    [string]$WorkDir = (Join-Path $env:RUNNER_TEMP 'SecondDesk-away')
)

$ErrorActionPreference = 'Stop'
$Launcher = (Resolve-Path -LiteralPath $Launcher).Path
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$tailscale = Join-Path $env:ProgramFiles 'Tailscale\tailscale.exe'
$hostName = 'desk.seconddesk.test'
$server = "https://${hostName}:8443"

function Invoke-Launcher {
    param([string]$Name, [string[]]$Join = @())
    $out = Join-Path $WorkDir "$Name.txt"
    $process = Start-Process -FilePath $Launcher -ArgumentList (@('--away-test', $out) + $Join) -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "$Name exited with $($process.ExitCode)" }
    $result = @{}
    foreach ($line in Get-Content -LiteralPath $out) {
        $key, $value = $line -split '=', 2
        $result[$key] = $value
    }
    Write-Host "$Name -> $($result.state) | $($result.address) | $($result.error)"
    $left = Get-ChildItem ([IO.Path]::GetTempPath()) -Filter 'seconddesk-*' -File
    if ($left) { throw "$Name left the one-time key on disk: $($left.Name)" }
    return $result
}

function Assert-That {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) { throw "FAILED: $Message" }
    Write-Host "ok: $Message"
}

function Invoke-Server {
    param([string]$Command)
    $output = wsl.exe -u root -- bash -c "cd /opt/hs && $Command"
    if ($LASTEXITCODE -ne 0) { throw "Server command failed: $Command`n$output" }
    return $output
}

$fakeKey = 'hskey-auth-' + ('a' * 12) + '-' + ('b' * 64)

$r = Invoke-Launcher 'not-installed'
Assert-That ($r.title -match 'not installed') 'says that Tailscale is missing'

choco install tailscale --yes --no-progress | Out-Null
Assert-That (Test-Path -LiteralPath $tailscale) 'Tailscale is installed'
$deadline = (Get-Date).AddSeconds(60)
do {
    Start-Sleep -Seconds 2
    $r = Invoke-Launcher 'signed-out'
} while ($r.state -ne 'NeedsLogin' -and (Get-Date) -lt $deadline)
Assert-That ($r.title -match 'has not joined') 'reads the real signed-out answer'

$r = Invoke-Launcher 'http-refused' @("http://${hostName}", $fakeKey)
Assert-That ($r.error -match 'https://') 'refuses an unprotected address'

# --- the test server ---
Add-Content -LiteralPath "$env:SystemRoot\System32\drivers\etc\hosts" -Value "`n127.0.0.1 $hostName"
$config = @"
server_url: $server
listen_addr: 127.0.0.1:8443
metrics_listen_addr: ""
grpc_listen_addr: 127.0.0.1:50443
noise:
  private_key_path: /opt/hs/noise.key
prefixes:
  v4: 100.64.0.0/10
derp:
  server:
    enabled: false
  urls: []
  paths:
    - /opt/hs/derp.yaml
database:
  type: sqlite
  sqlite:
    path: /opt/hs/db.sqlite
tls_cert_path: /opt/hs/server.crt
tls_key_path: /opt/hs/server.key
policy:
  mode: file
  path: /opt/hs/policy.json
dns:
  magic_dns: true
  base_domain: desk.internal
  override_local_dns: false
unix_socket: /opt/hs/hs.sock
unix_socket_permission: "0700"
"@
$setup = @"
set -eu
mkdir -p /opt/hs && cd /opt/hs
chmod +x headscale
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -keyout server.key -out server.crt -subj /CN=$hostName -addext subjectAltName=DNS:$hostName 2>/dev/null
echo '{"tagOwners":{"tag:host":[]}}' > policy.json
cat > derp.yaml <<'END'
regions:
  1:
    regionid: 1
    regioncode: nyc
    regionname: New York City
    nodes:
      - name: 1f
        regionid: 1
        hostname: derp1f.tailscale.com
END
# PowerShell ends piped text with a carriage return. This comment takes it.
"@
# WSL 1 on the runner has no name lookup, so Windows downloads the server.
$binary = Join-Path $WorkDir 'headscale'
Invoke-WebRequest -Uri 'https://github.com/juanfont/headscale/releases/download/v0.29.9/headscale_0.29.9_linux_amd64' -OutFile $binary
$hash = (Get-FileHash -LiteralPath $binary -Algorithm SHA256).Hash
Assert-That ($hash -eq 'B40BECB5D94675A05FA7EC11A5CCD0C5C92ECAF03AEE80AFD3B0C05EF1CFE746') 'the test server download is genuine'
$linuxPath = '/mnt/' + $binary.Substring(0, 1).ToLowerInvariant() + $binary.Substring(2).Replace('\', '/')
wsl.exe -u root -- bash -c "mkdir -p /opt/hs && cp '$linuxPath' /opt/hs/headscale"
if ($LASTEXITCODE -ne 0) { throw 'Could not copy the test server' }
$config.Replace("`r", '') | wsl.exe -u root -- bash -c 'mkdir -p /opt/hs && cat > /opt/hs/config.yaml'
$setup.Replace("`r", '') | wsl.exe -u root -- bash -s
if ($LASTEXITCODE -ne 0) { throw 'Could not prepare the test server' }
$certificate = Join-Path $WorkDir 'server.crt'
Invoke-Server 'cat server.crt' | Set-Content -LiteralPath $certificate -Encoding ascii

$r = Invoke-Launcher 'server-off' @($server, $fakeKey)
Assert-That ($r.error -match 'did not answer') 'explains that the server is off'

$serverLog = Join-Path $WorkDir 'server.log'
Start-Process -FilePath wsl.exe -WindowStyle Hidden -RedirectStandardOutput $serverLog -RedirectStandardError "$serverLog.err" `
    -ArgumentList '-d Debian-13 -u root -- bash -c "cd /opt/hs && exec ./headscale serve -c config.yaml"'
Import-Certificate -FilePath $certificate -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
$deadline = (Get-Date).AddSeconds(120)
do {
    Start-Sleep -Seconds 1
    curl.exe -sf --ssl-no-revoke "$server/health" | Out-Null
} while ($LASTEXITCODE -ne 0 -and (Get-Date) -lt $deadline)
if ($LASTEXITCODE -ne 0) {
    curl.exe -sv --ssl-no-revoke "$server/health"
    Get-Content $serverLog, "$serverLog.err" -Tail 30
    curl.exe -sf --ssl-no-revoke "$server/health" | Out-Null
}
Assert-That ($LASTEXITCODE -eq 0) 'the test server answers over https'

$r = Invoke-Launcher 'wrong-key' @($server, $fakeKey)
Assert-That ($r.error -match 'did not accept') 'explains a wrong key'
Assert-That ($r.address -eq '') 'a wrong key does not join'

$key = (Invoke-Server './headscale -c config.yaml preauthkeys create --tags tag:host --expiration 1h' | Select-Object -Last 1).Trim()
$r = Invoke-Launcher 'joined' @($server, $key)
Assert-That ($r.error -eq '' -and $r.state -eq 'Running') 'joins with a valid key'
Assert-That ($r.address -match '^100\.') 'shows the address to type on the phone'
Assert-That ($r.name -match '\.desk\.internal$') 'shows the name of this PC'
Assert-That ($r.title -match 'ready') 'says that this PC is ready'

$prefs = & $tailscale debug prefs | ConvertFrom-Json
Assert-That ($prefs.ForceDaemon -eq $true) 'stays connected when nobody is signed in to Windows'
Assert-That ($prefs.RouteAll -eq $false) 'does not accept routes from other devices'

$r = Invoke-Launcher 'already-joined' @($server, $fakeKey)
Assert-That ($r.error -match 'already in use' -and $r.state -eq 'Running') 'never leaves a network that is in use'

Restart-Service Tailscale
$deadline = (Get-Date).AddSeconds(60)
do {
    Start-Sleep -Seconds 2
    $r = Invoke-Launcher 'after-restart'
} while ($r.state -ne 'Running' -and (Get-Date) -lt $deadline)
Assert-That ($r.title -match 'ready') 'is back after the service restarts'

& $tailscale logout
$r = Invoke-Launcher 'used-key' @($server, $key)
Assert-That ($r.error -match 'already used') 'explains a used key'

Write-Host 'All away-from-home checks passed.'
