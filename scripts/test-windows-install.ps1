param(
    [Parameter(Mandatory = $true)]
    [string]$SetupPath,
    [string]$WorkDir = $(if ($env:RUNNER_TEMP) { Join-Path $env:RUNNER_TEMP 'SecondDesk-install-smoke' } else { Join-Path ([IO.Path]::GetTempPath()) 'SecondDesk-install-smoke' })
)

$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath($WorkDir)
$logDir = Join-Path $root 'logs'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$transcript = Join-Path $logDir 'smoke-test.log'
Start-Transcript -Path $transcript -Force | Out-Null

function Invoke-Setup {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string]$Arguments
    )
    $process = Start-Process -FilePath $FilePath -ArgumentList $Arguments -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        throw "$FilePath failed with exit code $($process.ExitCode). Arguments: $Arguments"
    }
}

function Assert-File {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Required file is missing: $Path"
    }
}

function Get-SunshineConfigPath {
    $regPath = 'HKLM:\SYSTEM\CurrentControlSet\Services\SunshineService'
    if (Test-Path -LiteralPath $regPath) {
        $image = (Get-ItemProperty -LiteralPath $regPath -Name ImagePath -ErrorAction SilentlyContinue).ImagePath
        if ($image) {
            $exe = if ($image.TrimStart().StartsWith('"')) {
                ($image.TrimStart() -split '"')[1]
            } else {
                ($image.TrimStart() -split '\s+')[0]
            }
            if ($exe) {
                $dir = Split-Path -Path $exe -Parent
                if ((Split-Path -Path $dir -Leaf) -ieq 'tools') {
                    $dir = Split-Path -Path $dir -Parent
                }
                if ($dir) {
                    return Join-Path $dir 'config\sunshine.conf'
                }
            }
        }
    }
    return Join-Path $env:ProgramFiles 'Sunshine\config\sunshine.conf'
}

function Assert-SunshineSharingKeys {
    param(
        [Parameter(Mandatory = $true)][string]$ConfigPath,
        [Parameter(Mandatory = $true)][bool]$ExpectEnabled,
        [string[]]$RequiredLines = @()
    )
    Assert-File $ConfigPath
    $content = Get-Content -LiteralPath $ConfigPath -Raw -Encoding UTF8
    foreach ($key in 'productivity_drive', 'productivity_print', 'productivity_mic') {
        $enabledPattern = "(?m)^\s*$key\s*=\s*enabled\s*$"
        $anyPattern = "(?m)^\s*$key\s*="
        if ($ExpectEnabled) {
            if ($content -notmatch $enabledPattern) {
                throw "Expected '$key = enabled' in $ConfigPath. Contents:`n$content"
            }
        } else {
            if ($content -match $anyPattern) {
                throw "Did not expect '$key' to be set in $ConfigPath when host_sharing is off. Contents:`n$content"
            }
        }
    }
    foreach ($line in $RequiredLines) {
        if (-not $content.Contains($line)) {
            throw "Expected preserved line '$line' in $ConfigPath. Contents:`n$content"
        }
    }
}

function Wait-SunshineHttps {
    param([Parameter(Mandatory = $true)][string]$Role)
    $response = Join-Path $logDir "sunshine-$Role-response.html"
    $curlLog = Join-Path $logDir "sunshine-$Role-curl.log"
    for ($attempt = 1; $attempt -le 30; ++$attempt) {
        $status = & curl.exe --insecure --silent --show-error --output $response --write-out '%{http_code}' --max-time 10 https://127.0.0.1:47990/ 2>> $curlLog
        if ($LASTEXITCODE -eq 0 -and "$status" -match '^[1-5][0-9][0-9]$') {
            Write-Host "Sunshine HTTPS answered with status $status"
            return
        }
        Start-Sleep -Seconds 2
    }
    throw 'https://127.0.0.1:47990 did not answer. See the Sunshine MSI and curl logs.'
}

function Test-Moonlight {
    param(
        [Parameter(Mandatory = $true)][string]$InstallDir,
        [Parameter(Mandatory = $true)][string]$Role
    )
    $moonlight = Join-Path $InstallDir 'client\Moonlight.exe'
    Assert-File $moonlight
    if (Test-Path -LiteralPath (Join-Path $InstallDir 'client\portable.dat')) {
        throw 'The installed client must not use portable settings under Program Files.'
    }
    $stdout = Join-Path $logDir "moonlight-$Role-version.out.log"
    $stderr = Join-Path $logDir "moonlight-$Role-version.err.log"
    $process = Start-Process -FilePath $moonlight -ArgumentList '--version' -WorkingDirectory (Split-Path $moonlight) `
        -NoNewWindow -Wait -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $output = ((Get-Content -LiteralPath $stdout -Raw -ErrorAction SilentlyContinue) + `
        (Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue))
    if ($process.ExitCode -ne 0 -or [string]::IsNullOrWhiteSpace($output)) {
        throw "Moonlight --version failed or produced no output. Exit code: $($process.ExitCode). Output: $output"
    }
    Write-Host "Moonlight answered --version: $($output.Trim())"
}

function Test-Launcher {
    param(
        [Parameter(Mandatory = $true)][string]$InstallDir,
        [Parameter(Mandatory = $true)][string]$Role
    )
    $launcherPath = Join-Path $InstallDir 'SecondDeskLauncher.exe'
    Assert-File $launcherPath

    # 1. Run --ui-test from the installed copy before normal startup so we can
    #    also confirm it never creates or alters user settings.
    $userIni = Join-Path $env:LOCALAPPDATA 'SecondDesk\launcher.ini'
    $iniExistedBefore = Test-Path -LiteralPath $userIni
    $iniBeforeWrite = if ($iniExistedBefore) { (Get-Item -LiteralPath $userIni).LastWriteTimeUtc } else { $null }

    $uiDir = Join-Path $logDir "ui-test-$Role"
    New-Item -ItemType Directory -Force -Path $uiDir | Out-Null
    $uiProc = Start-Process -FilePath $launcherPath -ArgumentList @('--ui-test', $uiDir) `
        -WorkingDirectory $InstallDir -Wait -PassThru
    $reportPath = Join-Path $uiDir 'ui-test-report.txt'
    if (Test-Path -LiteralPath $reportPath) {
        Get-Content -LiteralPath $reportPath | Write-Host
    }
    if ($uiProc.ExitCode -ne 0) {
        throw "Installed launcher --ui-test failed for role $Role with exit code $($uiProc.ExitCode)."
    }
    foreach ($place in 'computers', 'thispc', 'settings') {
        foreach ($theme in 'dark', 'light') {
            foreach ($scale in '100', '150') {
                $png = Join-Path $uiDir "${place}_${theme}_${scale}pct.png"
                Assert-File $png
                if ((Get-Item -LiteralPath $png).Length -lt 100) {
                    throw "UI test screenshot is unexpectedly small: $png"
                }
            }
        }
    }
    if (-not $iniExistedBefore -and (Test-Path -LiteralPath $userIni)) {
        throw "Launcher --ui-test unexpectedly created user settings at $userIni"
    }
    if ($iniExistedBefore -and (Get-Item -LiteralPath $userIni).LastWriteTimeUtc -ne $iniBeforeWrite) {
        throw "Launcher --ui-test unexpectedly modified user settings at $userIni"
    }
    Write-Host "Installed launcher --ui-test passed for role $Role"

    # 2. Confirm normal interactive launch remains running cleanly.
    $launcher = Start-Process -FilePath $launcherPath -WorkingDirectory $InstallDir -PassThru
    try {
        Start-Sleep -Seconds 5
        $launcher.Refresh()
        if ($launcher.HasExited) {
            throw "The launcher exited early with code $($launcher.ExitCode)."
        }
        "launcher-$Role pid=$($launcher.Id)" | Set-Content -LiteralPath (Join-Path $logDir "launcher-$Role.log")
        Write-Host "The launcher remained running for role $Role"
    }
    finally {
        if (-not $launcher.HasExited) {
            Stop-Process -Id $launcher.Id -Force
            $launcher.WaitForExit()
        }
    }
}

# Every option the launcher passes must be known to the installed Moonlight. An unknown
# shortcut is added to each command, so Moonlight reads all options and then stops there.
function Test-LauncherCommands {
    param([Parameter(Mandatory = $true)][string]$InstallDir, [Parameter(Mandatory = $true)][string]$Role)
    $file = Join-Path $logDir "ui-test-$Role\stream-commands.txt"
    Assert-File $file
    $commands = @((Get-Content -LiteralPath $file -Raw) -replace "`r", '' -split "`n`n" | Where-Object { $_.Trim() })
    if ($commands.Count -lt 3) { throw 'The launcher wrote no stream commands.' }
    $moonlight = Join-Path $InstallDir 'client\Moonlight.exe'
    foreach ($command in $commands) {
        $arguments = @($command.Trim() -split "`n")
        $at = [Array]::IndexOf($arguments, '--hotkeys')
        if ($at -lt 0) { throw 'The launcher does not pass shortcuts.' }
        $arguments[$at + 1] += ';nosuchaction=F1'
        $line = ($arguments | ForEach-Object { "`"$_`"" }) -join ' '
        $errors = Join-Path $logDir 'stream-command.err'
        $process = Start-Process -FilePath $moonlight -ArgumentList $line -WorkingDirectory (Split-Path $moonlight) `
            -NoNewWindow -PassThru -RedirectStandardError $errors -RedirectStandardOutput (Join-Path $logDir 'stream-command.out')
        if (-not $process.WaitForExit(20000)) {
            $process.Kill()
            throw "Moonlight accepted an unknown shortcut: $line"
        }
        $message = (Get-Content -LiteralPath $errors -Raw)
        if ($message -notmatch 'Invalid --hotkeys' -or $message -notmatch 'nosuchaction') {
            throw "Moonlight did not understand the launcher command: $line`n$message"
        }
    }
    Write-Host "Moonlight understands all $($commands.Count) launcher commands for role $Role"
}

# Runs the installed helper programs the way the launcher starts them, without the
# streaming connection in between: both ends of each helper meet on loopback.
function Test-Helpers {
    param([Parameter(Mandatory = $true)][string]$InstallDir)
    $work = Join-Path $logDir 'helpers'
    $spool = Join-Path $work 'spool'
    $printed = Join-Path $work 'printed'
    $root = Join-Path $work 'root'
    New-Item -ItemType Directory -Force -Path $spool, $printed, $root | Out-Null
    $secret = Join-Path $work 'secret.txt'
    [IO.File]::WriteAllText($secret, "helper-secret`n")
    $running = @()
    $start = {
        param([string]$Name, [string]$Tool, [string]$Arguments)
        Start-Process -FilePath (Join-Path $InstallDir "tools\$Tool") -ArgumentList $Arguments `
            -RedirectStandardInput $secret -RedirectStandardOutput (Join-Path $work "$Name.out") `
            -RedirectStandardError (Join-Path $work "$Name.err") -WindowStyle Hidden -PassThru
    }
    try {
        $running += & $start 'print-client' 'SecondDeskPrintRelay.exe' "--client --bind 127.0.0.1:19100 --token-stdin --output-dir `"$printed`""
        $running += & $start 'print-host' 'SecondDeskPrintRelay.exe' "--host --spool-dir `"$spool`" --connect 127.0.0.1:19100 --token-stdin"
        $running += & $start 'webdav' 'SecondDeskWebDav.exe' "--root `"$root`" --user seconddesk --password-stdin --port 18090"
        # Build machines have no microphone. The helpers must keep waiting for one.
        $running += & $start 'mic-host' 'SecondDeskMicBridge.exe' '--host --bind 127.0.0.1:19200'
        $running += & $start 'mic-client' 'SecondDeskMicBridge.exe' '--client --connect 127.0.0.1:19200 --wait'
        Start-Sleep -Seconds 3

        # A name outside the system code page must work too.
        $job = Join-Path $spool ("R{0}port {1}.pdf" -f [char]0x00E9, [char]0x6587)
        $bytes = New-Object byte[] 3000017
        (New-Object Random 7).NextBytes($bytes)
        [Text.Encoding]::ASCII.GetBytes("%PDF-1.4`n").CopyTo($bytes, 0)
        [IO.File]::WriteAllBytes($job, $bytes)
        $expected = (Get-FileHash -LiteralPath $job -Algorithm SHA256).Hash
        for ($attempt = 0; $attempt -lt 100 -and (Test-Path -LiteralPath $job); ++$attempt) {
            Start-Sleep -Milliseconds 200
        }
        $received = @(Get-ChildItem -LiteralPath $printed -Filter '*.pdf')
        if ((Test-Path -LiteralPath $job) -or $received.Count -ne 1 -or
            (Get-FileHash -LiteralPath $received[0].FullName -Algorithm SHA256).Hash -ne $expected) {
            throw 'The print job did not arrive unchanged.'
        }

        $source = $received[0].FullName
        $url = 'http://127.0.0.1:18090/share'
        $download = Join-Path $work 'download.bin'
        & curl.exe --silent --show-error --fail --user seconddesk:helper-secret --upload-file $source "$url/upload.bin"
        if ($LASTEXITCODE -ne 0) { throw 'Uploading to the shared folder failed.' }
        & curl.exe --silent --show-error --fail --user seconddesk:helper-secret --output $download "$url/upload.bin"
        if ($LASTEXITCODE -ne 0 -or (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $expected) {
            throw 'Downloading from the shared folder failed.'
        }
        $refused = & curl.exe --silent --output NUL --write-out '%{http_code}' "$url/upload.bin"
        if ($refused -ne '401') { throw "The shared folder answered $refused without a password." }

        foreach ($process in $running) {
            $process.Refresh()
            if ($process.HasExited) {
                throw "$($process.StartInfo.FileName) helper $($process.Id) stopped by itself."
            }
        }
        Write-Host 'The installed print, shared folder, and microphone helpers work.'
    }
    finally {
        foreach ($process in $running) {
            if ($process -and -not $process.HasExited) {
                Stop-Process -Id $process.Id -Force
                $process.WaitForExit()
            }
        }
        Get-ChildItem -LiteralPath $work -Filter '*.err' | ForEach-Object {
            Write-Host "--- $($_.Name)"; Get-Content -LiteralPath $_.FullName | Write-Host
        }
        Remove-Item -LiteralPath $spool, $printed, $root -Recurse -Force -ErrorAction SilentlyContinue
    }
}

function Test-Role {
    param([Parameter(Mandatory = $true)][ValidateSet('workstation', 'client', 'host')][string]$Role)
    Write-Host "Testing silent install for role $Role"
    $installDir = Join-Path $env:ProgramFiles "SecondDeskSmoke\$Role"
    $setupLog = Join-Path $logDir "setup-$Role.log"
    $defaultConf = Join-Path $env:ProgramFiles 'Sunshine\config\sunshine.conf'
    $seededLines = @()
    if ($Role -eq 'workstation') {
        New-Item -ItemType Directory -Force -Path (Split-Path -Path $defaultConf -Parent) | Out-Null
        $seededLines = @('# SecondDesk smoke comment', 'sunshine_name = SecondDeskSmokeHost')
        [IO.File]::WriteAllText($defaultConf, ($seededLines -join "`r`n") + "`r`n", (New-Object Text.UTF8Encoding($false)))
    } elseif ($Role -eq 'host' -and (Test-Path -LiteralPath $defaultConf)) {
        Remove-Item -LiteralPath $defaultConf -Force
    }
    $arguments = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /ROLE=$Role /DIR=`"$installDir`" /LOG=`"$setupLog`""
    Invoke-Setup -FilePath $SetupPath -Arguments $arguments

    Assert-File (Join-Path $installDir 'SecondDeskLauncher.exe')
    foreach ($tool in 'SecondDeskWebDav.exe', 'SecondDeskPrintRelay.exe', 'SecondDeskMicBridge.exe',
        'SecondDeskDriverManager.exe', 'SecondDeskCurtain.exe') {
        Assert-File (Join-Path $installDir "tools\$tool")
    }
    if (Test-Path -LiteralPath (Join-Path $installDir 'tools\SecondDeskRemoteApp.exe')) {
        throw 'The RemoteApp diagnostic must not be installed as a product tool.'
    }

    if ($Role -ne 'host') {
        Test-Moonlight -InstallDir $installDir -Role $Role
    }
    elseif (Test-Path -LiteralPath (Join-Path $installDir 'client\Moonlight.exe')) {
        throw 'The Host role must not install Moonlight.'
    }

    if ($Role -ne 'client') {
        Assert-File (Join-Path $installDir 'host\sunshine\Sunshine-Windows-AMD64-installer.msi')
        if (-not (Get-Service -Name SunshineService -ErrorAction SilentlyContinue)) {
            throw 'SunshineService was not registered.'
        }
        $sunshineConf = Get-SunshineConfigPath
        Assert-SunshineSharingKeys -ConfigPath $sunshineConf -ExpectEnabled $true -RequiredLines $seededLines
        Write-Host "Verified productivity sharing keys in $sunshineConf for default role $Role"
        Wait-SunshineHttps -Role $Role

        if ($Role -eq 'host') {
            # Verify an upgrade with host_sharing checked preserves an explicit user override and custom lines.
            $overrideContent = @(
                '# User upgrade comment'
                'min_log_level = info'
                'productivity_drive = enabled'
                'productivity_print = enabled'
                'productivity_mic = disabled'
            ) -join "`r`n"
            [IO.File]::WriteAllText($sunshineConf, $overrideContent + "`r`n", (New-Object Text.UTF8Encoding($false)))
            $upgradeLog = Join-Path $logDir "setup-host-upgrade.log"
            $upgradeArgs = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /ROLE=host /DIR=`"$installDir`" /LOG=`"$upgradeLog`""
            Invoke-Setup -FilePath $SetupPath -Arguments $upgradeArgs
            $afterUpgrade = Get-Content -LiteralPath $sunshineConf -Raw -Encoding UTF8
            if ($afterUpgrade -notmatch '(?m)^\s*productivity_mic\s*=\s*disabled\s*$') {
                throw "Upgrade overrode user's explicit productivity_mic = disabled in $sunshineConf"
            }
            if (-not $afterUpgrade.Contains('# User upgrade comment') -or -not $afterUpgrade.Contains('min_log_level = info')) {
                throw "Upgrade dropped custom lines in $sunshineConf"
            }
            Wait-SunshineHttps -Role 'host-upgrade'
            Write-Host 'Verified upgrade preserved user sharing override and custom lines'
        }
    }
    else {
        if (Test-Path -LiteralPath (Join-Path $installDir 'host\sunshine\Sunshine-Windows-AMD64-installer.msi')) {
            throw 'The Client role must not install Sunshine.'
        }
        if (Get-Service -Name SunshineService -ErrorAction SilentlyContinue) {
            throw 'SunshineService exists during the Client role test.'
        }
    }

    Test-Launcher -InstallDir $installDir -Role $Role
    if ($Role -ne 'host') {
        Test-LauncherCommands -InstallDir $installDir -Role $Role
    }
    if ($Role -eq 'workstation') {
        Test-Helpers -InstallDir $installDir
    }

    $uninstaller = Join-Path $installDir 'unins000.exe'
    Assert-File $uninstaller
    $uninstallLog = Join-Path $logDir "uninstall-$Role.log"
    $uninstallArguments = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$uninstallLog`""
    Invoke-Setup -FilePath $uninstaller -Arguments $uninstallArguments

    for ($attempt = 0; $attempt -lt 30 -and (Test-Path -LiteralPath $uninstaller); ++$attempt) {
        Start-Sleep -Seconds 1
    }
    $remaining = @(Get-ChildItem -LiteralPath $installDir -Recurse -File -ErrorAction SilentlyContinue)
    if ($remaining.Count -ne 0) {
        $names = $remaining.FullName -join ', '
        throw "Silent uninstall left files for role ${Role}: $names"
    }
    if (Get-Service -Name SunshineService -ErrorAction SilentlyContinue) {
        throw "SunshineService remains after the $Role uninstall."
    }
    Write-Host "Silent uninstall removed the files and service for role $Role"
}

function Test-HostSharingDisabled {
    Write-Host 'Testing silent host install with host_sharing turned off'
    $installDir = Join-Path $env:ProgramFiles 'SecondDeskSmoke\host-no-sharing'
    $setupLog = Join-Path $logDir 'setup-host-no-sharing.log'
    $defaultConf = Join-Path $env:ProgramFiles 'Sunshine\config\sunshine.conf'
    New-Item -ItemType Directory -Force -Path (Split-Path -Path $defaultConf -Parent) | Out-Null
    $seeded = @('# Sharing disabled smoke test', 'sunshine_name = SharingOffHost')
    [IO.File]::WriteAllText($defaultConf, ($seeded -join "`r`n") + "`r`n", (New-Object Text.UTF8Encoding($false)))

    $arguments = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /ROLE=host /MERGETASKS=`"!host_sharing`" /DIR=`"$installDir`" /LOG=`"$setupLog`""
    Invoke-Setup -FilePath $SetupPath -Arguments $arguments

    if (-not (Get-Service -Name SunshineService -ErrorAction SilentlyContinue)) {
        throw 'SunshineService was not registered for host-no-sharing test.'
    }
    $sunshineConf = Get-SunshineConfigPath
    Assert-SunshineSharingKeys -ConfigPath $sunshineConf -ExpectEnabled $false -RequiredLines $seeded
    Wait-SunshineHttps -Role 'host-no-sharing'
    Write-Host "Verified host_sharing=off left $sunshineConf untouched and service reachable"

    $uninstaller = Join-Path $installDir 'unins000.exe'
    Assert-File $uninstaller
    $uninstallLog = Join-Path $logDir 'uninstall-host-no-sharing.log'
    Invoke-Setup -FilePath $uninstaller -Arguments "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$uninstallLog`""
    for ($attempt = 0; $attempt -lt 30 -and (Test-Path -LiteralPath $uninstaller); ++$attempt) {
        Start-Sleep -Seconds 1
    }
    if (Get-Service -Name SunshineService -ErrorAction SilentlyContinue) {
        throw 'SunshineService remains after host-no-sharing uninstall.'
    }
    if (Test-Path -LiteralPath $sunshineConf) {
        Remove-Item -LiteralPath $sunshineConf -Force -ErrorAction SilentlyContinue
    }
}

try {
    $SetupPath = (Resolve-Path -LiteralPath $SetupPath).Path
    foreach ($role in 'workstation', 'client', 'host') {
        Test-Role -Role $role
    }
    Test-HostSharingDisabled
    Write-Host 'All installer role tests passed.'
}
finally {
    $programDataLogs = Join-Path $env:ProgramData 'SecondDesk\logs'
    if (Test-Path -LiteralPath $programDataLogs) {
        Copy-Item -Path (Join-Path $programDataLogs '*') -Destination $logDir -Recurse -Force -ErrorAction Continue
    }
    Stop-Transcript | Out-Null
}
