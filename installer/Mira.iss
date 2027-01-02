; Mira — the per-user installer (Inno Setup 6; docs/04 M8, ADR-0015).
; Built by scripts\package.ps1, which passes the version and the folders:
;   ISCC /DAppVersion=1.0.0 /DBinDir=<build>\bin /DRicesDir=<build>\rices /DSourceDir=<repo> /DOutDir=<out>
;
; No admin, ever: everything goes to %LOCALAPPDATA% and HKCU. Installing over an older version stops
; the core first and starts it again after (the data folder is migrated by the core itself).
; Uninstalling stops the core (the bar gives Windows' taskbar back as it ends), offers to restore the
; original look, removes the start-with-Windows entry and asks whether to keep your data.
; Silent update (rmw-core's own, ADR-0031): /RELAUNCH=1 starts the core again even when it does not start with
; Windows. Once the core was stopped, it is started again however Setup ends.
; Silent uninstall: /RESTORE=1|0 (default 1) and /KEEPDATA=1|0 (default 1) answer both questions.

#ifndef AppVersion
  #error AppVersion is passed by scripts\package.ps1
#endif

#define AppName "Mira"
#define AppPublisher "Mira contributors"
#define AppUrl "https://github.com/AngelLM2/Mira"
; Where the person's looks are (DataFolderOf, below): {localappdata}\Mira, or the folder of when it was Ricing Manager.
#define DataFolder "{code:DataFolderOf}"

[Setup]
AppId={{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
AppUpdatesURL={#AppUrl}/releases
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
LicenseFile={#SourceDir}\LICENSE
OutputDir={#OutDir}
OutputBaseFilename=Mira-{#AppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\rmw-settings.exe
SetupLogging=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
en.RestoreQuestion=Restore the Windows look you had before Mira (wallpaper, colors, cursors, taskbar)?%n%nWindows' own taskbar comes back either way.
ptbr.RestoreQuestion=Restaurar o visual do Windows de antes do Mira (papel de parede, cores, cursores, barra de tarefas)?%n%nA barra de tarefas do Windows volta de qualquer jeito.
en.KeepDataQuestion=Keep your rices, settings and history (%1)?%n%nChoose No to remove them too.
ptbr.KeepDataQuestion=Manter seus rices, configurações e histórico (%1)?%n%nEscolha Não para removê-los também.
en.DataLeft=Some files in %1 were in use and stayed. Delete that folder after restarting Windows.
ptbr.DataLeft=Alguns arquivos em %1 estavam em uso e ficaram. Apague essa pasta depois de reiniciar o Windows.
en.StoreKept=Your rice is still on: its pictures, pointers and sounds stay in %1 (Windows uses them), with what Mira needs to bring your own Windows back. Everything else was removed. To remove that folder too, install Mira again and restore the original Windows first.
ptbr.StoreKept=O seu rice continua aplicado: as imagens, ponteiros e sons dele ficam em %1 (o Windows usa esses arquivos), com o que o Mira precisa para trazer o seu Windows de volta. O resto foi removido. Para remover essa pasta também, instale o Mira de novo e restaure o Windows original antes.
en.OpenSettings=Open Mira
ptbr.OpenSettings=Abrir o Mira
en.FilesName=Files
ptbr.FilesName=Arquivos
en.FilesNote=Your files, in the look you applied
ptbr.FilesNote=Os seus arquivos, no visual que você aplicou
en.OfficialRices=Add the official rices to your library
ptbr.OfficialRices=Adicionar os rices oficiais à sua biblioteca

[Tasks]
Name: "rices"; Description: "{cm:OfficialRices}"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BinDir}\rmw-core.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw.exe"; DestDir: "{app}"; Flags: ignoreversion
; The same, by its name of now: `mira apply "Aero Morning"`.
Source: "{#BinDir}\rmw.exe"; DestDir: "{app}"; DestName: "mira.exe"; Flags: ignoreversion
Source: "{#BinDir}\rmw-settings.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-files.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-bar.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-plugin-host.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-wallpaper.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-tiler.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\rmw-elevated.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\slint_cpp.dll"; DestDir: "{app}"; Flags: ignoreversion
; The Visual C++ runtime next to the programs (app-local: no admin, no system-wide install).
Source: "{#BinDir}\msvcp140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\vcruntime140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\vcruntime140_1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
; What it is built with (About names this folder).
Source: "{#SourceDir}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "{#SourceDir}\apps\settings\ui\fonts\*-OFL.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "{#SourceDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\docs\user-guide.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "{#SourceDir}\plugins\examples\*"; DestDir: "{app}\plugins\examples"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\plugins\template\*"; DestDir: "{app}\plugins\template"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\docs\plugins\*"; DestDir: "{app}\docs\plugins"; Flags: ignoreversion recursesubdirs createallsubdirs
; The official rices, into the library. One nobody changed is brought up to date; one with changes in it is yours,
; and stays as it is (RiceMayChange). Never removed by uninstalling unless you choose to remove your data.
; (RicesDir is a build folder: what CMake keeps there stays out.)
; (Without createallsubdirs: an empty folder there became a [Dirs] entry with this Check, which asks for the file it
; is called for. There is none, and v3.2.0 stopped with an error for whoever did not install it silently.)
Source: "{#RicesDir}\*"; DestDir: "{#DataFolder}\rices"; Tasks: rices; Check: RiceMayChange; Flags: ignoreversion uninsneveruninstall recursesubdirs; Excludes: "*.rice,\CMakeFiles,\cmake_install.cmake,*.pdb,*.obj,*.ilk"

[InstallDelete]
; Its shortcuts of when it was Ricing Manager (up to v3.4); the new ones are under [Icons].
Type: files; Name: "{autoprograms}\Ricing Manager.lnk"
Type: files; Name: "{autodesktop}\Ricing Manager.lnk"
; Up to v1.8.0 those build leftovers went into the rices folder too.
Type: filesandordirs; Name: "{#DataFolder}\rices\CMakeFiles"
Type: files; Name: "{#DataFolder}\rices\cmake_install.cmake"

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\rmw-settings.exe"; Comment: "Customize Windows: rices, wallpapers, bars, plugins"
Name: "{autoprograms}\{cm:FilesName}"; Filename: "{app}\rmw-files.exe"; Comment: "{cm:FilesNote}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\rmw-settings.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\rmw-settings.exe"; Description: "{cm:OpenSettings}"; Flags: postinstall nowait skipifsilent

[UninstallDelete]
; Files the programs leave next to themselves (crash dumps are under the data folder).
Type: filesandordirs; Name: "{app}\plugins"
Type: filesandordirs; Name: "{app}\docs"

[Code]
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  RunValue = 'RicingManagerWindows';

var
  StartAgain: Boolean;
  CoreToStart: String;
  LookedAtRices: Boolean;
  EditedRices: TStringList;

// As defaultDataDirectory() (libs\platform): who had Ricing Manager keeps its folder, and who has only the copy of
// their own Windows it left beside it finds it.
function DataFolderOf(Param: String): String;
begin
  Result := ExpandConstant('{localappdata}\RicingManagerWindows');
  if not DirExists(Result) and not FileExists(Result + '.original.json') then
    Result := ExpandConstant('{localappdata}\Mira');
end;

// The rice.toml of each official rice as it was shipped before Setup kept a record of them (up to v2.0.0).
function ShippedBefore(const Hash: String): Boolean;
begin
  Result := Pos(Hash,
    '6ac0bdc9d0da75d858f0b0b906b15389cdc32dc4efdc71921cc87e71c795152b ' +
    '50a5395edbb250f00bd900e64f4c647c18e293c3e1251f1f22898a597ed6a58b ' +
    '98c88c9d8294d1c7d1a4f2089b1edfc79da07211230d932fbbd9c655043554e7 ' +
    'd3f32f875ded6c742fd6e3f8edeb5f79c078cf575ce8b3596a035a5d602e7a34 ' +
    'ac4bd2c939b95ffa10562ff4168e03f1f7277607bf23a2808d403ac34c7c280a ' +
    'cb3d703c9fc57ecb24f010589f7f94d84cc9159581c741f98b35e5022f2ff996 ' +
    'f5b96d395e2f4abc5b8e55674ff8962669eac5c5bf3ca601cedb0bf915d8864e ' +
    '365d8777626b240e9586d36bcda7703e62a2aa62b7d6aa81738a8949449a6ee3 ' +
    '6a367f392685e24de71333744763257f4bced6d4549d2570fb6d06dc1a452b38 ' +
    '6a836dfe49dc197f77f08b0f3d247bd207555eabf5c495291b8ff2ff763bd45c ' +
    'af5fe1fa08782c4338cceff49516c6fa7d3d124aad2e523e86c4b8499d83d233 ' +
    'fb15a0c4fe111fa843dbb7728e1edb550671198c0f03a92af2f00205d3cc1288 ' +
    '1dc8abb60589ab44f01c7aa0eae09f6e33e30f49ace8c5bdf93fb56498cee134 ' +
    '32edd8265b529795524d421c087f97a0fb1a464a361a29931ae081a4dcb1e9ce ' +
    '32f850a0355e18ace547f95f8b77ee7190bef325221c1595cf82b67ca33b8b6c ' +
    '5e2bd3d5cd088fae3ce720640d0a592cec298c2e4c9e0c96bf7fbe70d4b718ec ' +
    'c8cbed7d0d7f4706c396da67aacbfa2ce4e148805e5e8485727a57ffa0c4309a ' +
    'cfa976ddc773a52351d24c906f13ff9b76ae9c9e7a5cb6a1b5d21cef07e0d825 ' +
    'f0def6517e8f82eeaf08f26e27a8f46661736cd191deed43e832f6d087d10427 ' +
    '2971a877e352001ee88da215eb5aab57f508ae2e6e4cf22fa45162ddf1669430 ' +
    '75b6cadea0401cc508d46b38c0eefbeb27f2283978ef23ff4dd9644efc2b1974 ') > 0;
end;

function RiceRecord: String;
begin
  Result := ExpandConstant('{#DataFolder}\official-rices.ini');
end;

function HashOf(const FileName: String): String;
begin
  Result := '';
  if FileExists(FileName) then
  begin
    try
      Result := GetSHA256OfFile(FileName);
    except
      Result := '';
    end;
  end;
end;

// Which rices of the library are not as they were shipped: somebody made them theirs.
procedure LookAtRices;
var
  Found: TFindRec;
  Rices, Hash: String;
begin
  if LookedAtRices then
    exit;
  LookedAtRices := True;
  EditedRices := TStringList.Create;
  Rices := ExpandConstant('{#DataFolder}\rices');
  if not FindFirst(Rices + '\*', Found) then
    exit;
  try
    repeat
      if ((Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and (Found.Name <> '.') and (Found.Name <> '..') then
      begin
        Hash := HashOf(Rices + '\' + Found.Name + '\rice.toml');
        if (Hash = '') or ((Hash <> GetIniString('Rices', Found.Name, '', RiceRecord)) and not ShippedBefore(Hash)) then
          EditedRices.Add(Lowercase(Found.Name));
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

// For each file of an official rice: whether its folder is still as it was shipped (or is not there).
function RiceMayChange: Boolean;
var
  Path: String;
  At: Integer;
begin
  LookAtRices;
  Path := ExpandConstant(CurrentFileName);
  Delete(Path, 1, Length(ExpandConstant('{#DataFolder}\rices\')));
  At := Pos('\', Path);
  if At > 0 then
    Path := Copy(Path, 1, At - 1);
  Result := EditedRices.IndexOf(Lowercase(Path)) < 0;
end;

// How each one is now, for the next version to know whether it changed.
procedure RecordRices;
var
  Found: TFindRec;
  Rices, Hash: String;
begin
  LookAtRices;
  Rices := ExpandConstant('{#DataFolder}\rices');
  if not FindFirst(Rices + '\*', Found) then
    exit;
  try
    repeat
      if ((Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and (Found.Name <> '.') and (Found.Name <> '..') and
         (EditedRices.IndexOf(Lowercase(Found.Name)) < 0) then
      begin
        Hash := HashOf(Rices + '\' + Found.Name + '\rice.toml');
        if Hash <> '' then
          SetIniString('Rices', Found.Name, Hash, RiceRecord);
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

function RunQuiet(const Exe, Params: String; Wait: TExecWait): Integer;
var
  Code: Integer;
begin
  Result := -1;
  if FileExists(Exe) then
  begin
    if Exec(Exe, Params, '', SW_HIDE, Wait, Code) then
      Result := Code;
  end;
end;

function WindowOf(ClassName, Title: String): HWND;
external 'FindWindowW@user32.dll stdcall';

// Its settings window, as by its X, before the `rmw shutdown` of the version there is asked: until 3.2 that one took
// half a minute with this window open.
// (Up to 3.4 it was called Ricing Manager.)
function ItsWindow: HWND;
begin
  Result := WindowOf('Window Class', 'Mira');
  if Result = 0 then
    Result := WindowOf('Window Class', 'Ricing Manager');
end;

procedure CloseItsWindow;
var
  Tries: Integer;
begin
  Tries := 0;
  while (Tries < 30) and (ItsWindow <> 0) do
  begin
    if Tries = 0 then
      PostMessage(ItsWindow, 16 { WM_CLOSE }, 0, 0);
    Tries := Tries + 1;
    Sleep(100);
  end;
  if Tries > 0 then
    Sleep(500); // its process, a moment after it
end;

// Installing over an older version: stop the core (and so its workers) before files are replaced.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  StartAgain := RegValueExists(HKCU, RunKey, RunValue) or (ExpandConstant('{param:RELAUNCH|0}') = '1');
  CoreToStart := ExpandConstant('{app}\rmw-core.exe');
  CloseItsWindow;
  RunQuiet(ExpandConstant('{app}\rmw.exe'), 'shutdown --wait', ewWaitUntilTerminated);
end;

// It started with Windows before the update, or an update of its own stopped it: started again, once (it stays
// only if needed).
procedure StartCoreAgain;
begin
  if StartAgain then
  begin
    if RunQuiet(CoreToStart, '--startup', ewNoWait) <> -1 then
      StartAgain := False;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    RecordRices;
    StartCoreAgain;
  end;
end;

// Setup failed or was cancelled after it stopped the core: nobody is left without the app until the next sign-in.
procedure DeinitializeSetup;
begin
  StartCoreAgain;
end;

function Answer(const Question, Param: String): Boolean;
begin
  if UninstallSilent then
    Result := ExpandConstant('{param:' + Param + '|1}') <> '0'
  else
    Result := MsgBox(Question, mbConfirmation, MB_YESNO) = IDYES;
end;

// Everything in the data folder but the store: the files a rice still on screen uses (Windows points at them).
procedure RemoveAllButTheStore(const Data: String);
var
  Found: TFindRec;
  Path: String;
begin
  if not FindFirst(Data + '\*', Found) then
    exit;
  try
    repeat
      if (Found.Name <> '.') and (Found.Name <> '..') and (CompareText(Found.Name, 'store') <> 0) then
      begin
        Path := Data + '\' + Found.Name;
        if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then
          DelTree(Path, True, True, True)
        else
          DeleteFile(Path);
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Rmw, Data: String;
  Restored: Boolean;
begin
  if CurUninstallStep <> usUninstall then
    exit;
  Rmw := ExpandConstant('{app}\rmw.exe');
  Data := ExpandConstant('{#DataFolder}');
  Restored := False;
  if Answer(CustomMessage('RestoreQuestion'), 'RESTORE') then
    Restored := RunQuiet(Rmw, 'restore --original --wait', ewWaitUntilTerminated) = 0
  else
    // The rice stays, but its bar goes with the app: Windows' taskbar comes back as it was (not auto-hidden).
    RunQuiet(Rmw, 'restore --original --module taskbar --wait', ewWaitUntilTerminated);
  // Not at the next sign-in either; then the core goes, and the bar hands the taskbar back.
  RunQuiet(Rmw, 'autostart off', ewWaitUntilTerminated);
  RegDeleteValue(HKCU, RunKey, RunValue);
  RunQuiet(Rmw, 'shutdown --wait', ewWaitUntilTerminated);
  if DirExists(Data) and not Answer(FmtMessage(CustomMessage('KeepDataQuestion'), [Data]), 'KEEPDATA') then
  begin
    // Everything stopped above (rmw shutdown --wait ends what did not): nothing holds a file.
    if Restored then
    begin
      DelTree(Data, True, True, True);
      // The copy of the original kept next to the folder: the person's Windows is back, it is not needed.
      DeleteFile(Data + '.original.json');
      if DirExists(Data) and not UninstallSilent then
        MsgBox(FmtMessage(CustomMessage('DataLeft'), [Data]), mbInformation, MB_OK);
    end
    else
    begin
      // Not restored: the pictures, pointers and sounds on screen are in the store, and the copy of the
      // original (next to the folder) can still bring the person's Windows back after a new install.
      RemoveAllButTheStore(Data);
      if not UninstallSilent then
        MsgBox(FmtMessage(CustomMessage('StoreKept'), [Data + '\store']), mbInformation, MB_OK);
    end;
  end;
end;
