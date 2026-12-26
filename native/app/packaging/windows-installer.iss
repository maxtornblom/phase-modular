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

[Run]
Filename: "{app}\phase.exe"; Description: "Start PHASE"; Flags: nowait postinstall skipifsilent
