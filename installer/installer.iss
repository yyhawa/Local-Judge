#ifndef LJInstallerId
  #define LJInstallerId "LocalJudge.Desktop.Windows"
#endif
#ifndef LJShortcutGroup
  #define LJShortcutGroup "Local Judge"
#endif

#define LJVersion "0.1.9"

[Setup]
AppId={#LJInstallerId}
AppName=Local Judge
AppVersion={#LJVersion}
VersionInfoVersion={#LJVersion}
DefaultDirName={code:InstallDirectory}
UsePreviousAppDir=no
UsePreviousSetupType=no
UsePreviousLanguage=no
LanguageDetectionMethod=none
ShowLanguageDialog=yes
DefaultGroupName={#LJShortcutGroup}
DisableProgramGroupPage=yes
DisableDirPage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
MinVersion=10.0
OutputDir=..\build
#ifdef LJLite
OutputBaseFilename=LocalJudge-Lite-Setup-x64
#else
OutputBaseFilename=LocalJudge-Setup-x64
#endif
SetupIconFile=..\assets\lj.ico
UninstallDisplayIcon={app}\lj.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "zh_cn"; MessagesFile: "ChineseSimplified.isl"

[CustomMessages]
en.FullInstallation=Full installation
zh_cn.FullInstallation=完整安装
en.CustomInstallation=Custom installation
zh_cn.CustomInstallation=自定义安装
en.ProblemFormat=Problem Format Guide
zh_cn.ProblemFormat=题目格式说明
en.UpdateTitle=Update Local Judge
zh_cn.UpdateTitle=更新 Local Judge
en.UpdatePrompt=Install the update?
zh_cn.UpdatePrompt=是否安装更新？
en.UpdateButton=Update
zh_cn.UpdateButton=更新
en.UnknownVersion=an earlier version
zh_cn.UnknownVersion=旧版本
en.ExistingVersion=Installed version: %1
zh_cn.ExistingVersion=已安装版本：%1
en.ExistingDirectory=Install location: %1
zh_cn.ExistingDirectory=安装位置：%1
en.UpdateDetails=Click Update to install to this location and keep your problem library.
zh_cn.UpdateDetails=点击“更新”将覆盖安装到该目录，并保留题库数据。

#ifndef LJLite
[Types]
Name: "full"; Description: "{cm:FullInstallation}"
Name: "custom"; Description: "{cm:CustomInstallation}"; Flags: iscustom

[Components]
Name: "mingw"; Description: "MinGW-w64 (C/C++)"; Types: full
Name: "python"; Description: "Python"; Types: full

#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\build\lj.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\FORMAT.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\demo-library.sql"; DestDir: "{app}"; Flags: ignoreversion
#ifndef LJLite
Source: "..\toolchains\mingw64\*"; DestDir: "{app}\toolchains\mingw64"; Components: mingw; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\toolchains\python\*"; DestDir: "{app}\toolchains\python"; Components: python; Flags: ignoreversion recursesubdirs createallsubdirs

#endif

[INI]
Filename: "{app}\LocalJudge.installation.ini"; Section: "LocalJudge"; Key: "Profile"; String: "Installed"
Filename: "{app}\LocalJudge.installation.ini"; Section: "LocalJudge"; Key: "SeedExample"; String: "{code:SeedExample}"

[Icons]
Name: "{group}\Local Judge"; Filename: "{app}\lj.exe"; WorkingDir: "{app}"
Name: "{group}\{cm:ProblemFormat}"; Filename: "{sys}\notepad.exe"; Parameters: """{app}\FORMAT.md"""; WorkingDir: "{app}"
Name: "{userdesktop}\{#LJShortcutGroup}"; Filename: "{app}\lj.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\lj.exe"; Description: "{cm:LaunchProgram,Local Judge}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\LocalJudge.installation.ini"

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#LJInstallerId}_is1';

var
  PreviousDirectory, PreviousVersion: String;
  Upgrade: Boolean;
  UpdatePage: TWizardPage;
  UpdateText: TNewStaticText;

procedure FindPreviousInstallation(Root: Integer);
var
  Path, Version: String;
begin
  if not RegKeyExists(Root, UninstallKey) then
    Exit;
  if PreviousDirectory <> '' then
    Exit;
  if (RegQueryStringValue(Root, UninstallKey, 'Inno Setup: App Path', Path) or
      RegQueryStringValue(Root, UninstallKey, 'InstallLocation', Path)) and
      (Path <> '') and FileExists(AddBackslash(Path) + 'lj.exe') then
  begin
    PreviousDirectory := Path;
    Upgrade := True;
    if RegQueryStringValue(Root, UninstallKey, 'DisplayVersion', Version) then
      PreviousVersion := Version;
  end;
end;

function IsSetupPage(PageID: Integer): Boolean;
begin
  Result :=
    (PageID = wpWelcome) or
    (PageID = wpLicense) or
    (PageID = wpInfoBefore) or
    (PageID = wpUserInfo) or
    (PageID = wpSelectDir) or
    (PageID = wpSelectComponents) or
    (PageID = wpSelectProgramGroup) or
    (PageID = wpSelectTasks) or
    (PageID = wpReady);
end;

function InitializeSetup: Boolean;
begin
  FindPreviousInstallation(HKCU32);
  if IsWin64 then FindPreviousInstallation(HKCU64);
  FindPreviousInstallation(HKLM32);
  if IsWin64 then FindPreviousInstallation(HKLM64);
  if (PreviousDirectory <> '') and (PreviousVersion = '') then
    PreviousVersion := CustomMessage('UnknownVersion');
  Result := True;
end;

function InstallDirectory(Param: String): String;
begin
  Result := PreviousDirectory;
  if Result = '' then
    Result := ExpandConstant('{userpf}\Local Judge');
end;

procedure InitializeWizard;
#ifndef LJLite
var
  InstalledComponents: String;
#endif
begin
  UpdatePage := CreateCustomPage(wpWelcome, CustomMessage('UpdateTitle'), CustomMessage('UpdatePrompt'));
  UpdateText := TNewStaticText.Create(UpdatePage);
  UpdateText.Parent := UpdatePage.Surface;
  UpdateText.Left := 0;
  UpdateText.Top := ScaleY(8);
  UpdateText.Width := UpdatePage.SurfaceWidth;
  UpdateText.Height := ScaleY(110);
  UpdateText.AutoSize := False;
  UpdateText.WordWrap := True;
  UpdateText.Caption :=
    FmtMessage(CustomMessage('ExistingVersion'), [PreviousVersion]) + #13#10 +
    FmtMessage(CustomMessage('ExistingDirectory'), [PreviousDirectory]) + #13#10#13#10 +
    CustomMessage('UpdateDetails');
  if PreviousDirectory <> '' then
  begin
    WizardForm.DirEdit.Text := PreviousDirectory;
#ifndef LJLite
    InstalledComponents := '';
    if DirExists(AddBackslash(PreviousDirectory) + 'toolchains\mingw64') then
      InstalledComponents := 'mingw';
    if DirExists(AddBackslash(PreviousDirectory) + 'toolchains\python') then
    begin
      if InstalledComponents <> '' then
        InstalledComponents := InstalledComponents + ',';
      InstalledComponents := InstalledComponents + 'python';
    end;
    WizardSelectComponents(InstalledComponents);
#endif
  end;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (UpdatePage <> nil) and (CurPageID = UpdatePage.ID) then
    WizardForm.NextButton.Caption := CustomMessage('UpdateButton');
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  if UpdatePage = nil then
  begin
    Result := False;
    Exit;
  end;
  if PreviousDirectory = '' then
    Result := (PageID = UpdatePage.ID)
  else
    Result := IsSetupPage(PageID) or ((PageID = UpdatePage.ID) and WizardSilent);
end;

function SeedExample(Param: String): String;
begin
  if Upgrade then Result := '0' else Result := '1';
end;
