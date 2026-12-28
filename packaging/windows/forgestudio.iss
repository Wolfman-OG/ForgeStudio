; Per-user installer: no administrator rights. Models and settings live elsewhere
; (%LOCALAPPDATA%\forgestudio) and are kept by upgrades and uninstall.
[Setup]
AppId={{8B7C0E5A-3C2F-4B8E-9B54-2D9A6F1C7E41}
AppName=ForgeStudio
AppVersion={#Version}
DefaultDirName={localappdata}\Programs\ForgeStudio
DefaultGroupName=ForgeStudio
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#Output}
OutputBaseFilename=ForgeStudio-{#Version}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
UninstallDisplayIcon={app}\forgestudio.exe

[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{group}\ForgeStudio"; Filename: "{app}\forgestudio.exe"
Name: "{userdesktop}\ForgeStudio"; Filename: "{app}\forgestudio.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\forgestudio.exe"; Description: "Open ForgeStudio"; Flags: nowait postinstall skipifsilent
