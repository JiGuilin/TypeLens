<#
.SYNOPSIS
    生成 TypeLens 的 winget 清单（4 个 YAML）。

.DESCRIPTION
    从已构建的安装包生成清单：版本号、下载地址、SHA256、发布日期自动填入，
    其余字段沿用固定模板。默认写入 packaging\winget\manifests\t\TypeLens\TypeLens\<版本>\，
    可以直接复制到 microsoft/winget-pkgs 提 PR。

    发版工作流会调用同一脚本，并把结果打包成 Release 资产。

.PARAMETER Version
    版本号，例如 3.0.1（不带 v 前缀）。

.PARAMETER SetupPath
    安装包路径，默认 Release\TypeLens-Setup-<版本>.exe。

.PARAMETER OutDir
    输出目录，默认仓库内的 packaging\winget\manifests\t\TypeLens\TypeLens\<版本>。

.PARAMETER ReleaseDate
    发布日（UTC，yyyy-MM-dd），默认当天。

.PARAMETER Validate
    生成后调用 winget validate 校验（本机需安装 winget）。

.EXAMPLE
    packaging\winget\new-manifest.ps1 -Version 3.0.3 -Validate
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Version,
    [string]$SetupPath,
    [string]$OutDir,
    [string]$ReleaseDate,
    [switch]$Validate
)

$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $SetupPath)   { $SetupPath = Join-Path $repoRoot "Release\TypeLens-Setup-$Version.exe" }
if (-not $OutDir)      { $OutDir = Join-Path $repoRoot "packaging\winget\manifests\t\TypeLens\TypeLens\$Version" }
if (-not $ReleaseDate) { $ReleaseDate = (Get-Date).ToUniversalTime().ToString('yyyy-MM-dd') }

if ($Version -notmatch '^\d+\.\d+\.\d+$') {
    throw "版本号格式不对：$Version（应为 3.0.1 这种）"
}
if (-not (Test-Path -LiteralPath $SetupPath)) {
    throw "找不到安装包：$SetupPath（先运行 build.bat 和 installer\build-installer.bat）"
}

$sha = [System.Security.Cryptography.SHA256]::Create()
try {
    $stream = [System.IO.File]::OpenRead($SetupPath)
    try {
        $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant()
    } finally {
        $stream.Dispose()
    }
} finally {
    $sha.Dispose()
}

$installerUrl = "https://github.com/JiGuilin/TypeLens/releases/download/v$Version/TypeLens-Setup-$Version.exe"
$notesUrl     = "https://github.com/JiGuilin/TypeLens/releases/tag/v$Version"

$versionYaml = @'
# yaml-language-server: $schema=https://aka.ms/winget-manifest.version.1.6.0.schema.json
PackageIdentifier: TypeLens.TypeLens
PackageVersion: @VERSION@
DefaultLocale: en-US
ManifestType: version
ManifestVersion: 1.6.0
'@

$installerYaml = @'
# yaml-language-server: $schema=https://aka.ms/winget-manifest.installer.1.6.0.schema.json
PackageIdentifier: TypeLens.TypeLens
PackageVersion: @VERSION@
InstallerType: inno
Scope: user
InstallerLocale: zh-CN
InstallModes:
  - interactive
  - silent
  - silentWithProgress
UpgradeBehavior: install
ReleaseDate: @RELEASEDATE@
Installers:
  - Architecture: x86
    InstallerUrl: @INSTALLERURL@
    InstallerSha256: @SHA256@
    AppsAndFeaturesEntries:
      - DisplayName: TypeLens @VERSION@
        Publisher: TypeLens
        DisplayVersion: @VERSION@
ManifestType: installer
ManifestVersion: 1.6.0
'@

$localeEnYaml = @'
# yaml-language-server: $schema=https://aka.ms/winget-manifest.defaultLocale.1.6.0.schema.json
PackageIdentifier: TypeLens.TypeLens
PackageVersion: @VERSION@
PackageLocale: en-US
Publisher: TypeLens
PublisherUrl: https://github.com/JiGuilin
PublisherSupportUrl: https://github.com/JiGuilin/TypeLens/issues
PrivacyUrl: https://jiguilin.github.io/TypeLens/privacy.html
Author: JiGuilin
PackageName: TypeLens
PackageUrl: https://jiguilin.github.io/TypeLens/
License: MIT
LicenseUrl: https://github.com/JiGuilin/TypeLens/blob/master/LICENSE
Copyright: Copyright (C) 2014 Brook Hong; TypeLens 2026
ShortDescription: Windows keystroke visualizer that also keeps local typing statistics.
Description: |-
  TypeLens displays your keystrokes on screen while recording screencasts, streaming or giving demos,
  and keeps local statistics about keys, shortcuts, mouse usage and applications.

  Highlights:
  - Keystroke display: keycap style, font, colors, position and timing; modifier combos, mouse buttons and wheel, numpad and caps indicators
  - Toggle the on-screen display with Ctrl+Alt+B; sounds and statistics keep running while it is hidden
  - Statistics: today / this week / this month / all time, key counts, shortcut ranking, mouse, active time and WPM
  - Hourly chart and ANSI 104 heatmap; per-app totals store the process name only
  - CSV export, retention of 3/6/12 months or forever

  No telemetry. Statistics stay local; the optional update check only contacts GitHub. Statistics never include typed text, key order or window titles.
Tags:
  - keystroke
  - visualizer
  - screen-capture
  - statistics
  - productivity
  - open-source
ReleaseNotesUrl: @NOTESURL@
ManifestType: defaultLocale
ManifestVersion: 1.6.0
'@

$localeZhYaml = @'
# yaml-language-server: $schema=https://aka.ms/winget-manifest.locale.1.6.0.schema.json
PackageIdentifier: TypeLens.TypeLens
PackageVersion: @VERSION@
PackageLocale: zh-CN
Publisher: TypeLens
PublisherUrl: https://github.com/JiGuilin
PublisherSupportUrl: https://github.com/JiGuilin/TypeLens/issues
PrivacyUrl: https://jiguilin.github.io/TypeLens/privacy.html
Author: JiGuilin
PackageName: TypeLens
PackageUrl: https://jiguilin.github.io/TypeLens/
License: MIT
LicenseUrl: https://github.com/JiGuilin/TypeLens/blob/master/LICENSE
Copyright: Copyright (C) 2014 Brook Hong; TypeLens 2026
ShortDescription: 把按键实时显示在屏幕上，并在本机记录输入统计的 Windows 工具。
Description: |-
  TypeLens 是一款 Windows 按键可视化工具，录屏、直播或演示时把键入过程实时显示在屏幕上，
  并在本机记录按键、快捷键、鼠标与应用使用统计。

  主要功能：
  - 按键显示：键帽样式、字体、颜色、位置与停留时间可调，支持组合键、鼠标按键与滚轮、小键盘与大小写灯
  - 显示开关：默认 Ctrl+Alt+B 隐藏屏幕按键，隐藏后音效与统计继续运行
  - 使用统计：今日/本周/本月/全部，按键次数、快捷键排行、鼠标、活跃时长、WPM
  - 每小时柱状图与 ANSI 104 键盘热力图，按应用统计只记录进程名
  - CSV 导出、3/6/12 个月或永久留存

  统计只保存在本机；更新检查可选，只访问 GitHub。不记录输入内容与顺序。
Tags:
  - keystroke
  - visualizer
  - screen-capture
  - statistics
  - productivity
  - open-source
ReleaseNotesUrl: @NOTESURL@
ManifestType: locale
ManifestVersion: 1.6.0
'@

function Expand-Template {
    param([string]$Template)
    $text = $Template.
        Replace('@VERSION@', $Version).
        Replace('@RELEASEDATE@', $ReleaseDate).
        Replace('@INSTALLERURL@', $installerUrl).
        Replace('@SHA256@', $hash.ToUpperInvariant()).
        Replace('@NOTESURL@', $notesUrl)
    return ($text -replace "`r`n", "`n")
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding($false)
$files = @{
    'TypeLens.TypeLens.yaml'                = $versionYaml
    'TypeLens.TypeLens.installer.yaml'      = $installerYaml
    'TypeLens.TypeLens.locale.en-US.yaml'   = $localeEnYaml
    'TypeLens.TypeLens.locale.zh-CN.yaml'   = $localeZhYaml
}
foreach ($name in $files.Keys) {
    $path = Join-Path $OutDir $name
    [System.IO.File]::WriteAllText($path, (Expand-Template $files[$name]), $utf8)
}

Write-Host "winget manifests written to: $OutDir"
Write-Host "  version : $Version"
Write-Host "  shipped : $([System.IO.Path]::GetFileName($SetupPath))"
Write-Host "  sha256  : $hash"
Write-Host "  date    : $ReleaseDate"

if ($Validate) {
    $winget = Get-Command winget -ErrorAction SilentlyContinue
    if (-not $winget) {
        Write-Warning '未找到 winget，跳过校验'
    } else {
        winget validate --manifest $OutDir
        if ($LASTEXITCODE -ne 0) {
            throw "winget validate 失败（退出码 $LASTEXITCODE）"
        }
    }
}