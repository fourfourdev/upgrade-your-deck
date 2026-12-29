; Installer for Windows. Built by build-installer.ps1, which passes Version (0.4.0-beta), Number (0.4.0) and Stage (the folder with the files).
; Installs for the current user only: no administrator rights, no drivers, no changes to Windows settings.
#define Name "Upgrade Your Deck"
#define Exe "Upgrade Your Deck.exe"
#define Url "https://github.com/fourfourdev/upgrade-your-deck"

[Setup]
; never change AppId, it connects an update with the installed version
AppId={{6A0F2F0B-6E57-4B7B-9A53-3C1C6D3B8E21}
AppName={#Name}
AppVersion={#StringChange(Version, "-", " ")}
AppVerName={#Name} {#StringChange(Version, "-", " ")}
AppPublisher=Kaup Audio
AppPublisherURL={#Url}
AppSupportURL={#Url}/issues
AppUpdatesURL={#Url}/releases/latest
VersionInfoVersion={#Number}
VersionInfoProductName={#Name}
VersionInfoProductVersion={#Number}
VersionInfoProductTextVersion={#Version}
VersionInfoCompany=Kaup Audio
VersionInfoDescription={#Name} Setup
PrivilegesRequired=lowest
DefaultDirName={autopf}\{#Name}
DisableDirPage=yes
DisableProgramGroupPage=yes
MinVersion=10.0.17763
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
SetupIconFile=..\app\icon.ico
UninstallDisplayIcon={app}\{#Exe}
UninstallDisplayName={#Name}
; always the same name, so the download button on the website never has to change
OutputBaseFilename=UpgradeYourDeck-Setup
Compression=lzma2/max
SolidCompression=yes
CloseApplications=no
RestartApplications=no

[InstallDelete]
; files of older versions must not stay behind. controllers is left alone, people put their own files there
Type: filesandordirs; Name: "{app}\web"
Type: filesandordirs; Name: "{app}\docs"
Type: filesandordirs; Name: "{app}\app"

[Files]
Source: "quit.ps1"; Flags: dontcopy
Source: "quit.ps1"; DestDir: "{app}\installer"; Flags: ignoreversion
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Exe}"; Comment: "Start the decks on your screens"
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Exe}"; Comment: "Start the decks on your screens"

[Run]
Filename: "{app}\{#Exe}"; Description: "Open {#Name}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; browser profiles of the start window and the deck windows, nothing personal is kept there
Type: filesandordirs; Name: "{localappdata}\{#Name}\window"
Type: filesandordirs; Name: "{localappdata}\{#Name}\chrome"
Type: dirifempty; Name: "{localappdata}\{#Name}"

[Messages]
WelcomeLabel2=This installs [name/ver] on your computer.
ReadyLabel1=Ready to install [name/ver]
ReadyLabel2b=Click Install. It takes a few seconds and puts an icon on your desktop. No administrator password is needed.
FinishedHeadingLabel=[name] is installed
FinishedLabel=The icon is on your desktop.
FinishedLabelNoIcons=The icon is on your desktop.
ClickFinish=
ConfirmUninstall=Remove %1 from this computer?

[Code]
function Quit(Script, App: String; Look: Boolean): Integer;
var
  Params: String;
begin
  Params := '-NoProfile -ExecutionPolicy Bypass -File "' + Script + '" -App "' + App + '"';
  if Look then Params := Params + ' -Look';
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'), Params, '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := -1;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  App: String;
begin
  Result := '';
  App := ExpandConstant('{app}');
  if not FileExists(App + '\player.exe') then exit;
  ExtractTemporaryFile('quit.ps1');
  if (Quit(ExpandConstant('{tmp}\quit.ps1'), App, True) = 2) and not WizardSilent then
    if MsgBox('The player is still running. It has to be closed for the update, and the music stops.' + #13#10#13#10 + 'Close it now?', mbConfirmation, MB_YESNO) <> IDYES then begin
      Result := 'Nothing was changed. Run this setup again when you are done playing.';
      exit;
    end;
  Quit(ExpandConstant('{tmp}\quit.ps1'), App, False);
end;

function HasDriver(): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
begin
  Result := False;
  if RegGetSubkeyNames(HKLM64, 'SOFTWARE\ASIO', Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if (Pos('DDJ-1000 ', Names[I]) > 0) or (Pos('DDJ-FLX10 ', Names[I]) > 0) then Result := True;
end;

function HasChrome(): Boolean;
begin
  Result := FileExists(ExpandConstant('{commonpf64}\Google\Chrome\Application\chrome.exe')) or FileExists(ExpandConstant('{commonpf32}\Google\Chrome\Application\chrome.exe')) or FileExists(ExpandConstant('{localappdata}\Google\Chrome\Application\chrome.exe'));
end;

function Missing(): String;
begin
  Result := '';
  if not HasDriver() then Result := Result + #13#10#13#10 + 'Still missing: the audio driver (ASIO) of your DDJ-1000 or DDJ-FLX10. Without it there is no sound.';
  if not HasChrome() then Result := Result + #13#10#13#10 + 'Still missing: Google Chrome. It shows the decks on your screens.';
  if Result <> '' then Result := Result + #13#10#13#10 + 'The start window shows you where to get it.';
end;

procedure CurPageChanged(PageID: Integer);
begin
  if PageID = wpFinished then WizardForm.FinishedLabel.Caption := 'The icon is on your desktop.' + Missing();
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if Step = ssPostInstall then Log('Requirements:' + Missing());
end;

function InitializeUninstall(): Boolean;
var
  Script: String;
begin
  Result := True;
  Script := ExpandConstant('{app}\installer\quit.ps1');
  if not FileExists(Script) then exit;
  if (Quit(Script, ExpandConstant('{app}'), True) = 2) and not UninstallSilent then
    if MsgBox('The player is still running. The music stops when you go on.' + #13#10#13#10 + 'Close it now?', mbConfirmation, MB_YESNO) <> IDYES then begin
      Result := False;
      exit;
    end;
  Quit(Script, ExpandConstant('{app}'), False);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Data: String;
begin
  Data := ExpandConstant('{localappdata}\{#Name}');
  // a silent uninstall keeps the personal files
  if (Step = usUninstall) and DirExists(Data) and not UninstallSilent then
    if MsgBox('Also delete your settings, the hot cues you set and the backups of your stick?' + #13#10#13#10 + 'Choose No if you want to install it again later.', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      DelTree(Data, True, True, True);
end;
