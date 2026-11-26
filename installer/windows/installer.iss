; Inno Setup script for NAM Profiling Bridge (Windows 10 / 11, x64).
; Invoked by .github/workflows/windows.yml with /DAppExe=... /DCliExe=... /DAppVersion=... /DSuffix=...

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef Suffix
  #define Suffix ""
#endif

[Setup]
AppId={{6F2C1B7E-3E54-4F0B-9B9A-7C1D2B8E4A11}
AppName=NAM Profiling Bridge
AppVersion={#AppVersion}
AppPublisher=NAM Profiling Bridge
DefaultDirName={autopf}\NAM Profiling Bridge
DefaultGroupName=NAM Profiling Bridge
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=..\..\dist
OutputBaseFilename=NAM-Profiling-Bridge-{#AppVersion}-Windows-x64{#Suffix}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=NAM Profiling Bridge
PrivilegesRequiredOverridesAllowed=dialog

[Files]
Source: "{#AppExe}"; DestDir: "{app}"; DestName: "NAM Profiling Bridge.exe"; Flags: ignoreversion
Source: "{#CliExe}"; DestDir: "{app}"; DestName: "npb.exe"; Flags: ignoreversion
Source: "..\..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{group}\NAM Profiling Bridge"; Filename: "{app}\NAM Profiling Bridge.exe"
Name: "{group}\Uninstall NAM Profiling Bridge"; Filename: "{uninstallexe}"
Name: "{autodesktop}\NAM Profiling Bridge"; Filename: "{app}\NAM Profiling Bridge.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Run]
Filename: "{app}\NAM Profiling Bridge.exe"; Description: "Launch NAM Profiling Bridge"; Flags: nowait postinstall skipifsilent
