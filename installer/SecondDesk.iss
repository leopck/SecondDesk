; SecondDesk unified Windows installer (Inno Setup 6)
;
; Roles:
;   Workstation (Client + Host)  - Moonlight client, Sunshine host service, tools
;   Client Only                  - Moonlight client, tools
;   Host Only                    - Sunshine host service, tools
;
; The launcher and plugins are built for Windows. Stage release payload files
; under dist/windows/ before compiling:
;   dist/windows/SecondDeskLauncher.exe
;   dist/windows/plugins/SecondDesk*.exe
;   dist/windows/moonlight/x64/*        (Moonlight client, no portable.dat)
;   dist/windows/moonlight/arm64/*      (Moonlight client, no portable.dat)
;   dist/windows/sunshine/Sunshine-Windows-AMD64-installer.msi
;   dist/windows/sunshine/Sunshine-Windows-ARM64-installer.msi
;
; The Sunshine MSI registers and starts SunshineService as a LocalSystem
; service. The launcher and Moonlight client remain per-user session programs.
; Phase 3 driver add-ons are optional, separate third-party works installed via
; SecondDeskDriverManager in GPLv3 mere-aggregate mode.

#ifndef MyAppVersion
  #define MyAppVersion "0.2.0-rc7"
#endif

; Default payload path is resolved against the script directory so compilation
; works from any current working directory.
#ifndef PayloadDir
  #define PayloadDir SourcePath + "\..\dist\windows"
#endif

#if !FileExists(PayloadDir + "\SecondDeskLauncher.exe")
  #error "Missing payload: dist/windows/SecondDeskLauncher.exe"
#endif
#if !FileExists(PayloadDir + "\plugins\SecondDeskWebDav.exe")
  #error "Missing payload: dist/windows/plugins/SecondDeskWebDav.exe"
#endif
#if !FileExists(PayloadDir + "\plugins\SecondDeskPrintRelay.exe")
  #error "Missing payload: dist/windows/plugins/SecondDeskPrintRelay.exe"
#endif
#if !FileExists(PayloadDir + "\plugins\SecondDeskMicBridge.exe")
  #error "Missing payload: dist/windows/plugins/SecondDeskMicBridge.exe"
#endif
#if !FileExists(PayloadDir + "\plugins\SecondDeskDriverManager.exe")
  #error "Missing payload: dist/windows/plugins/SecondDeskDriverManager.exe"
#endif
#if !FileExists(PayloadDir + "\plugins\SecondDeskCurtain.exe")
  #error "Missing payload: dist/windows/plugins/SecondDeskCurtain.exe"
#endif
#if !FileExists(PayloadDir + "\moonlight\x64\Moonlight.exe")
  #error "Missing payload: dist/windows/moonlight/x64/Moonlight.exe"
#endif
#if !FileExists(PayloadDir + "\moonlight\arm64\Moonlight.exe")
  #error "Missing payload: dist/windows/moonlight/arm64/Moonlight.exe"
#endif
#if !FileExists(PayloadDir + "\sunshine\Sunshine-Windows-AMD64-installer.msi")
  #error "Missing payload: dist/windows/sunshine/Sunshine-Windows-AMD64-installer.msi"
#endif
#if !FileExists(PayloadDir + "\sunshine\Sunshine-Windows-ARM64-installer.msi")
  #error "Missing payload: dist/windows/sunshine/Sunshine-Windows-ARM64-installer.msi"
#endif

[Setup]
AppId={{7E9C2C6D-5E4A-4B8B-9B35-9A7D2F0B5A4C}
AppName=SecondDesk
AppVersion={#MyAppVersion}
AppVerName=SecondDesk {#MyAppVersion}
AppPublisher=SecondDesk (leopck)
AppPublisherURL=https://github.com/leopck/SecondDesk
AppSupportURL=https://github.com/leopck/SecondDesk/issues
AppUpdatesURL=https://github.com/leopck/SecondDesk/releases
AppCopyright=GPLv3 - Based on Sunshine (LizardByte) and Moonlight (Moonlight Game Streaming Project)
VersionInfoVersion=0.2.0.0
VersionInfoDescription=SecondDesk Unified Installer
VersionInfoCompany=SecondDesk (GPLv3)
VersionInfoCopyright=GPLv3 - Based on Sunshine and Moonlight
DefaultDirName={autopf}\SecondDesk
DefaultGroupName=SecondDesk
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
InfoBeforeFile=..\NOTICE
InfoAfterFile=..\CREDITS.md
OutputDir=Output
OutputBaseFilename=SecondDesk-Setup-{#MyAppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible arm64
ArchitecturesInstallIn64BitMode=x64compatible arm64
PrivilegesRequired=admin
ChangesAssociations=no
CloseApplications=yes
RestartApplications=no
UninstallDisplayName=SecondDesk
UninstallDisplayIcon={app}\SecondDeskLauncher.exe
SetupLogging=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"
Name: "host_sharing"; Description: "Let approved devices share a folder, printer, or microphone with this PC"; GroupDescription: "Remote PC sharing (Host):"; Check: RoleIncludesHost
Name: "webclient_http"; Description: "Allow Windows to mount shared folders over local HTTP (sets WebClient BasicAuthLevel=2 on this host PC; restored on uninstall)"; GroupDescription: "Remote PC sharing (Host):"; Flags: unchecked; Check: RoleIncludesHost
Name: "drivers"; Description: "Open driver manager for optional Phase 3 driver add-ons (third-party, mere aggregate)"; GroupDescription: "Optional Phase 3 driver add-ons:"; Flags: unchecked
Name: "drivers\sudovda"; Description: "Show SudoVDA notice only; download the official installer yourself (Host Only or Workstation)"; Flags: unchecked
Name: "drivers\usbipd"; Description: "Show usbipd-win notice only; download the official installer yourself (Client Only)"; Flags: unchecked
Name: "drivers\usbipwin2"; Description: "Show usbip-win2 notice only; download the official installer yourself (Host Only)"; Flags: unchecked
Name: "drivers\winfsp"; Description: "Show WinFsp notice only; download the official installer yourself (Client Only or Workstation)"; Flags: unchecked

[InstallDelete]
; Never enable Moonlight's current-directory settings under Program Files.
Type: files; Name: "{app}\client\portable.dat"

[Files]
; Launcher, plugin tools, and legal notices install for every role.
Source: "{#PayloadDir}\SecondDeskLauncher.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\plugins\SecondDeskWebDav.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#PayloadDir}\plugins\SecondDeskPrintRelay.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#PayloadDir}\plugins\SecondDeskMicBridge.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#PayloadDir}\plugins\SecondDeskDriverManager.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "{#PayloadDir}\plugins\SecondDeskCurtain.exe"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}\licenses"; DestName: "LICENSE"; Flags: ignoreversion
Source: "..\NOTICE"; DestDir: "{app}\licenses"; DestName: "NOTICE"; Flags: ignoreversion
Source: "..\CREDITS.md"; DestDir: "{app}\licenses"; DestName: "CREDITS.md"; Flags: ignoreversion

; Client role: stage both architectures and install only the matching client.
Source: "{#PayloadDir}\moonlight\x64\*"; DestDir: "{app}\client"; Flags: ignoreversion recursesubdirs createallsubdirs; Check: X64ClientArchitecture
Source: "{#PayloadDir}\moonlight\arm64\*"; DestDir: "{app}\client"; Flags: ignoreversion recursesubdirs createallsubdirs; Check: Arm64ClientArchitecture

; Host role: Sunshine MSI payload. The MSI's deferred custom actions register
; and start the isolated LocalSystem service "SunshineService".
Source: "{#PayloadDir}\sunshine\Sunshine-Windows-AMD64-installer.msi"; DestDir: "{app}\host\sunshine"; Flags: ignoreversion; Check: RoleIncludesHost
Source: "{#PayloadDir}\sunshine\Sunshine-Windows-ARM64-installer.msi"; DestDir: "{app}\host\sunshine"; Flags: ignoreversion; Check: RoleIncludesHost

[Icons]
Name: "{group}\SecondDesk"; Filename: "{app}\SecondDeskLauncher.exe"; Comment: "SecondDesk Unified Launcher"
Name: "{group}\Moonlight Client"; Filename: "{app}\client\Moonlight.exe"; Comment: "Moonlight Game Streaming client"; Check: ClientExecutablePresent
Name: "{group}\Sunshine Host Web UI"; Filename: "https://127.0.0.1:47990"; Comment: "Local Sunshine host web interface"; Check: RoleIncludesHost
Name: "{autodesktop}\SecondDesk"; Filename: "{app}\SecondDeskLauncher.exe"; Comment: "SecondDesk Unified Launcher"; Tasks: desktopicon

[Registry]
Root: HKLM; Subkey: "Software\SecondDesk"; ValueType: string; ValueName: "InstallDir"; ValueData: "{app}"; Flags: uninsdeletekey
Root: HKLM; Subkey: "Software\SecondDesk"; ValueType: string; ValueName: "Version"; ValueData: "{#MyAppVersion}"; Flags: uninsdeletekey

[Run]
Filename: "{app}\SecondDeskLauncher.exe"; Description: "Launch SecondDesk"; Flags: nowait postinstall skipifsilent

[Code]
var
  RolePage: TInputOptionWizardPage;

function ParseRoleParam(const Value: String): String;
var
  V: String;
begin
  V := Lowercase(Trim(Value));
  if (V = 'client') or (V = 'client-only') or (V = 'clientonly') then
    Result := 'client'
  else if (V = 'host') or (V = 'host-only') or (V = 'hostonly') then
    Result := 'host'
  else
    Result := 'workstation';
end;

function RoleParamPresent(): Boolean;
begin
  Result := ExpandConstant('{param:ROLE|__none__}') <> '__none__';
end;

function SelectedRoleValue(): String;
var
  StoredRole: String;
begin
  if RoleParamPresent() then
  begin
    Result := ParseRoleParam(ExpandConstant('{param:ROLE|workstation}'));
    Exit;
  end;
  if RolePage <> nil then
  begin
    if RolePage.Values[1] then
    begin
      Result := 'client';
      Exit;
    end;
    if RolePage.Values[2] then
    begin
      Result := 'host';
      Exit;
    end;
  end;
  if RegQueryStringValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'Role', StoredRole) then
  begin
    Result := ParseRoleParam(StoredRole);
    Exit;
  end;
  Result := 'workstation';
end;

function RoleIncludesClient(): Boolean;
begin
  Result := SelectedRoleValue() <> 'host';
end;

function RoleIncludesHost(): Boolean;
begin
  Result := SelectedRoleValue() <> 'client';
end;

function ClientExecutablePresent(): Boolean;
begin
  Result := RoleIncludesClient() and FileExists(ExpandConstant('{app}\client\Moonlight.exe'));
end;

function IsArm64Machine(): Boolean;
var
  Arch: String;
begin
  Arch := GetEnv('PROCESSOR_ARCHITEW6432');
  if Arch = '' then
    Arch := GetEnv('PROCESSOR_ARCHITECTURE');
  Result := Pos('ARM64', Uppercase(Arch)) > 0;
end;

function X64ClientArchitecture(): Boolean;
begin
  Result := RoleIncludesClient() and not IsArm64Machine();
end;

function Arm64ClientArchitecture(): Boolean;
begin
  Result := RoleIncludesClient() and IsArm64Machine();
end;

procedure InitializeWizard();
begin
  RolePage := CreateInputOptionPage(wpSelectDir,
    'Installation Role',
    'Choose how this PC will be used.',
    'SecondDesk keeps the privileged Sunshine host service (LocalSystem) isolated from the unprivileged Moonlight client and launcher. Client Only installs the Moonlight client. Host Only installs the Sunshine host service. Workstation installs both.',
    True, False);
  RolePage.Add('Workstation (Client + Host)');
  RolePage.Add('Client Only');
  RolePage.Add('Host Only');
  if RoleParamPresent() then
  begin
    if ParseRoleParam(ExpandConstant('{param:ROLE|workstation}')) = 'client' then
      RolePage.Values[1] := True
    else if ParseRoleParam(ExpandConstant('{param:ROLE|workstation}')) = 'host' then
      RolePage.Values[2] := True
    else
      RolePage.Values[0] := True;
  end
  else
  begin
    RolePage.Values[0] := True;
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if RolePage <> nil then
  begin
    if (PageID = RolePage.ID) and RoleParamPresent() then
      Result := True;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if RolePage <> nil then
  begin
    if CurPageID = RolePage.ID then
      Log('SecondDesk: selected role is ' + SelectedRoleValue());
  end;
end;

procedure InstallSunshineHost();
var
  MsiPath, LogDir, LogFile, Params: String;
  ResultCode: Integer;
begin
  if not RoleIncludesHost() then
    Exit;
  if IsArm64Machine() then
    MsiPath := ExpandConstant('{app}\host\sunshine\Sunshine-Windows-ARM64-installer.msi')
  else
    MsiPath := ExpandConstant('{app}\host\sunshine\Sunshine-Windows-AMD64-installer.msi');
  if not FileExists(MsiPath) then
  begin
    Log('SecondDesk: Sunshine host MSI not found: ' + MsiPath);
    RaiseException('The Sunshine host installer payload was not found: ' + MsiPath);
  end;
  LogDir := ExpandConstant('{commonappdata}\SecondDesk\logs');
  ForceDirectories(LogDir);
  LogFile := LogDir + '\sunshine-msi-install.log';
  Params := '/i "' + MsiPath + '" /qn /norestart /l*v "' + LogFile + '"';
  Log('SecondDesk: installing isolated Sunshine LocalSystem service via ' + MsiPath);
  if not Exec(ExpandConstant('{sys}\msiexec.exe'), Params, '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    RaiseException('Could not start the Sunshine host installer.');
  if ResultCode <> 0 then
  begin
    Log('SecondDesk: Sunshine host installer failed with code ' + IntToStr(ResultCode));
    RaiseException('The Sunshine host installer returned code ' + IntToStr(ResultCode) + '. See log: ' + LogFile);
  end;
end;

function RoleAllowsDriver(const DriverId: String; const Role: String): Boolean;
begin
  if DriverId = 'sudovda' then
    Result := (Role = 'host') or (Role = 'workstation')
  else if DriverId = 'usbipd-win' then
    Result := (Role = 'client')
  else if DriverId = 'usbip-win2' then
    Result := (Role = 'host')
  else if DriverId = 'winfsp' then
    Result := (Role = 'client') or (Role = 'workstation')
  else
    Result := False;
end;

procedure RunDriverManagerNotice(const ExePath, Role, DriverId: String);
var
  Params: String;
  ResultCode: Integer;
begin
  Params := '--mere-aggregate --role ' + Role;
  if DriverId <> '' then
    Params := Params + ' --select ' + DriverId;
  Log('SecondDesk: launching driver manager: ' + Params);
  if (not Exec(ExePath, Params, ExpandConstant('{app}\tools'), SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode)) or (ResultCode <> 0) then
    MsgBox('SecondDeskDriverManager returned code ' + IntToStr(ResultCode) + '.' + #13#10 +
      'Third-party drivers are separate works with their own licenses and source offers.',
      mbInformation, MB_OK);
end;

procedure RunDriverAddons();
var
  ExePath, Role, Skipped: String;
  AnySelected, Launched, GroupSelected: Boolean;
begin
  AnySelected := WizardIsTaskSelected('drivers') or
    WizardIsTaskSelected('drivers\sudovda') or
    WizardIsTaskSelected('drivers\usbipd') or
    WizardIsTaskSelected('drivers\usbipwin2') or
    WizardIsTaskSelected('drivers\winfsp');
  if not AnySelected then
    Exit;
  ExePath := ExpandConstant('{app}\tools\SecondDeskDriverManager.exe');
  if not FileExists(ExePath) then
  begin
    MsgBox('SecondDeskDriverManager.exe was not found in the tools folder.', mbError, MB_OK);
    Exit;
  end;
  Role := SelectedRoleValue();
  GroupSelected := WizardIsTaskSelected('drivers');
  Launched := False;
  Skipped := '';
  if WizardIsTaskSelected('drivers\sudovda') then
  begin
    if RoleAllowsDriver('sudovda', Role) then
    begin
      RunDriverManagerNotice(ExePath, Role, 'sudovda');
      Launched := True;
    end
    else
      Skipped := Skipped + ' sudovda';
  end;
  if WizardIsTaskSelected('drivers\usbipd') then
  begin
    if RoleAllowsDriver('usbipd-win', Role) then
    begin
      RunDriverManagerNotice(ExePath, Role, 'usbipd-win');
      Launched := True;
    end
    else
      Skipped := Skipped + ' usbipd-win';
  end;
  if WizardIsTaskSelected('drivers\usbipwin2') then
  begin
    if RoleAllowsDriver('usbip-win2', Role) then
    begin
      RunDriverManagerNotice(ExePath, Role, 'usbip-win2');
      Launched := True;
    end
    else
      Skipped := Skipped + ' usbip-win2';
  end;
  if WizardIsTaskSelected('drivers\winfsp') then
  begin
    if RoleAllowsDriver('winfsp', Role) then
    begin
      RunDriverManagerNotice(ExePath, Role, 'winfsp');
      Launched := True;
    end
    else
      Skipped := Skipped + ' winfsp';
  end;
  if Skipped <> '' then
  begin
    Log('SecondDesk: skipping driver add-ons not allowed on role ' + Role + ':' + Skipped);
    if not WizardSilent() then
      MsgBox('These driver add-ons are not allowed on role ' + Role + ':' + Skipped + #13#10 +
        'Run SecondDeskDriverManager with the matching role to install them later.',
        mbInformation, MB_OK);
  end;
  if not Launched then
  begin
    if GroupSelected or (Skipped <> '') then
      RunDriverManagerNotice(ExePath, Role, '');
  end;
end;

procedure UninstallSunshineHost();
var
  MsiPath, Params, LogDir, LogFile: String;
  ResultCode: Integer;
begin
  if not RoleIncludesHost() then
    Exit;
  if IsArm64Machine() then
    MsiPath := ExpandConstant('{app}\host\sunshine\Sunshine-Windows-ARM64-installer.msi')
  else
    MsiPath := ExpandConstant('{app}\host\sunshine\Sunshine-Windows-AMD64-installer.msi');
  if not FileExists(MsiPath) then
    RaiseException('Cannot uninstall Sunshine because its MSI is missing: ' + MsiPath);
  LogDir := ExpandConstant('{commonappdata}\SecondDesk\logs');
  ForceDirectories(LogDir);
  LogFile := LogDir + '\sunshine-msi-uninstall.log';
  Params := '/x "' + MsiPath + '" /qn /norestart /l*v "' + LogFile + '"';
  Log('SecondDesk: removing bundled Sunshine host MSI: ' + MsiPath);
  if not Exec(ExpandConstant('{sys}\msiexec.exe'), Params, '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    RaiseException('Could not start the Sunshine host uninstaller.');
  if ResultCode <> 0 then
    RaiseException('The Sunshine host uninstaller returned code ' + IntToStr(ResultCode) + '. See log: ' + LogFile);
end;

procedure ConfigureHostSharing();
var
  LauncherPath: String;
  ResultCode: Integer;
begin
  if (not RoleIncludesHost()) or (not WizardIsTaskSelected('host_sharing')) then
    Exit;
  LauncherPath := ExpandConstant('{app}\SecondDeskLauncher.exe');
  if not FileExists(LauncherPath) then
    RaiseException('Cannot configure host sharing because SecondDeskLauncher.exe is missing.');
  Log('SecondDesk: enabling productivity_drive, productivity_print, and productivity_mic in sunshine.conf if unset');
  if not Exec(LauncherPath, '--enable-host-sharing', ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    RaiseException('Could not start SecondDeskLauncher to update host sharing settings.');
  if ResultCode <> 0 then
    RaiseException('Enabling host sharing in sunshine.conf failed with code ' + IntToStr(ResultCode) + '.');
end;

procedure ConfigureWebClientBasicAuth();
var
  OldValue: Cardinal;
  Existed: Boolean;
begin
  if (not RoleIncludesHost()) or (not WizardIsTaskSelected('webclient_http')) then
    Exit;
  Existed := RegQueryDWordValue(HKEY_LOCAL_MACHINE,
    'SYSTEM\CurrentControlSet\Services\WebClient\Parameters', 'BasicAuthLevel', OldValue);
  RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthModified', 1);
  if Existed then
  begin
    RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthExisted', 1);
    RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthOldValue', OldValue);
    Log('SecondDesk: saved previous WebClient BasicAuthLevel=' + IntToStr(OldValue));
  end
  else
  begin
    RegWriteDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthExisted', 0);
    Log('SecondDesk: WebClient BasicAuthLevel was not previously set');
  end;
  if not RegWriteDWordValue(HKEY_LOCAL_MACHINE,
    'SYSTEM\CurrentControlSet\Services\WebClient\Parameters', 'BasicAuthLevel', 2) then
    Log('SecondDesk: warning - could not set WebClient BasicAuthLevel=2')
  else
    Log('SecondDesk: set WebClient BasicAuthLevel=2 for local HTTP shared folder mounting');
end;

procedure RestoreWebClientBasicAuth();
var
  Modified, Existed, OldValue: Cardinal;
begin
  if not RegQueryDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthModified', Modified) then
    Exit;
  if Modified <> 1 then
    Exit;
  if RegQueryDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthExisted', Existed) and
     (Existed = 1) and
     RegQueryDWordValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'WebClientBasicAuthOldValue', OldValue) then
  begin
    RegWriteDWordValue(HKEY_LOCAL_MACHINE,
      'SYSTEM\CurrentControlSet\Services\WebClient\Parameters', 'BasicAuthLevel', OldValue);
    Log('SecondDesk: restored previous WebClient BasicAuthLevel=' + IntToStr(OldValue));
  end
  else
  begin
    RegDeleteValue(HKEY_LOCAL_MACHINE,
      'SYSTEM\CurrentControlSet\Services\WebClient\Parameters', 'BasicAuthLevel');
    Log('SecondDesk: removed WebClient BasicAuthLevel added during installation');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    RegWriteStringValue(HKEY_LOCAL_MACHINE, 'Software\SecondDesk', 'Role', SelectedRoleValue());
    InstallSunshineHost();
    ConfigureHostSharing();
    ConfigureWebClientBasicAuth();
    RunDriverAddons();
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    RestoreWebClientBasicAuth();
    UninstallSunshineHost();
  end;
end;
