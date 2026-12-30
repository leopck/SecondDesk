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

function Test-Role {
    param([Parameter(Mandatory = $true)][ValidateSet('workstation', 'client', 'host')][string]$Role)
    Write-Host "Testing silent install for role $Role"
    $installDir = Join-Path $env:ProgramFiles "SecondDeskSmoke\$Role"
    $setupLog = Join-Path $logDir "setup-$Role.log"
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
        Wait-SunshineHttps -Role $Role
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

try {
    $SetupPath = (Resolve-Path -LiteralPath $SetupPath).Path
    foreach ($role in 'workstation', 'client', 'host') {
        Test-Role -Role $role
    }
    Write-Host 'All installer role tests passed.'
}
finally {
    $programDataLogs = Join-Path $env:ProgramData 'SecondDesk\logs'
    if (Test-Path -LiteralPath $programDataLogs) {
        Copy-Item -Path (Join-Path $programDataLogs '*') -Destination $logDir -Recurse -Force -ErrorAction Continue
    }
    Stop-Transcript | Out-Null
}
