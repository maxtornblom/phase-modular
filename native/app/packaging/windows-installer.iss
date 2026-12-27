; The Windows installer (Inno Setup 6). Pack the program with windeployqt into a folder first, then:
;   iscc /DAppVersion=0.4.3 /DSourceDir=C:\path\to\packed-folder /O<output folder> windows-installer.iss
; Installs for the current user, so no administrator password. Uninstalling leaves the user's settings and saved racks.
#ifndef AppVersion
  #error Pass /DAppVersion=x.y.z
#endif
#ifndef SourceDir
  #error Pass /DSourceDir=folder with phase.exe and its files
#endif

[Setup]
; never change AppId: it is how a newer installer finds and replaces the old version
AppId={{6E0C5B52-3B0E-4C0B-9A55-7D1B0F2C8A41}
AppName=PHASE
AppVersion={#AppVersion}
AppVerName=PHASE {#AppVersion}
AppPublisher=PHASE
AppPublisherURL=https://maxtornblom.github.io/phase-modular/
AppSupportURL=https://github.com/maxtornblom/phase-modular/issues
AppUpdatesURL=https://github.com/maxtornblom/phase-modular/releases
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\PHASE
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=yes
RestartApplications=no
SetupIconFile=phase.ico
UninstallDisplayIcon={app}\phase.exe
UninstallDisplayName=PHASE
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=PHASE-Setup

[Tasks]
Name: desktopicon; Description: "Put a shortcut on the desktop"; Flags: unchecked

[InstallDelete]
; parts of an older version that the new one may no longer have
Type: filesandordirs; Name: "{app}\qml"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\PHASE"; Filename: "{app}\phase.exe"
Name: "{autodesktop}\PHASE"; Filename: "{app}\phase.exe"; Tasks: desktopicon

; (after an update from inside PHASE, /relaunch below starts it again instead)
[Run]
Filename: "{app}\phase.exe"; Description: "Start PHASE"; Flags: nowait postinstall skipifsilent

[Code]
// PHASE's own updater runs this silently with /relaunch=<folder of phase.exe>: wait until PHASE has closed, keep a copy of the
// old version, install, see that the new version starts, and open PHASE again. When any of it fails the old version goes back first.
var
  Relaunch: String;
  Done, Kept: Boolean;

function SetErrorMode(Mode: Cardinal): Cardinal; external 'SetErrorMode@kernel32.dll stdcall';
function SetEnvironmentVariable(Name, Value: String): Boolean; external 'SetEnvironmentVariableW@kernel32.dll stdcall';

function Backup: String;
begin
  Result := ExpandConstant('{app}') + '.phase-update-old';
end;

// beside the copy, and only there when the copy is whole
function BackupMark: String;
begin
  Result := Backup + '.txt';
end;

function CopyFolder(Source, Dest: String): Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{sys}\robocopy.exe'), '"' + Source + '" "' + Dest + '" /MIR /R:3 /W:1 /NJH /NJS /NP /NFL /NDL', '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code < 8);
end;

procedure DropBackup;
begin
  DeleteFile(BackupMark);
  DelTree(Backup, True, True, True);
end;

function InitializeSetup: Boolean;
var
  I: Integer;
begin
  Result := True;
  Relaunch := RemoveBackslashUnlessRoot(ExpandConstant('{param:relaunch|}'));
  if Relaunch = '' then Exit;
  CreateMutex('PHASE-setup-ready');
  for I := 1 to 60 do
  begin
    if not CheckForMutexes('PHASE-running') then Exit;
    Sleep(500);
  end;
  Result := False;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if (Relaunch = '') or not DirExists(ExpandConstant('{app}')) then Exit;
  // (a whole copy that is still there is from an update that was cut off: it is the good one, keep it)
  Kept := FileExists(BackupMark) and FileExists(Backup + '\phase.exe');
  if Kept then Exit;
  Kept := CopyFolder(ExpandConstant('{app}'), Backup) and SaveStringToFile(BackupMark, 'The version of PHASE before the update.', False);
  if not Kept then
  begin
    DropBackup;
    Result := 'The version you have could not be kept safe first, so nothing was changed.';
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  if Relaunch = '' then
    Done := True
  else
  begin
    SetErrorMode($8003);   // (no Windows message box about a missing file: it would wait for a click)
    Done := Exec(ExpandConstant('{app}\phase.exe'), '--selftest', ExpandConstant('{app}'), SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
  end;
  if Done and FileExists(BackupMark) then DropBackup;
end;

procedure DeinitializeSetup;
var
  Code: Integer;
begin
  if Kept and not Done then
    if CopyFolder(Backup, ExpandConstant('{app}')) then DropBackup;
  if (Relaunch <> '') and FileExists(Relaunch + '\phase.exe') and not CheckForMutexes('PHASE-running') then
  begin
    SetEnvironmentVariable('PHASE_UPDATED', '1');
    Exec(Relaunch + '\phase.exe', '', Relaunch, SW_SHOWNORMAL, ewNoWait, Code);
  end;
end;
