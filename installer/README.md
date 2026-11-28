# TypeLens 安装脚本

两种安装方式，二选一。

## 1. 直接安装（无需任何额外工具）

双击 `install.cmd`，或命令行运行：

```
install.cmd
install.cmd -AutoStart -DesktopShortcut
```

参数：

| 参数 | 说明 |
| --- | --- |
| `-InstallDir <目录>` | 安装目录，默认 `%LOCALAPPDATA%\Programs\TypeLens` |
| `-SourceDir <目录>` | 程序文件来源，默认 `..\Release` |
| `-StartMenuDir <目录>` | 开始菜单目录，默认当前用户“开始菜单\程序” |
| `-AutoStart` | 安装后设置开机自动启动 |
| `-DesktopShortcut` | 创建桌面快捷方式 |
| `-Quiet` | 不输出进度信息 |

等价于手动执行（绕过执行策略，不需要改系统设置）：

```
powershell -NoProfile -ExecutionPolicy Bypass -File install.ps1
```

安装内容：

* 复制 `typelens.exe`、`sound` 音效包、`README.md` 到安装目录
* 开始菜单 `TypeLens` 文件夹：`TypeLens` 快捷方式 + `卸载 TypeLens`
* “设置 → 应用 → 已安装的应用”中的 TypeLens 条目
* 生成 `uninstall.ps1`（卸载程序）

特点：

* 按当前用户安装，**不需要管理员权限**，不写 Program Files
* 设置和统计（`typelens.ini` / `typelens.stats`）保存在安装目录，卸载时询问是否保留
* 卸载会清理快捷方式、开机启动项和卸载注册项；`-Quiet -RemoveData` 可静默全清。
卸载时默认**保留** `typelens.ini` / `typelens.stats`，目录会保留，重新安装到同一位置即可继续使用。

## 2. 生成单文件 setup.exe（需要 Inno Setup 6 或 7）

先安装 [Inno Setup](https://jrsoftware.org/isdl.php)，然后：

```
build-installer.bat
```

输出：`..\Release\TypeLens-Setup-3.0.0.exe`

脚本会依次查找 Inno Setup 7 / 6 的默认安装目录和卸载注册表项；装在别处时可以显式指定：

```
build-installer.bat "D:\Tools\Inno Setup 7\ISCC.exe"
```

也可以设置环境变量 `ISCC` 指向编译器路径。

`typelens.iss` 的行为与方式 1 一致：

* 默认安装到 `%LOCALAPPDATA%\Programs\TypeLens`（`PrivilegesRequired=lowest`）
* 可选任务：桌面快捷方式、开机自动启动
* 安装/卸载前自动结束正在运行的 `typelens.exe`
* 卸载时询问是否删除 `typelens.ini` / `typelens.stats`；静默卸载默认保留
* 安装包内嵌 `typelens.ico`，控制面板显示 TypeLens 图标

修改版本号时，同时更新 `typelens.iss` 顶部的 `MyAppVersion` 和 `VersionInfoVersion`。

## 注意

* 安装脚本按“用户级”设计：程序目录必须可写，否则设置无法保存（统计数据会回退到 `%APPDATA%\TypeLens`）
* 若要装到 `Program Files`，需要改成管理员安装并调整数据目录，当前版本不建议
* 本目录的 `install.ps1` 以 UTF-8 BOM 保存；用编辑器修改后请保留 BOM，否则 Windows PowerShell 5.1 会读成乱码