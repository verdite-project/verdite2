; The Windows installer. make-installer.ps1 runs this on the tree from the zip: it installs that and
; builds nothing. It does not ask for the disc: the game does, on its first start.
#define AppVersion GetEnv("VERDITE_VERSION")
#define AppName    GetEnv("VERDITE_NAME")
#define AppGuid    GetEnv("VERDITE_INNO_APP_ID")
#define Privileges GetEnv("VERDITE_INNO_PRIVILEGES")
#define Stage      GetEnv("VERDITE_STAGE")
#define OutDir     GetEnv("VERDITE_OUT")
#if AppVersion == "" || AppName == "" || AppGuid == "" || Privileges == "" || Stage == "" || OutDir == ""
  #error Run packaging\windows\make-installer.ps1 rather than iscc directly.
#endif

[Setup]
AppId={{{#AppGuid}}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Voicedrew11
PrivilegesRequired={#Privileges}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\{#AppName}.exe
OutputDir={#OutDir}
OutputBaseFilename={#AppName}-{#AppVersion}-win-x64-setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
LicenseFile={#Stage}\licenses\{#AppName}.txt

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; An upgrade drops what the last version shipped and this one may not: bin and content are the C#
; build's. A portable install's "data" folder is not in the list, so it stays, as do the saves in
; the user folder, which an uninstall leaves alone too.
[InstallDelete]
Type: filesandordirs; Name: "{app}\bin"
Type: filesandordirs; Name: "{app}\content"
Type: filesandordirs; Name: "{app}\licenses"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppName}.exe"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppName}.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
