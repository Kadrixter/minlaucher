#define MyAppName "Minlaucher"
#ifndef MyAppVersion
  #define MyAppVersion "1.1.0"
#endif
#define MyAppPublisher "Kadrixter"
#define MyAppExeName "MiniLauncher.exe"

[Setup]
AppId={{A84A153B-AE6D-4BEC-B3D7-64E27105E823}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
; Instalacja dla bieżącego użytkownika (bez UAC), żeby automatyczne
; aktualizacje mogły instalować się po cichu.
PrivilegesRequired=lowest
DefaultDirName={autopf}\Minlaucher
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\{#MyAppExeName}
SetupIconFile=..\assets\minlaucher.ico
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=MiniLauncher-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Utwórz skrót na pulpicie"; GroupDescription: "Dodatkowe skróty:"

[Files]
Source: "..\dist\windows\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Minlaucher"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\Minlaucher"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Uruchom Minlaucher"; Flags: postinstall nowait skipifsilent
; Cicha instalacja = automatyczna aktualizacja: od razu uruchom launchera ponownie.
Filename: "{app}\{#MyAppExeName}"; Flags: nowait; Check: WizardSilent
