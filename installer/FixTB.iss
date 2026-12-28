; FixTB Per-User Installer (Inno Setup 6)
; MIT License - No administrator rights required.

#define MyAppName "FixTB"
#define MyAppVersion "0.1.0"
#define MyAppPublisher "Zykrave"
#define MyAppURL "https://github.com/Zykrave/FixTB"
#define MyAppExeName "FixTB.exe"

[Setup]
AppId={{8D6E1B42-3C7A-4F90-9A15-6E4B7C2D10F8}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={localappdata}\Programs\FixTB
DisableDirPage=no
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\LICENSE
SetupIconFile=..\build\icons\fixtb_app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
OutputDir=..\dist
OutputBaseFilename=FixTB-Setup-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autoupdate"; Description: "Check for and install updates automatically"; GroupDescription: "Additional options:"
Name: "startup"; Description: "Start FixTB with Windows"; GroupDescription: "Additional options:"; Flags: unchecked
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional options:"; Flags: unchecked

[Files]
Source: "..\build\src\app\Release\FixTB.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Uses the exact same HKCU Run entry and --startup flag as FixTB.exe so they never disagree.
; Never modifies the startup entry during a silent update.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FixTB"; ValueData: """{app}\{#MyAppExeName}"" --startup"; Tasks: startup; Check: not IsSilentUpdate; Flags: uninsdeletevalue

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Check: not IsSilentUpdate; Flags: postinstall skipifsilent nowait

[Code]
function IsSilentUpdate: Boolean;
begin
  Result := (ExpandConstant('{param:SILENTUPDATE|0}') = '1');
end;

procedure CloseRunningFixTB(ExePath: string);
var
  ResultCode: Integer;
begin
  if FileExists(ExePath) then
  begin
    Exec(ExePath, '--exit', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Sleep(300);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ExistingExe: string;
begin
  Result := '';
  ExistingExe := ExpandConstant('{app}\{#MyAppExeName}');
  // Only closes FixTB.exe — never closes or restarts explorer.exe during install/upgrade.
  CloseRunningFixTB(ExistingExe);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  DataDir: string;
  IniPath: string;
begin
  if (CurStep = ssPostInstall) and (not IsSilentUpdate) then
  begin
    DataDir := ExpandConstant('{localappdata}\FixTB');
    IniPath := DataDir + '\settings.ini';
    // Only seed AutoUpdateEnabled on a fresh install (never overwrite existing user settings).
    if not FileExists(IniPath) then
    begin
      ForceDirectories(DataDir);
      if WizardIsTaskSelected('autoupdate') then
        SetIniString('FixTB', 'AutoUpdateEnabled', '1', IniPath)
      else
        SetIniString('FixTB', 'AutoUpdateEnabled', '0', IniPath);
    end;
  end;
end;

function AnyDllLocked(TapDir: string): Boolean;
var
  FindRec: TFindRec;
begin
  Result := False;
  if not DirExists(TapDir) then
    Exit;
  if FindFirst(TapDir + '\*.dll', FindRec) then
  begin
    try
      repeat
        if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) = 0 then
        begin
          if not DeleteFile(TapDir + '\' + FindRec.Name) then
          begin
            Result := True;
          end;
        end;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;
end;

procedure CleanupTapDlls;
var
  TapDir: string;
  ResultCode: Integer;
begin
  TapDir := ExpandConstant('{localappdata}\FixTB\tap');
  if not DirExists(TapDir) then
    Exit;

  if AnyDllLocked(TapDir) then
  begin
    if MsgBox(
      'FixTB''s helper DLL is still loaded by Windows Explorer.'#13#10#13#10 +
      'Would you like to restart Windows Explorer now to remove it immediately? ' +
      '(No administrator rights are required.)'#13#10#13#10 +
      'Note: Removing a locked file automatically on the next reboot requires administrator rights. ' +
      'If you choose No, the file will remain in %LOCALAPPDATA%\FixTB\tap until you sign out or restart Explorer.',
      mbConfirmation, MB_YESNO) = IDYES then
    begin
      Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM explorer.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
      Sleep(800);
      AnyDllLocked(TapDir);
      Exec(ExpandConstant('{win}\explorer.exe'), '', '', SW_SHOWNORMAL, ewNoWait, ResultCode);
      Sleep(500);
    end;
  end;

  RemoveDir(TapDir);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: string;
begin
  if CurUninstallStep = usUninstall then
  begin
    // Close FixTB cleanly first so the normal taskbar is restored.
    CloseRunningFixTB(ExpandConstant('{app}\{#MyAppExeName}'));
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    // Always remove the startup entry and extracted DLLs.
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'FixTB');
    CleanupTapDlls;

    DataDir := ExpandConstant('{localappdata}\FixTB');
    if DirExists(DataDir) then
    begin
      if MsgBox(
        'Do you also want to delete FixTB settings and logs?'#13#10#13#10 +
        'Choose No (default) to keep your settings in %LOCALAPPDATA%\FixTB.',
        mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        DeleteFile(DataDir + '\settings.ini');
        DeleteFile(DataDir + '\fixtb.log');
        DeleteFile(DataDir + '\fixtb.log.old');
        DeleteFile(DataDir + '\fixtb-tap.log');
        DeleteFile(DataDir + '\fixtb-tap.log.old');
        RemoveDir(DataDir);
      end;
    end;
  end;
end;
