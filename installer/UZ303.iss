; Mr Recko UZ-303 - Windows 10 / 11 installer (Inno Setup 6)
;
; Build (from the repository root, after the CMake Release build):
;   iscc /DAppVersion=1.0.0 installer\UZ303.iss
; Output: dist-installer\MrReckoUZ303-Setup-<version>.exe

#define AppName "Mr Recko UZ-303"
#define AppExe "Mr Recko UZ-303.exe"
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#ifndef SourceExe
  #define SourceExe "..\build\MrReckoUZ303_artefacts\Release\Mr Recko UZ-303.exe"
#endif

[Setup]
AppId={{6F1C2B7A-3D54-4E0B-9A41-7C2E5B8D3A03}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Recko
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
; "Install for all users" (Program Files, asks for administrator) or "only for me" (no admin)
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
SetupIconFile=..\Resources\icon.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
OutputDir=..\dist-installer
OutputBaseFilename=MrReckoUZ303-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
ChangesAssociations=yes
CloseApplications=yes
RestartApplications=no

[Languages]
#if FileExists(AddBackslash(SourcePath) + "Croatian.isl")
Name: "hr"; MessagesFile: "Croatian.isl"
#endif
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
hr.AssocTask=Otvaraj projekte .uz303 dvoklikom u Mr Recko UZ-303
en.AssocTask=Open .uz303 projects with Mr Recko UZ-303
hr.ProjectType=Mr Recko UZ-303 projekt
en.ProjectType=Mr Recko UZ-303 project
hr.ReadmeLink=Upute (README)
en.ReadmeLink=Manual (README)

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc"; Description: "{cm:AssocTask}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; DestName: "{#AppExe}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autoprograms}\{#AppName} - {cm:ReadmeLink}"; Filename: "{app}\README.md"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
; .uz303 project files (HKA = all users or only the current user, as installed)
Root: HKA; Subkey: "Software\Classes\.uz303"; ValueType: string; ValueName: ""; ValueData: "MrRecko.UZ303Project"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.uz303\OpenWithProgids"; ValueType: string; ValueName: "MrRecko.UZ303Project"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MrRecko.UZ303Project"; ValueType: string; ValueName: ""; ValueData: "{cm:ProjectType}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MrRecko.UZ303Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\MrRecko.UZ303Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".uz303"; ValueData: ""; Flags: uninsdeletekey

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

; The internal memory, the memory card folder, projects and settings live in
; %APPDATA%\Mr Recko UZ-303 and are kept on uninstall (your samples are not deleted).
