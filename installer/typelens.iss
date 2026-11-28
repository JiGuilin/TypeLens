; ============================================================
;  TypeLens installer (Inno Setup 6 / 7)
;
;  Build:  build-installer.bat
;  Output: ..\Release\TypeLens-Setup-3.0.0.exe
;
;  按当前用户安装到 %LOCALAPPDATA%\Programs\TypeLens，
;  不需要管理员权限；设置与统计数据保存在程序目录内。
; ============================================================

#define MyAppName "TypeLens"
; 版本号不再写死：从已编译的 typelens.exe 读取（来源是 typelens_version.h），
; 只需要改那一处。
#define MyAppVersion GetStringFileInfo("..\Release\typelens.exe", "FileVersion")
#define MyAppPublisher "TypeLens"
#define MyAppExeName "typelens.exe"
#define MyAppId "{{A7C1F2D4-5B8E-4F3A-9C21-6D0E4B7A8F13}"

[Setup]
AppId={#MyAppId}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppComments=Enhanced Keystroke Visualizer for Windows
DefaultDirName={localappdata}\Programs\TypeLens
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\Release
OutputBaseFilename=TypeLens-Setup-{#MyAppVersion}
SetupIconFile=..\typelens.ico
UninstallDisplayName={#MyAppName} {#MyAppVersion}
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x86 x64
MinVersion=6.1sp1
CloseApplications=yes
RestartApplications=no
; 不设 AppMutex：安装/卸载前由下面的 PrepareToInstall 直接结束正在运行的实例，
; 避免用户在程序运行时双击安装包被“程序正在运行”拦住。
VersionInfoVersion={#MyAppVersion}.0
VersionInfoCompany=TypeLens
VersionInfoDescription=TypeLens Setup
VersionInfoProductName=TypeLens
VersionInfoProductVersion={#MyAppVersion}
VersionInfoCopyright=Copyright (C) 2014 Brook Hong; TypeLens 2026

[Languages]
Name: "zh"; MessagesFile: "compiler:Default.isl"

[Messages]
SetupAppTitle=安装程序
SetupWindowTitle=安装 - %1
UninstallAppTitle=卸载
UninstallAppFullTitle=%1 卸载
WelcomeLabel1=欢迎使用 [name] 安装向导
WelcomeLabel2=即将在你的电脑上安装 [name/ver]。%n%n建议在继续之前关闭其他正在运行的程序。
WizardSelectDir=选择安装位置
SelectDirDesc=TypeLens 应该安装到哪个文件夹？
SelectDirLabel3=安装程序将把 [name] 安装到下面的文件夹。
SelectDirBrowseLabel=要继续，请单击“下一步”。如需选择其他文件夹，请单击“浏览”。
DiskSpaceMBLabel=至少需要 [mb] MB 的可用磁盘空间。
DiskSpaceGBLabel=至少需要 [gb] GB 的可用磁盘空间。
WizardSelectTasks=选择附加任务
SelectTasksDesc=需要执行哪些附加任务？
SelectTasksLabel2=请选择在安装 [name] 时要执行的附加任务，然后单击“下一步”。
WizardReady=准备安装
ReadyLabel1=安装程序已准备好开始在你的电脑上安装 [name]。
ReadyLabel2a=单击“安装”开始安装；如果希望检查或更改设置，请单击“上一步”。
ReadyLabel2b=单击“安装”开始安装。
ReadyMemoDir=安装位置：
ReadyMemoGroup=开始菜单文件夹：
ReadyMemoTasks=附加任务：
WizardInstalling=正在安装
InstallingLabel=正在安装 [name]，请稍候。
FinishedHeadingLabel=正在完成 [name] 安装向导
FinishedLabel=[name] 已安装完成。你可以通过开始菜单中的快捷方式启动程序。
ClickFinish=单击“完成”退出安装程序。
ConfirmUninstall=确定要完全卸载 %1 及其所有组件吗？
UninstallStatusLabel=正在从你的电脑中卸载 %1，请稍候。
UninstalledAll=%1 已成功卸载。
UninstalledMost=%1 卸载完成。%n%n部分内容未能删除，可能需要手动删除。
WizardUninstalling=卸载状态
StatusUninstalling=正在卸载 %1...
ButtonBack=< 上一步(&B)
ButtonNext=下一步(&N) >
ButtonInstall=安装(&I)
ButtonOK=确定
ButtonCancel=取消
ButtonYes=是(&Y)
ButtonNo=否(&N)
ButtonFinish=完成(&F)
ButtonBrowse=浏览(&B)...
ButtonWizardBrowse=浏览(&R)...

[CustomMessages]
AdditionalIcons=附加快捷方式：
CreateDesktopIcon=创建桌面快捷方式(&D)
StartupGroup=启动选项：
AutoStartApp=开机时自动启动 TypeLens
LaunchProgram=启动 TypeLens
UninstallProgram=卸载 TypeLens

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "autostart"; Description: "{cm:AutoStartApp}"; GroupDescription: "{cm:StartupGroup}"; Flags: unchecked

[Files]
Source: "..\Release\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\Release\sound\*"; DestDir: "{app}\sound"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Comment: "Enhanced Keystroke Visualizer for Windows"
Name: "{group}\{cm:UninstallProgram,TypeLens}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Comment: "Enhanced Keystroke Visualizer for Windows"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "TypeLens"; ValueData: """{app}\{#MyAppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,TypeLens}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}\sound"
Type: dirifempty; Name: "{app}"

[Code]
{ 安装/卸载前先结束正在运行的实例：TypeLens 是托盘程序，Restart Manager 探测不到窗口 }
function KillRunningApp(): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec('taskkill.exe', '/F /IM {#MyAppExeName}', '',
      SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  KillRunningApp();
  Result := '';
end;

function InitializeUninstall(): Boolean;
var
  Answer: Integer;
begin
  KillRunningApp();
  { 即使是通过托盘菜单或设置自行设置的开机启动项，也要一并清除 }
  RegDeleteValue(HKEY_CURRENT_USER,
      'Software\Microsoft\Windows\CurrentVersion\Run', 'TypeLens');

  Result := True;
  if UninstallSilent then
  begin
    { /SILENT 卸载：默认保留用户数据 }
    exit;
  end;

  Answer := MsgBox('是否同时删除设置和统计数据？' + #13#10 + #13#10 +
      'typelens.ini 与 typelens.stats 保存在程序目录中。' + #13#10 +
      '选择“是”一并删除；选择“否”保留，重新安装后可以继续使用。',
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2);
  if Answer = IDYES then
  begin
    DeleteFile(ExpandConstant('{app}\typelens.ini'));
    DeleteFile(ExpandConstant('{app}\typelens.stats'));
    DeleteFile(ExpandConstant('{app}\MiniDump.dmp'));
  end;
end;