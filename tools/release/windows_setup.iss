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
  ; As /DTry named it when the program was called bludcord.
  #define Old "bludcord setup test"
  #define OldId "bludcord-setup-test"
#else
  #define Name "Krew"
  #define Id "krew"
  #define Old "bludcord"
  #define OldId "bludcord"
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
Filename: "{app}\krew.exe"; Description: "Start Krew"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
; A silent update starts again what it ended, beside the clock when it was there.
Filename: "{app}\krew.exe"; Parameters: "{code:AsItWas}"; WorkingDir: "{app}"; Flags: nowait; Check: StartsAgain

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

{ What `krew --quit` ended with: 10 it was beside the clock, 11 its window was open. A version from before does not know it and says 2
  without ending; Windows closes that one as it always did. }
var
  Ran: Integer;

function StartsAgain: Boolean;
begin
  Result := WizardSilent and (Ran >= 10);
end;

function AsItWas(Param: String): String;
begin
  if Ran = 11 then Result := '' else Result := '--hidden';
end;

{ Krew was called bludcord before. The new one takes its place: the installed program with the old name is closed and taken away. What it
  kept (the sign-in, settings, last messages) stays, and Krew fetches it at its first start. }
const
  OldRun = 'Software\Microsoft\Windows\CurrentVersion\Run';
  OldKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#OldId}_is1';

function OldDir: String;
begin
  Result := ExpandConstant('{localappdata}\Programs\{#Old}');
end;

{ Only what runs from that folder: another copy, say one that is being tried, is none of our business. }
procedure CloseOld;
var
  Code: Integer;
begin
  Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -Command "Get-Process bludcord,bludcord-av -ErrorAction SilentlyContinue | Where-Object { $_.Path -like ''' + OldDir + '\*'' } | Stop-Process -Force"',
    '', SW_HIDE, ewWaitUntilTerminated, Code);
  Sleep(500);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if FileExists(OldDir + '\bludcord.exe') then begin
    SuppressibleMsgBox('bludcord is called Krew now.' #13#10#13#10 'The old program is closed and removed. Your sign-in and your settings come along.', mbInformation, MB_OK, IDOK);
    CloseOld;
  end;
  if FileExists(ExpandConstant('{app}\krew.exe')) then
    if not Exec(ExpandConstant('{app}\krew.exe'), '--quit', '', SW_HIDE, ewWaitUntilTerminated, Ran) then Ran := 0;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Line: String;
  Code, Tries: Integer;
begin
  if CurStep <> ssPostInstall then exit;
#ifndef Try
  if RegValueExists(HKEY_CURRENT_USER, OldRun, 'bludcord') then begin
    RegWriteStringValue(HKEY_CURRENT_USER, OldRun, 'krew', '"' + ExpandConstant('{app}\krew.exe') + '" --hidden');
    RegDeleteValue(HKEY_CURRENT_USER, OldRun, 'bludcord');
  end;
#endif
  if RegQueryStringValue(HKEY_CURRENT_USER, OldKey, 'UninstallString', Line) then
    Exec(RemoveQuotes(Line), '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, Code);
  { Files that were renamed while in use are not on its list, and a copy that was put there by hand has no list. }
  if FileExists(OldDir + '\bludcord.exe') or FileExists(OldDir + '\bludcord.exe.old-1') or FileExists(OldDir + '\bludcord-sticker.exe') then
    { Windows, or what looks for viruses, may hold a program for some seconds after it ended. }
    for Tries := 1 to 20 do begin
      if DelTree(OldDir, True, True, True) then break;
      Sleep(500);
    end;
  DeleteFile(ExpandConstant('{autoprograms}\{#Old}.lnk'));
  DeleteFile(ExpandConstant('{autodesktop}\{#Old}.lnk'));
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
#ifndef Try
  if CurUninstallStep = usUninstall then begin
    Exec(ExpandConstant('{app}\krew.exe'), '--quit', '', SW_HIDE, ewWaitUntilTerminated, Code);
    { The sign-in and the last messages go; the settings stay for another time. }
    Exec(ExpandConstant('{app}\krew.exe'), '--forget', '', SW_HIDE, ewWaitUntilTerminated, Code);
  end;
#endif
  { The setting "Start with Windows" is Krew's own; nothing of it stays after it is gone. }
  if (CurUninstallStep = usUninstall) and ('{#Name}' = 'Krew') then
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'krew');
end;
