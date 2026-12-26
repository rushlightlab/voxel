; Inno Setup 6 script for Voxel (Windows x64)
; Built via: pwsh -NoProfile -File tools\package.ps1 -Version 0.1.0

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif

#ifndef StagingDir
  #define StagingDir "..\dist\staging\Voxel-0.1.0-win64"
#endif

#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

#ifndef OutputBaseFilename
  #define OutputBaseFilename "Voxel-0.1.0-win64-setup"
#endif

[Setup]
AppId={{8F3A4D6E-9B2C-4E1F-A7D5-2C8E6F1B4A90}
AppName=Voxel
AppVersion={#AppVersion}
AppVerName=Voxel {#AppVersion}
AppPublisher=Rushlight Lab
AppPublisherURL=https://github.com/rushlightlab/voxel
AppSupportURL=https://github.com/rushlightlab/voxel/issues
AppUpdatesURL=https://github.com/rushlightlab/voxel/releases
AppComments=Native Windows 3D render studio for Minecraft worlds
DefaultDirName={autopf}\Voxel
DefaultGroupName=Voxel
AllowNoIcons=yes
LicenseFile=..\LICENSE
InfoBeforeFile=disclaimer.txt
SetupIconFile=..\design\icon\voxel.ico
UninstallDisplayIcon={app}\voxel.exe
UninstallDisplayName=Voxel {#AppVersion}
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes
ChangesEnvironment=yes
CloseApplications=yes
RestartApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "addtopath"; Description: "Add Voxel to PATH (enables running 'voxel' from the terminal)"; GroupDescription: "Additional options:"; Flags: unchecked

[Files]
Source: "{#StagingDir}\voxel.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\luts\*"; DestDir: "{app}\luts"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StagingDir}\overlays\*"; DestDir: "{app}\overlays"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StagingDir}\vxshader_samples\*"; DestDir: "{app}\vxshader_samples"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Voxel"; Filename: "{app}\voxel.exe"
Name: "{autodesktop}\Voxel"; Filename: "{app}\voxel.exe"; Tasks: desktopicon

[Registry]
; Optional per-user PATH entry when the user checks "Add Voxel to PATH"
Root: HKCU; Subkey: "Environment"; ValueType: expandsz; ValueName: "Path"; ValueData: "{olddata};{app}"; Tasks: addtopath; Check: NeedsAddPath(ExpandConstant('{app}'))

[Run]
Filename: "{app}\voxel.exe"; Description: "{cm:LaunchProgram,Voxel}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\voxel.exe"; Flags: nowait skipifnotsilent

[Code]
function NeedsAddPath(Param: string): boolean;
var
  OrigPath: string;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', OrigPath) then
  begin
    Result := True;
    exit;
  end;
  Result := Pos(';' + Uppercase(Param) + ';', ';' + Uppercase(OrigPath) + ';') = 0;
end;
