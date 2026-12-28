; SPDX-License-Identifier: GPL-3.0-or-later
; The game as an installer for Windows, made with Inno Setup (jrsoftware.org) by
; release.py, which says which Version it is, From where and To where.
;
; It's for whoever installs it only, so it needs no administrator. Careers,
; settings, tracks and mods are in %LOCALAPPDATA%\DemolitionHill, and stay
; there when a newer version goes over it or it's uninstalled.
;
; /onlyfiles=yes on its command line leaves out the entries in Windows' lists,
; for trying it: with /VERYSILENT /DIR=folder it touches nothing else.

[Setup]
AppId={{7C0B1B52-6C5E-4B0B-9A39-2E9C51D0A4F7}
AppName=Demolition Hill
AppVersion={#Version}
AppVerName=Demolition Hill {#Version}
AppPublisher=github.com/xerxeszh3/demolition-hill
AppPublisherURL=https://github.com/xerxeszh3/demolition-hill
AppSupportURL=https://github.com/xerxeszh3/demolition-hill
AppUpdatesURL=https://github.com/xerxeszh3/demolition-hill/releases
VersionInfoVersion={#Version}
DefaultDirName={autopf}\Demolition Hill
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CreateUninstallRegKey=IsForGood
UninstallDisplayIcon={app}\DemolitionHill.exe
UninstallDisplayName=Demolition Hill
OutputDir={#To}
OutputBaseFilename={#Name}
WizardStyle=modern
Compression=lzma2/normal
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=4

[Messages]
ConfirmUninstall=Remove %1? Your career, settings, tracks and mods are kept.

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Check: IsForGood

[InstallDelete]
; An older version's may be called something else.
Type: filesandordirs; Name: "{app}\DemolitionHill\Content\Paks"

[Files]
Source: "{#From}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Demolition Hill"; Filename: "{app}\DemolitionHill.exe"; WorkingDir: "{app}"; Check: IsForGood
Name: "{autodesktop}\Demolition Hill"; Filename: "{app}\DemolitionHill.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\DemolitionHill.exe"; Description: "{cm:LaunchProgram,Demolition Hill}"; Flags: nowait postinstall skipifsilent

[Code]
function IsForGood: Boolean;
begin
  Result := ExpandConstant('{param:onlyfiles|no}') <> 'yes';
end;
