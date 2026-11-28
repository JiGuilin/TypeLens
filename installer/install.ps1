<#
.SYNOPSIS
    TypeLens 安装脚本（按当前用户安装，无需管理员权限）

.DESCRIPTION
    把 TypeLens 复制到用户目录、创建开始菜单/桌面快捷方式、写入“应用和功能”卸载项。
    设置与统计数据（typelens.ini / typelens.stats）保存在安装目录内，卸载时可选择保留。

.PARAMETER InstallDir
    安装目录，默认 %LOCALAPPDATA%\Programs\TypeLens

.PARAMETER SourceDir
    程序文件来源目录，默认 ..\Release

.PARAMETER StartMenuDir
    开始菜单目录，默认当前用户的“开始菜单\程序”

.PARAMETER AutoStart
    安装后设置开机自动启动

.PARAMETER DesktopShortcut
    创建桌面快捷方式

.PARAMETER Quiet
    不显示进度信息

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1 -AutoStart -DesktopShortcut
#>
[CmdletBinding()]
param(
    [string]$InstallDir,
    [string]$SourceDir,
    [string]$StartMenuDir,
    [switch]$AutoStart,
    [switch]$DesktopShortcut,
    [switch]$Quiet
)

$ErrorActionPreference = 'Stop'

$appName    = 'TypeLens'
$exeName    = 'typelens.exe'

$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $SourceDir)    { $SourceDir = Join-Path $repoRoot 'Release' }
if (-not $InstallDir)   { $InstallDir = Join-Path $env:LOCALAPPDATA 'Programs\TypeLens' }
if (-not $StartMenuDir) { $StartMenuDir = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs' }

$SourceDir    = [System.IO.Path]::GetFullPath($SourceDir)
$InstallDir   = [System.IO.Path]::GetFullPath($InstallDir).TrimEnd('\')
$StartMenuDir = [System.IO.Path]::GetFullPath($StartMenuDir)

$sourceExe = Join-Path $SourceDir $exeName
if (-not (Test-Path -LiteralPath $sourceExe)) {
    throw "找不到 $exeName（$sourceExe）。请先运行 build.bat 编译。"
}

# 版本号来自程序资源（typelens_version.h），不再写死在脚本里
$versionInfo = (Get-Item -LiteralPath $sourceExe).VersionInfo
$appVersion = $versionInfo.ProductVersion
if (-not $appVersion) { $appVersion = $versionInfo.FileVersion }
if (-not $appVersion) { throw "$exeName 缺少版本信息，无法确定版本号。" }

function Write-Step {
    param([string]$Text)
    if (-not $Quiet) { Write-Host $Text }
}

# 不依赖 Get-FileHash / Measure-Object：某些环境下 PowerShell 模块自动加载会失败
function Get-Sha256 {
    param([string]$Path)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $stream = [System.IO.File]::OpenRead($Path)
        try {
            return [BitConverter]::ToString($sha.ComputeHash($stream))
        } finally {
            $stream.Dispose()
        }
    } finally {
        $sha.Dispose()
    }
}

function Get-DirSizeKb {
    param([string]$Path)
    if (-not [System.IO.Directory]::Exists($Path)) { return 0 }
    $total = [long]0
    foreach ($file in [System.IO.Directory]::GetFiles($Path, '*', [System.IO.SearchOption]::AllDirectories)) {
        $total += (New-Object System.IO.FileInfo $file).Length
    }
    return [int]($total / 1KB)
}

# 安装目标不能是程序来源目录本身
if ($InstallDir -eq $SourceDir.TrimEnd('\')) {
    throw "安装目录不能与来源目录相同：$InstallDir"
}

Write-Step ''
Write-Step "$appName $appVersion 安装程序"
Write-Step "  安装目录 : $InstallDir"
Write-Step "  来源目录 : $SourceDir"
Write-Step ''

# ---- 1. 关闭正在运行的实例 ----------------------------------------------
$running = Get-Process -Name ([System.IO.Path]::GetFileNameWithoutExtension($exeName)) -ErrorAction SilentlyContinue
if ($running) {
    Write-Step '正在关闭已运行的 TypeLens ...'
    $running | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 500
}

# ---- 2. 复制程序文件 ----------------------------------------------------
Write-Step '正在复制程序文件 ...'
New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item -LiteralPath $sourceExe -Destination (Join-Path $InstallDir $exeName) -Force

$sourceSound = Join-Path $SourceDir 'sound'
if (Test-Path -LiteralPath $sourceSound) {
    $destSound = Join-Path $InstallDir 'sound'
    if (Test-Path -LiteralPath $destSound) {
        Remove-Item -LiteralPath $destSound -Recurse -Force
    }
    Copy-Item -LiteralPath $sourceSound -Destination $destSound -Recurse -Force
}

foreach ($doc in @('LICENSE')) {
    $src = Join-Path $repoRoot $doc
    if (Test-Path -LiteralPath $src) {
        Copy-Item -LiteralPath $src -Destination $InstallDir -Force
    }
}

# 校验复制结果
$srcHash = Get-Sha256 -Path $sourceExe
$dstHash = Get-Sha256 -Path (Join-Path $InstallDir $exeName)
if ($srcHash -ne $dstHash) {
    throw '复制校验失败：安装后的 typelens.exe 与源文件不一致。'
}

# ---- 3. 快捷方式 --------------------------------------------------------
Write-Step '正在创建快捷方式 ...'
$installExe     = Join-Path $InstallDir $exeName
$startMenuFolder = Join-Path $StartMenuDir $appName
$startMenuLnk   = Join-Path $startMenuFolder "$appName.lnk"
$uninstLnk      = Join-Path $startMenuFolder '卸载 TypeLens.lnk'
$desktopLnk     = Join-Path ([Environment]::GetFolderPath('Desktop')) "$appName.lnk"
$uninstallPath  = Join-Path $InstallDir 'uninstall.ps1'

function New-Shortcut {
    param(
        [string]$Path,
        [string]$Target,
        [string]$Arguments = '',
        [string]$Description = ''
    )
    $parent = Split-Path -Parent $Path
    if (-not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    $shell = New-Object -ComObject WScript.Shell
    try {
        $lnk = $shell.CreateShortcut($Path)
        $lnk.TargetPath       = $Target
        if ($Arguments) {
            $lnk.Arguments    = $Arguments
        }
        $lnk.WorkingDirectory = Split-Path -Parent $Target
        $lnk.IconLocation     = "$Target,0"
        $lnk.Description      = $Description
        $lnk.Save()
    } finally {
        [void][Runtime.InteropServices.Marshal]::ReleaseComObject($shell)
    }
}

New-Shortcut -Path $startMenuLnk -Target $installExe `
    -Description 'TypeLens - Enhanced Keystroke Visualizer'

if ($DesktopShortcut) {
    New-Shortcut -Path $desktopLnk -Target $installExe `
        -Description 'TypeLens - Enhanced Keystroke Visualizer'
} elseif (Test-Path -LiteralPath $desktopLnk) {
    Remove-Item -LiteralPath $desktopLnk -Force
}

# ---- 4. 生成卸载程序 ----------------------------------------------------
Write-Step '正在生成卸载程序 ...'

$uninstallTemplate = @'
<#
    TypeLens 卸载程序（由安装程序生成）
    用法：
        powershell -NoProfile -ExecutionPolicy Bypass -File uninstall.ps1
    可选：
        -KeepData    保留设置和统计数据
        -RemoveData  同时删除设置和统计数据
        -Quiet       不显示提示
#>
param(
    [switch]$KeepData,
    [switch]$RemoveData,
    [switch]$Quiet
)

$ErrorActionPreference = 'SilentlyContinue'

$appName      = '@APP_NAME@'
$appVersion   = '@APP_VERSION@'
$exeName      = '@EXE_NAME@'
$appDir       = '@APP_DIR@'
$startMenuLnk = '@START_MENU_LNK@'
$uninstLnk    = '@UNINSTALL_LNK@'
$startMenuFolder = '@START_MENU_FOLDER@'
$desktopLnk   = '@DESKTOP_LNK@'

function Show-Question {
    param([string]$Text)
    try {
        Add-Type -AssemblyName System.Windows.Forms -ErrorAction Stop
        $answer = [System.Windows.Forms.MessageBox]::Show(
            $Text, "$appName 卸载",
            [System.Windows.Forms.MessageBoxButtons]::YesNo,
            [System.Windows.Forms.MessageBoxIcon]::Question)
        return ($answer -eq [System.Windows.Forms.DialogResult]::Yes)
    } catch {
        $text = Read-Host "$Text (Y/N)"
        return ($text -match '^(y|Y)')
    }
}

if (-not $Quiet) { Write-Host "正在卸载 $appName $appVersion ..." }

# 关闭正在运行的程序
Get-Process -Name ([System.IO.Path]::GetFileNameWithoutExtension($exeName)) -ErrorAction SilentlyContinue |
    Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Milliseconds 500

# 删除快捷方式
foreach ($lnk in @($startMenuLnk, $uninstLnk, $desktopLnk)) {
    if ($lnk -and (Test-Path -LiteralPath $lnk)) {
        Remove-Item -LiteralPath $lnk -Force
    }
}
if ($startMenuFolder -and (Test-Path -LiteralPath $startMenuFolder)) {
    if ([System.IO.Directory]::GetFileSystemEntries($startMenuFolder).Length -eq 0) {
        Remove-Item -LiteralPath $startMenuFolder -Force
    }
}

# 删除开机启动项
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
if (Test-Path -Path $runKey) {
    Remove-ItemProperty -Path $runKey -Name $appName -ErrorAction SilentlyContinue
}

# 删除“应用和功能”里的卸载项
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\TypeLens'
if (Test-Path -Path $uninstallKey) {
    Remove-Item -Path $uninstallKey -Recurse -Force
}

# 删除程序文件（保留 or 删除用户数据由下面的选择决定）
$programFiles = @(
    (Join-Path $appDir 'typelens.exe'),
    (Join-Path $appDir 'uninstall.ps1'),
    (Join-Path $appDir 'uninstall.cmd'),
    (Join-Path $appDir 'README.md'),
    (Join-Path $appDir 'LICENSE'),
    (Join-Path $appDir 'MiniDump.dmp')
)
foreach ($file in $programFiles) {
    if (Test-Path -LiteralPath $file) {
        Remove-Item -LiteralPath $file -Force
    }
}
$soundDir = Join-Path $appDir 'sound'
if (Test-Path -LiteralPath $soundDir) {
    Remove-Item -LiteralPath $soundDir -Recurse -Force
}

# 设置与统计数据
$dataFiles = @(
    (Join-Path $appDir 'typelens.ini'),
    (Join-Path $appDir 'typelens.stats')
)
$doRemoveData = $false
if ($KeepData) {
    $doRemoveData = $false
} elseif ($RemoveData) {
    $doRemoveData = $true
} elseif ($Quiet) {
    $doRemoveData = $false
} else {
    $doRemoveData = Show-Question ('是否同时删除设置和统计数据？' + "`n`n" + '选择「是」一并删除；选择「否」保留 typelens.ini 与 typelens.stats，重新安装后可以继续使用。')
}
if ($doRemoveData) {
    foreach ($file in $dataFiles) {
        if (Test-Path -LiteralPath $file) {
            Remove-Item -LiteralPath $file -Force
        }
    }
}

# 退出程序目录后再删除目录（脚本自身也在此目录中）
Set-Location -LiteralPath $env:TEMP
$cleanup = Join-Path $env:TEMP ('typelens-uninstall-' + [guid]::NewGuid().ToString('N') + '.cmd')
if ($doRemoveData) {
    $lines = @(
        '@echo off',
        'for /l %%i in (1,1,20) do (',
        '  rmdir /s /q "@APP_DIR@" 2>nul',
        '  if not exist "@APP_DIR@" goto done',
        '  ping -n 2 127.0.0.1 >nul',
        ')',
        ':done',
        'del /f /q "%~f0"'
    )
} else {
    # 保留数据：目录里还有 typelens.ini / typelens.stats，rmdir 会失败，目录保留是预期行为
    $lines = @(
        '@echo off',
        'ping -n 2 127.0.0.1 >nul',
        'rmdir "@APP_DIR@" 2>nul',
        'del /f /q "%~f0"'
    )
}
Set-Content -LiteralPath $cleanup -Value $lines -Encoding ASCII
Start-Process -FilePath 'cmd.exe' -ArgumentList '/c', ('"' + $cleanup + '"') -WindowStyle Hidden

if (-not $Quiet) {
    if ($doRemoveData) {
        Write-Host "$appName 已卸载（设置和统计数据已删除）。"
    } else {
        Write-Host "$appName 已卸载，设置和统计数据保留在 $appDir。"
    }
}
'@

$uninstallText = $uninstallTemplate.
    Replace('@APP_NAME@', $appName).
    Replace('@APP_VERSION@', $appVersion).
    Replace('@EXE_NAME@', $exeName).
    Replace('@APP_DIR@', $InstallDir).
    Replace('@START_MENU_LNK@', $startMenuLnk).
    Replace('@UNINSTALL_LNK@', $uninstLnk).
    Replace('@START_MENU_FOLDER@', $startMenuFolder).
    Replace('@DESKTOP_LNK@', $desktopLnk)

[System.IO.File]::WriteAllText($uninstallPath, $uninstallText,
    (New-Object System.Text.UTF8Encoding($true)))

New-Shortcut -Path $uninstLnk -Target 'powershell.exe' `
    -Arguments ('-NoProfile -ExecutionPolicy Bypass -File "' + $uninstallPath + '"') `
    -Description '卸载 TypeLens'

# ---- 5. “应用和功能”卸载项 ---------------------------------------------
Write-Step '正在注册卸载信息 ...'
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\TypeLens'
if (-not (Test-Path -Path $uninstallKey)) {
    New-Item -Path $uninstallKey -Force | Out-Null
}

$totalKb = Get-DirSizeKb -Path $InstallDir

$uninstallCommand = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "' + $uninstallPath + '"'
$uninstallValues = [ordered]@{
    DisplayName     = "$appName $appVersion"
    DisplayVersion  = $appVersion
    Publisher       = $appName
    Comments        = 'Enhanced Keystroke Visualizer for Windows'
    InstallLocation = $InstallDir
    DisplayIcon     = "$installExe,0"
    UninstallString = $uninstallCommand
    NoModify        = 1
    NoRepair        = 1
    EstimatedSize   = [int]$totalKb
    InstallDate     = (Get-Date -Format 'yyyyMMdd')
}
foreach ($name in $uninstallValues.Keys) {
    $value = $uninstallValues[$name]
    if ($value -is [int]) {
        New-ItemProperty -Path $uninstallKey -Name $name -Value $value -PropertyType DWord -Force | Out-Null
    } else {
        New-ItemProperty -Path $uninstallKey -Name $name -Value ([string]$value) -PropertyType String -Force | Out-Null
    }
}

# ---- 6. 开机自启（可选） ------------------------------------------------
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
if ($AutoStart) {
    if (-not (Test-Path -Path $runKey)) {
        New-Item -Path $runKey -Force | Out-Null
    }
    Set-ItemProperty -Path $runKey -Name $appName -Value ('"' + $installExe + '"')
    Write-Step '已设置开机自动启动。'
}

# ---- 7. 完成 ------------------------------------------------------------
$installedKb = Get-DirSizeKb -Path $InstallDir

Write-Step ''
Write-Step "$appName $appVersion 安装完成"
Write-Step "  安装目录 : $InstallDir"
Write-Step "  占用空间 : $installedKb KB"
Write-Step "  快捷方式 : $startMenuLnk"
if ($DesktopShortcut) { Write-Step "  桌面快捷方式 : $desktopLnk" }
Write-Step "  开机自启 : $(if ($AutoStart) { '已开启' } else { '未更改' })"
Write-Step '  卸载入口 : 设置 → 应用 → 已安装的应用 → TypeLens'
Write-Step ''