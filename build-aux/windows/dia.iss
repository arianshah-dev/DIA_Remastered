; Inno Setup script for Dia Remastered (Windows x64).
;
; Built by .github/workflows/build.yml:
;   ISCC.exe /DAppVersion=0.98.0 /DBundleDir=<bundle> /DOutputDir=<dir> dia.iss
; where <bundle> is the folder made by bundle.sh.
;
; Installs without administrator rights into the user's program folder
; by default; "Install for all users" is offered as well. Can be
; installed side by side with an old Dia, they share the settings in
; %USERPROFILE%\.dia.

#ifndef AppVersion
  #define AppVersion "0.98.0"
#endif
#ifndef BundleDir
  #define BundleDir "..\..\dist\Dia"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

#define AppName "Dia Remastered"
#define AppExe "dia.exe"
#define ProgId "DiaRemastered.Diagram"

[Setup]
AppId={{5C3E8F1A-6B2D-4E7C-9A41-D1A7E0B4C2F9}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Dia Remastered
AppPublisherURL=https://github.com/arianshah-dev/DIA_Remastered
AppSupportURL=https://github.com/arianshah-dev/DIA_Remastered/issues
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
LicenseFile=..\..\COPYING
OutputDir={#OutputDir}
OutputBaseFilename=Dia-Remastered-{#AppVersion}-setup-x64
SetupIconFile=..\..\app\dia.ico
UninstallDisplayIcon={app}\bin\{#AppExe}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline dialog
ChangesAssociations=yes
CloseApplications=yes

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
de.DiaDiagram=Dia-Diagramm
en.DiaDiagram=Dia diagram

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc"; Description: "{cm:AssocFileExtension,{#AppName},.dia}"

[InstallDelete]
; Plug-ins of an older version that are no longer shipped would still be
; loaded, only remove those (never whole folders: {app} is user chosen)
Type: files; Name: "{app}\lib\dia\*.dll"

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\..\app\dia-diagram.ico"; DestDir: "{app}\share\icons"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\bin\{#AppExe}"; WorkingDir: "{userdocs}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\bin\{#AppExe}"; WorkingDir: "{userdocs}"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.dia\OpenWithProgids"; ValueType: string; ValueName: "{#ProgId}"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.dia"; ValueType: string; ValueName: ""; ValueData: "{#ProgId}"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}"; ValueType: string; ValueName: ""; ValueData: "{cm:DiaDiagram}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\share\icons\dia-diagram.ico"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\{#ProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\{#AppExe}"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\bin\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
