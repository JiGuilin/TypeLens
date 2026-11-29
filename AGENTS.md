# TypeLens 项目约定

## 产品

- TypeLens 是 Windows 按键可视化工具，KeyCastOW 的现代化分支（MIT，保留原项目署名）。
- **版本号唯一来源**：`typelens_version.h`。其它任何地方都不要另写版本号。
- 可执行文件为 `typelens.exe`；安装包用 Inno Setup 生成。

## 构建与测试

- 构建：`cmd /c build.bat` → `Release\typelens.exe`，要求 0 warning。
- 安装包：`installer\build-installer.bat` → `Release\TypeLens-Setup-<version>.exe`。
- 统计存储测试：`cmd /c tests\run-storage-test.bat`。
- **不要自己启动 `typelens.exe` 做验证**：它会安装全局键盘钩子、抢焦点。要验证对话框/资源，用 `LoadLibraryExW(..., LOAD_LIBRARY_AS_DATAFILE)` + `CreateDialogW` 的小测试程序，或写单元测试；界面行为交给用户手测。

## 文件编码（改之前必读）

| 文件 | 编码/换行 | 备注 |
| --- | --- | --- |
| `typelens.rc`、`resource.h` | UTF-16LE | 必须用 PowerShell `UnicodeEncoding` 读写，别用普通文本工具 |
| `typelens.cpp`、`stats.cpp`、`update.cpp`、`keylog.h`、`typelens.h`、`lang.cpp` | UTF-8 **带 BOM** | 没有 BOM 时 MSVC 会误解析中文字面量 |
| `stats.cpp`、`stats.h`、`tests/*` | LF | 保持原样，避免整文件 diff |
| `installer/build-installer.bat` | LF + ASCII | cmd 能跑，改动时保持简单 |

用 PowerShell 批量替换字符串时，要用文件自身的 EOL 拼 old/new（`$eol = if($t.Contains("`r`n")){"`r`n"}else{"`n"}`），否则 `.Replace` 会静默不命中。

## 对话框资源

- 每个对话框在 `typelens.rc` 里都有**中文块和英文块（同一个 ID）**，Windows 按线程 UI 语言自动选择；改一个必须同步改另一个。
- 控件垂直对齐规律：下拉框 `y = 标签 y + 3`（DLU），两者高度差 1 DLU；挪位置时两个一起动。
- 统计窗口整体固定 `560x430`。图表往上加高时不要改窗口尺寸；注意 `IDC_STATS_SUMMARY` 是 LTEXT，背景会盖住上方控件，它的高度要跟着收。
- 关于窗口用**单选按钮**而不是下拉框（`IDC_ABOUT_LANG_AUTO/ZH/EN`、`IDC_ABOUT_FREQ_1/3/7/30`），下拉框在该窗口里出现过「点开就关、选不中」的问题。

## 多语言

- 动态字符串统一用 `lang.h` 的 `T()`；中文原文是 key，英文表在 `lang.cpp`。
- `T()` **不能**用于含内嵌 `\0` 的字符串（如文件对话框过滤器），那种用 `langIsEnglish() ? ... : ...`。
- 设置写 `typelens.ini` 的 `[KeyCastOW] language=auto|zh|en`，默认跟随系统，**重启后生效**（`langSetSetting()` 只写 ini，不动态重绘已建窗口）。
- 资源里的静态文本靠英文 `.rc` 块本地化，运行时的动态文本靠 `T()`，两者要同时覆盖。

## 更新功能

- `update.cpp` 用 GitHub API + WinHTTP；只对**安装版**（`%LOCALAPPDATA%\Programs\TypeLens`）自动下载安装，便携版只打开下载页。
- 安装前用 `SHA256SUMS.txt` 校验安装包，再静默调用 Inno Setup。
- 状态变化通过 `WM_APP_UPDATE_STATE` 通知关于窗口，**不要**用定时器轮询。
- 语言切换提示用 `WM_APP_LANG_RESTART` 投递，避免在通知回调里弹 MessageBox。

## winget

- 清单在 `packaging/winget/manifests/t/TypeLens/TypeLens/<version>/`，每次发版**只加新目录**。
- 提交 PR 时分支里**绝不能同时包含旧版本目录**，否则校验报 `more than one manifest`。
- `PackageIdentifier` 固定为 `TypeLens.TypeLens`，首次发布后不可随意更改。
- `PackageName` 用 `TypeLens - Keystroke Visualizer` / `TypeLens 按键可视化`：微软商店里已有一个同名的 TypeLens 字体浏览器（`9PM25MQ9B5KZ`），必须能区分。
- CLA 需要提交者本人在 PR 里回复 `@microsoft-github-policy-service agree`。

## 文档

- `README.md` 面向普通用户：**不要技术细节、不要代码块**。
- 截图放 `docs/screenshots/`。
- 更新说明放 `docs/release-notes/v<version>.md`，会被 CI 当作 GitHub Release 正文。

## Git 与发布

- 推送 GitHub 需要代理：`$env:HTTPS_PROXY='http://127.0.0.1:10808'`。
- 发布流程见 `.opencode/skill/release/SKILL.md`：推 `v<version>` tag 会触发 `.github/workflows/release.yml`。
