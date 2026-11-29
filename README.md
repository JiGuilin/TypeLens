# TypeLens

**Enhanced Keystroke Visualizer for Windows** — 把按键实时显示在屏幕上，并在本机记录按键、快捷键、鼠标与应用使用统计。

录屏、直播、教学演示时把键入过程可视化；统计部分用来回顾自己的输入习惯，全部数据只保存在本机。

> English: TypeLens is an enhanced keystroke visualizer for Windows, based on
> [KeyCastOW](https://github.com/brookhong/KeyCastOW) by Brook Hong. It draws your
> keystrokes on screen and keeps local usage statistics (keys, shortcuts, mouse,
> apps, WPM). Portable, no runtime dependencies, nothing is uploaded.

项目主页：https://jiguilin.github.io/TypeLens/

## 界面截图

**按键显示（可叠加在录屏画面上）**

![按键显示效果](docs/screenshots/overlay.png)

**设置窗口**

![设置窗口](docs/screenshots/settings.png)

**统计窗口**

![统计窗口](docs/screenshots/statistics.png)

**关于**

![关于窗口](docs/screenshots/about.png)

## 功能

### 按键显示

* 键帽样式、字体、颜色、位置、停留时间、淡入淡出等外观设置
* 显示 Ctrl / Alt / Shift / Win 组合键，以及鼠标左右键、滚轮动作
* 可选显示小键盘灯、大小写灯状态
* 多显示器可用，显示窗口始终置顶且不抢焦点

### 显示开关

* 快捷键（默认 Ctrl + Alt + B）或托盘菜单「显示按键」随时隐藏屏幕显示
* 隐藏显示时，音效与统计照常运行 —— 需要安静录制时很有用
* 开关状态会被记住，重启后保持

### 使用统计

* 四个时间范围：今日 / 本周 / 本月 / 全部
* 按键次数、快捷键组合排行（可切换显示全部按键）
* 鼠标点击、滚轮次数、活跃时长、WPM 输入速度
* 每小时输入分布柱状图
* ANSI 104 键盘热力图
* 按应用统计（只记录进程名，配合运行时解析的图标）
* CSV 导出（按当前范围或全部），Excel 可直接打开
* 自动留存策略 + 手动清理

### 其他

* 键盘/鼠标音效主题，可一键静音
* 开机自启、托盘常驻、单实例运行
* 便携：配置与数据都保存在程序目录

## 系统要求

* Windows 7 SP1 及以上，32 / 64 位
* 不依赖 .NET Framework，也不需要额外安装 VC++ 运行库

## 安装

**安装包**：在 [Releases](https://github.com/JiGuilin/TypeLens/releases/latest) 下载安装程序，运行后按提示完成安装。默认安装到 %LOCALAPPDATA%\Programs\TypeLens，不需要管理员权限。

**便携版**：在 Releases 下载便携版压缩包，解压后直接运行 typelens.exe。

## 使用

托盘图标右键菜单：

| 菜单项 | 说明 |
| --- | --- |
| 设置... | 打开设置窗口 |
| 统计... | 打开统计窗口 |
| 恢复默认设置 | 重置所有设置项 |
| 显示按键 | 显示 / 隐藏屏幕按键（快捷键默认 Ctrl + Alt + B） |
| 静音音效 | 音效开关 |
| 开机自启 | 开机自动运行 |
| 显示小键盘灯 | 小键盘灯状态提示 |
| 显示大小写灯 | Caps Lock 状态提示 |
| 打开屏幕键盘 | 启动系统屏幕键盘 |
| 关于 | 版本与授权信息 |
| 退出 | 退出程序 |

设置窗口分为 5 页：

| 标签 | 内容 |
| --- | --- |
| 显示 | 显示开关、快捷键、开机自启、键帽停留时间 |
| 外观 | 字体、颜色、键帽样式、位置、预览 |
| 行为 | 组合键与鼠标显示、按键过滤 |
| 音效 | 键盘/鼠标音效主题与音量 |
| 统计 | 统计开关、按应用统计、留存策略、打开统计窗口 |

## 统计

统计数据只保存在本机，不会上传。更新检查是可选的：开启后会访问 GitHub 的 release 页面比对版本并下载安装包，不发送统计数据或输入内容。

| 文件 | 位置 |
| --- | --- |
| 统计数据 | 程序目录，按月分片（typelens.YYYY-MM.stats）；不可写时回退到 %APPDATA%\TypeLens |
| 配置文件 typelens.ini | 程序目录 |

不会记录：注入事件（自动化、远程输入）、按住不放的自动重复、输入内容与顺序、窗口标题或任何文本内容。

字段定义、WPM 口径、CSV 格式与留存规则见 [docs/statistics.md](docs/statistics.md)。

## 从旧版本升级

* 程序已改名为 TypeLens，旧版 KeyCastOW 的配置文件与统计数据不会自动迁移，需要保留时请手动改名
* 开机自启项有变化，升级后请在设置里重新勾选一次

## 授权与致谢

基于 Brook Hong 的 [KeyCastOW](https://github.com/brookhong/KeyCastOW)（MIT License，Copyright (c) 2014 Brook Hong）。

TypeLens 保留原作者的版权声明；再分发时请一并保留本说明与许可信息。完整许可文本见 [LICENSE](LICENSE)。音效素材随 sound 目录分发，条件见各音效包内的说明文件。