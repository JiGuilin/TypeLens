# TypeLens

**Enhanced Keystroke Visualizer for Windows** — 把按键实时显示在屏幕上，并在本机记录按键、快捷键、鼠标与应用使用统计。

录屏、直播、教学演示时把键入过程可视化；统计部分用来回顾自己的输入习惯，全部数据只保存在本机。

> English: TypeLens is an enhanced keystroke visualizer for Windows, based on
> [KeyCastOW](https://github.com/brookhong/KeyCastOW) by Brook Hong. It draws your
> keystrokes on screen and keeps local usage statistics (keys, shortcuts, mouse,
> apps, WPM). Portable, no runtime dependencies, nothing is uploaded.

## 功能

### 按键显示

* 键帽样式、字体、颜色、位置、停留时间、淡入淡出等外观设置
* 显示 `Ctrl` / `Alt` / `Shift` / `Win` 组合键，以及鼠标左右键、滚轮动作
* 可选显示小键盘灯、大小写灯状态
* 支持多显示器，显示窗口始终置顶且不抢焦点

### 显示开关

* 快捷键（默认 `Ctrl + Alt + B`）或托盘菜单 `显示按键` 随时隐藏屏幕显示
* **隐藏显示时，音效与统计照常运行** —— 需要安静录制时很有用
* 开关状态会被记住，重启后保持

### 使用统计

* 四个时间范围：今日 / 本周 / 本月 / 全部
* 按键次数、快捷键组合排行（可切换显示全部按键）
* 鼠标点击、滚轮次数、活跃时长、WPM 输入速度
* 每小时输入分布柱状图
* ANSI 104 键盘热力图
* 按应用统计（仅记录进程名，如 `Code.exe`，配合运行时解析的图标）
* CSV 导出（UTF-8 BOM，Excel 可直接打开）
* 自动留存策略 + 手动清理

### 其他

* 键盘/鼠标音效主题，可一键静音
* 开机自启、托盘常驻、单实例运行
* 便携：配置（`typelens.ini`）与数据（`typelens.stats`）都在程序目录

## 系统要求

* Windows 7 SP1 及以上，32 / 64 位
* 不依赖 .NET Framework，也不需要安装 VC++ 运行库（静态链接 C 运行库）

## 安装

三种方式，任选其一：

1. **便携**：把 `typelens.exe` 和 `sound` 文件夹放在同一目录，双击运行
2. **安装脚本**：`installer\install.cmd`，按当前用户安装到
   `%LOCALAPPDATA%\Programs\TypeLens`，不需要管理员权限
3. **安装包**：`installer\build-installer.bat` 生成
   `Release\TypeLens-Setup-3.0.0.exe`（需要 Inno Setup 6 或 7）

安装脚本的参数、卸载行为等详见 [installer/README.md](installer/README.md)。

## 使用

托盘图标右键菜单：

| 菜单项 | 说明 |
| --- | --- |
| 设置(&S)... | 打开设置窗口 |
| 统计(&T)... | 打开统计窗口 |
| 恢复默认设置(&R) | 重置所有设置项 |
| 显示按键(&D) | 显示 / 隐藏屏幕按键（快捷键默认 `Ctrl + Alt + B`） |
| 静音音效(&M) | 音效开关 |
| 开机自启(&A) | 开机自动运行 |
| 显示小键盘灯(&N) | 小键盘灯状态提示 |
| 显示大小写灯(&C) | Caps Lock 状态提示 |
| 打开屏幕键盘(&K) | 启动系统 `osk.exe` |
| 关于(&A)... | 版本与授权信息 |
| 退出(&X) | 退出程序 |

设置窗口分为 5 页：

| 标签 | 内容 |
| --- | --- |
| 显示 | 显示开关、快捷键、开机自启、键帽停留时间等 |
| 外观 | 字体、颜色、键帽样式、位置、预览 |
| 行为 | 组合键与鼠标显示、按键过滤等 |
| 音效 | 键盘/鼠标音效主题与音量 |
| 统计 | 统计开关、按应用统计、留存策略、打开统计窗口 |

## 统计

数据只保存在本机，不上传，也不需要联网。

**数据位置**

| 文件 | 位置 |
| --- | --- |
| `typelens.stats` | 程序目录（首选）；程序目录不可写时回退到 `%APPDATA%\TypeLens\typelens.stats` |
| `typelens.ini` | 程序目录 |

**不统计的内容**

* 注入事件（自动化工具、远程桌面等模拟的输入）
* 按住不放产生的自动重复（只计首次按下）
* 输入内容与输入顺序
* 窗口标题、文档名、任何文本内容

字段定义、WPM 口径、CSV 格式、留存与清理规则见 [docs/statistics.md](docs/statistics.md)。

## 项目结构

```
typelens.cpp / .h        主程序：窗口、托盘、设置、统计界面
keylog.cpp / .h          全局键盘与鼠标钩子
stats.cpp / .h           统计引擎：记录、快照、留存、CSV 导出
resource.h               控件与资源 ID
typelens.rc              对话框与版本资源
typelens.ico             程序图标（16–256 多尺寸）
typelens.exe.manifest    公共控件 v6 / 应用清单
typelens.vcxproj         MSBuild 项目（Win32）
build.bat                构建脚本
installer/               安装脚本与 Inno Setup 脚本
sound/                   音效主题（随程序分发）
Release/                 构建输出（未纳入版本控制）
```

## 构建

需要 Visual Studio 2015+ 或 Visual Studio Build Tools（需包含 MSBuild 与 C++ 工具集）。

```
build.bat             :: Release
build.bat Debug       :: Debug
```

`build.bat` 会用 `vswhere` 查找 MSBuild，自动选择本机已安装的 PlatformToolset，并把 `sound` 复制到输出目录。

也可以手动构建：

```
msbuild typelens.vcxproj /p:Configuration=Release /p:Platform=Win32
```

输出：`Release\typelens.exe`。

## 从旧版本升级

* 本版本改名为 TypeLens 3.0：可执行文件 `typelens.exe`，配置 `typelens.ini`，数据 `typelens.stats`
* 旧版 `keycastow.*` 文件**不会自动迁移**，需要手动重命名（配置文件内的段名仍是 `[KeyCastOW]`）
* 开机自启的注册表值改为 `TypeLens`，升级后请在设置里重新勾选一次

## 授权与致谢

基于 Brook Hong 的 [KeyCastOW](https://github.com/brookhong/KeyCastOW)（MIT License，Copyright (c) 2014 Brook Hong）。

TypeLens 保留原作者的版权声明；再分发时请一并保留本说明与许可信息。音效素材随 `sound` 目录分发，条件见各音效包内的说明文件。