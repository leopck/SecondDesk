# Streams this PC to itself with the installed programs: pairing with a PIN, a real
# video session, and the shared folder, printing, and clipboard inside that session.
# Meant for a disposable machine. It installs SecondDesk and changes Sunshine settings.
param([Parameter(Mandatory = $true)][string]$SetupPath)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$work = Join-Path $(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }) 'SecondDesk-live'
New-Item -ItemType Directory -Force -Path $work | Out-Null
$installDir = Join-Path $env:ProgramFiles 'SecondDeskLive'
$sunshineDir = Join-Path $env:ProgramFiles 'Sunshine'
$sunshineLog = Join-Path $sunshineDir 'config\sunshine.log'
$api = 'https://127.0.0.1:47990/api'
$login = 'ci:ci-password'
$running = @()

function Wait-Until {
    param([string]$What, [scriptblock]$Condition, [int]$Seconds = 30)
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) { Write-Host "ok: $What"; return }
        Start-Sleep -Milliseconds 300
    }
    throw "Timed out: $What"
}

# Reads a file that another program is still writing.
function Read-Shared {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) { return '' }
    $stream = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite, Delete')
    try { return (New-Object IO.StreamReader($stream)).ReadToEnd() } finally { $stream.Dispose() }
}

function Start-Logged {
    param([string]$Name, [string]$File, [string]$Arguments, [string]$Secret)
    $options = @{
        FilePath = $File; ArgumentList = $Arguments; PassThru = $true
        WorkingDirectory = (Split-Path $File)
        RedirectStandardOutput = (Join-Path $work "$Name.out")
        RedirectStandardError = (Join-Path $work "$Name.err")
    }
    if ($Secret) {
        $secretFile = Join-Path $work "$Name.in"
        [IO.File]::WriteAllText($secretFile, "$Secret`n")
        $options.RedirectStandardInput = $secretFile
    }
    $process = Start-Process @options
    $script:running += $process
    return $process
}

try {
    $setup = Start-Process -FilePath (Resolve-Path $SetupPath).Path -Wait -PassThru -ArgumentList `
        "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /ROLE=workstation /DIR=`"$installDir`""
    if ($setup.ExitCode -ne 0) { throw "Setup ended with $($setup.ExitCode)" }

    $conf = Join-Path $sunshineDir 'config\sunshine.conf'
    [IO.File]::AppendAllText($conf, "`r`nencoder = software`r`nmin_log_level = debug`r`n")
    & (Join-Path $sunshineDir 'sunshine.exe') --creds ci ci-password | Out-Null
    Restart-Service -Name SunshineService
    Wait-Until 'the host answers' {
        (& curl.exe -k -s -o NUL -w '%{http_code}' -u $login "$api/pin") -eq '200'
    } 60

    $moonlight = Join-Path $installDir 'client\Moonlight.exe'
    $pair = Start-Logged 'pair' $moonlight 'pair 127.0.0.1 --pin 4821'
    $script:pairing = $null
    Wait-Until 'the client asks to pair' {
        $answer = & curl.exe -k -s -u $login "$api/pin" | ConvertFrom-Json
        if (@($answer.pairings).Count) { $script:pairing = $answer.pairings[0].id }
        $script:pairing
    } 40
    $body = Join-Path $work 'pin.json'
    [IO.File]::WriteAllText($body, (@{ pin = '4821'; name = 'ci'; pairing_id = $pairing } | ConvertTo-Json))
    $answer = & curl.exe -k -s -u $login -H 'Content-Type: application/json' --data-binary "@$body" "$api/pin"
    if ($answer -notmatch 'true') { throw "The host refused the PIN: $answer" }
    # Moonlight now shows an OK button. The launcher then checks the pairing like this:
    Start-Sleep -Seconds 3
    $null = $pair.CloseMainWindow()
    Wait-Until 'the pairing window closed' { $pair.HasExited } 20
    $list = Start-Logged 'list' $moonlight 'list 127.0.0.1'
    Wait-Until 'the app list arrived' { $list.HasExited } 40
    if ($list.ExitCode -ne 0) { throw "The host did not accept the pairing: $($list.ExitCode)" }
    Write-Host 'ok: the host accepted the pairing'

    # Both ends are on one PC, so the helpers here use other ports than the host's.
    $root = Join-Path $work 'root'
    $printed = Join-Path $work 'printed'
    $spool = Join-Path $work 'spool'
    New-Item -ItemType Directory -Force -Path $root, $printed, $spool | Out-Null
    $tools = Join-Path $installDir 'tools'
    $null = Start-Logged 'webdav' "$tools\SecondDeskWebDav.exe" "--root `"$root`" --user seconddesk --password-stdin --port 18090" 'live-secret'
    $null = Start-Logged 'print-client' "$tools\SecondDeskPrintRelay.exe" "--client --bind 127.0.0.1:19100 --token-stdin --output-dir `"$printed`"" 'live-secret'
    # Use the command that the launcher itself builds for Work with all monitors.
    $commands = Join-Path $work 'launcher'
    New-Item -ItemType Directory -Force -Path $commands | Out-Null
    Start-Process -FilePath (Join-Path $installDir 'SecondDeskLauncher.exe') -Wait -ArgumentList @('--ui-test', $commands)
    $command = ((Get-Content -LiteralPath (Join-Path $commands 'stream-commands.txt') -Raw) -replace "`r", '' -split "`n`n")[0]
    $arguments = @($command.Trim() -split "`n")
    $arguments[[Array]::IndexOf($arguments, '--services') + 1] = 'drive=18090;print=19100;mic=19200'
    $arguments += '--video-decoder', 'software'
    Remove-Item (Join-Path $commands '*.png')
    Write-Host "command: $($arguments -join ' ')"
    $stream = Start-Logged 'stream' $moonlight (($arguments | ForEach-Object { "`"$_`"" }) -join ' ')
    Wait-Until 'the video session started' { (Read-Shared $sunshineLog) -match 'CLIENT CONNECTED' } 60
    Wait-Until 'the shared connection is ready' { (Read-Shared "$work\stream.out") -match 'PRODUCTIVITY_SERVICE drive ready' } 30

    $file = Join-Path $work 'upload.bin'
    $bytes = New-Object byte[] 20000003
    (New-Object Random 5).NextBytes($bytes)
    [IO.File]::WriteAllBytes($file, $bytes)
    $hash = (Get-FileHash -LiteralPath $file).Hash
    & curl.exe -s -S --fail -u seconddesk:live-secret -T $file 'http://127.0.0.1:8090/share/upload.bin'
    if ($LASTEXITCODE -ne 0 -or (Get-FileHash -LiteralPath (Join-Path $root 'share\upload.bin')).Hash -ne $hash) {
        throw 'The file did not arrive unchanged through the session.'
    }
    & curl.exe -s -S --fail -u seconddesk:live-secret -o "$work\download.bin" 'http://127.0.0.1:8090/share/upload.bin'
    if ($LASTEXITCODE -ne 0 -or (Get-FileHash -LiteralPath "$work\download.bin").Hash -ne $hash) {
        throw 'The file did not come back unchanged through the session.'
    }
    Write-Host 'ok: a 20 MB file went both ways through the session'

    $null = Start-Logged 'print-host' "$tools\SecondDeskPrintRelay.exe" "--host --spool-dir `"$spool`" --connect 127.0.0.1:9100 --token-stdin" 'live-secret'
    [IO.File]::WriteAllText((Join-Path $spool 'page.pdf'), "%PDF-1.4`n" + ('x' * 500000) + "`n%%EOF`n")
    Wait-Until 'a print job went through the session' {
        @(Get-ChildItem $printed -Filter *.pdf).Count -eq 1 -and -not (Test-Path (Join-Path $spool 'page.pdf'))
    } 20

    # Formatted text: the host runs as SYSTEM, which cannot read the HTML part by itself.
    Add-Type -AssemblyName System.Windows.Forms
    $copy = New-Object System.Windows.Forms.DataObject
    $copy.SetText('short text')
    $copy.SetText(('<b>formatted</b>' * 500), 'Html')
    [System.Windows.Forms.Clipboard]::SetDataObject($copy, $true, 10, 100)
    Start-Sleep -Seconds 5
    if ($stream.HasExited) { throw "The stream ended by itself with $($stream.ExitCode)." }

    # Closing the window is what a user does.
    $null = $stream.CloseMainWindow()
    Wait-Until 'the client closed' { $stream.HasExited } 20
    Wait-Until 'the host noticed' { (Read-Shared $sunshineLog) -match 'CLIENT DISCONNECTED' } 20
    $log = Read-Shared $sunshineLog
    $clipboard = [regex]::Match($log, 'Clipboard transport: sent (\d+).*received (\d+)[^\r\n]*')
    Write-Host "clipboard: $($clipboard.Value)"
    if (-not $clipboard.Success -or [int]$clipboard.Groups[1].Value -lt 1 -or [int]$clipboard.Groups[1].Value -gt 10) {
        throw 'The clipboard change was not sent once through the session.'
    }
    $bytes = [regex]::Match($log, 'Clipboard manager: .*bytes sent (\d+)')
    Write-Host "clipboard bytes sent by the host: $($bytes.Groups[1].Value)"
    if (-not $bytes.Success -or [int]$bytes.Groups[1].Value -lt 8000) {
        throw 'The host sent only the plain text, not the formatting.'
    }
    Write-Host 'The live session test passed.'
}
finally {
    foreach ($process in $running) {
        if (-not $process.HasExited) { Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue }
    }
    Copy-Item $sunshineLog (Join-Path $work 'sunshine.log') -ErrorAction SilentlyContinue
    Copy-Item (Join-Path $env:TEMP 'Moonlight-*.log') $work -ErrorAction SilentlyContinue
    Remove-Item "$work\*.bin", "$work\*.in", "$work\root" -Recurse -Force -ErrorAction SilentlyContinue
}
