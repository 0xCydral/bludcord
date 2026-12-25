; One file that installs Krew on Windows, for the person who runs it and without an administrator.
;
;   ISCC /DVersion=0.1.0 /DStage=FOLDER /DOut=FOLDER windows_setup.iss
;
; FOLDER of Stage is what windows_package.py puts together. /DTry makes one with a name of its own, to try the setup
; on a computer where Krew is installed.

#ifndef Version
  #error Say which version: /DVersion=0.1.0
#endif
#ifndef Stage
  #define Stage "..\..\dist\krew"
#endif
#ifndef Out
  #define Out "..\..\dist"
#endif
#ifdef Try
  #define Name "Krew setup test"
  #define Id "krew-setup-test"
#else
  #define Name "Krew"
  #define Id "krew"
#endif

[Setup]
AppId={#Id}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
AppComments=A Discord client written in Blood. Not made by Discord.
AppPublisher=Krew
VersionInfoVersion={#Version}
DefaultDirName={localappdata}\Programs\{#Name}
DisableProgramGroupPage=yes
DisableDirPage=auto
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.18362
; Closing its window only puts Krew beside the clock, so it is ended when the person agrees to that.
CloseApplications=force
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no
SetupIconFile=..\..\assets\icon\krew.ico
UninstallDisplayIcon={app}\krew.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir={#Out}
OutputBaseFilename={#StringChange(Name, " ", "-")}-{#Version}-setup

[Tasks]
Name: desktop; Description: "Put Krew on the desktop"; Flags: unchecked

[InstallDelete]
; What earlier versions left: letters no longer used, and files that were renamed because they were in use.
Type: filesandordirs; Name: "{app}\fonts"
Type: files; Name: "{app}\*.old-*"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\krew.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\krew.exe"; WorkingDir: "{app}"; Tasks: desktop

[Run]
Filename: "{app}\krew.exe"; Description: "Start krew"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[Code]
function IsProcessorFeaturePresent(Feature: DWORD): BOOL;
  external 'IsProcessorFeaturePresent@kernel32.dll stdcall';

function InitializeSetup: Boolean;
begin
  { PF_AVX2_INSTRUCTIONS_AVAILABLE }
  Result := IsProcessorFeaturePresent(40);
  if not Result then
    SuppressibleMsgBox('Krew needs a processor with AVX2 (Intel from 2013, AMD from 2015).', mbError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  { The setting "Start with Windows" is Krew's own; nothing of it stays after it is gone. }
  if (CurUninstallStep = usUninstall) and ('{#Name}' = 'Krew') then
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'krew');
end;
