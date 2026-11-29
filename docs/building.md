# 构建与打包

给开发者看的说明，普通使用不需要看这里。

## 环境要求

* Visual Studio 2015 及以上，或 Visual Studio Build Tools（需包含 MSBuild 与 C++ 工具集）
* 打包安装程序需要 Inno Setup 6 或 7

## 构建

```
build.bat             :: Release
build.bat Debug       :: Debug
```

`build.bat` 通过 `vswhere` 查找 MSBuild，自动匹配本机已安装的 PlatformToolset，构建完成后把 `sound` 复制到输出目录。

也可以手动构建：

```
msbuild typelens.vcxproj /p:Configuration=Release /p:Platform=Win32
```

输出：`Release\typelens.exe`（静态链接 C 运行库，不依赖 VC++ 运行库）。

## 测试

```
tests\run-storage-test.bat
```

把 `tests\stats_storage_test.cpp` 和 `stats.cpp` 一起编译成控制台程序，覆盖月度分片读写、旧文件迁移、留存、清空、单日条目上限。CI 在每次构建后自动运行。

## 目录与文件

| 文件 | 作用 |
| --- | --- |
| `typelens.cpp` / `typelens.h` | 主程序：窗口、托盘、设置界面、统计界面 |
| `keylog.cpp` / `keylog.h` | 全局键盘与鼠标钩子 |
| `stats.cpp` / `stats.h` | 统计引擎：记录、快照、留存、CSV 导出 |
| `resource.h` | 控件与资源 ID |
| `typelens.rc` | 对话框与版本资源 |
| `typelens.ico` | 程序图标（16–256 多尺寸） |
| `typelens.exe.manifest` | 公共控件 v6 / 应用清单 |
| `typelens.vcxproj` | MSBuild 项目（Win32） |
| `build.bat` | 构建脚本 |
| `installer/` | 安装脚本与 Inno Setup 脚本 |
| `tests/` | 统计存储回归测试 |
| `sound/` | 音效主题，随程序分发 |
| `docs/` | 文档 |
| `Release/` | 构建输出（未纳入版本控制） |

## 打包

两种方式，详见 `installer/README.md`：

| 方式 | 命令 | 输出 |
| --- | --- | --- |
| 用户级安装脚本 | `installer\install.cmd` | 直接装到 `%LOCALAPPDATA%\Programs\TypeLens` |
| 单文件安装包 | `installer\build-installer.bat` | `Release\TypeLens-Setup-3.0.0.exe` |

`build-installer.bat` 会自动查找 Inno Setup 7 / 6，也可以显式传入编译器路径：

```
build-installer.bat "C:\Program Files\Inno Setup 7\ISCC.exe"
```

## 发布

打 tag 即自动发布（GitHub Actions 的 `release` 工作流）：

```
git tag -a v3.0.0 -m "TypeLens 3.0.0"
git push origin v3.0.0
```

工作流会：

1. 校验 tag 与 `typelens_version.h`、`typelens.exe` 的 FileVersion 一致
2. 构建 Release 与安装包
3. 打包便携版 zip（`typelens.exe` + `sound` + `LICENSE` + `README.txt`）
4. 用刚构建的安装包生成 winget 清单，打包为 `TypeLens-Winget-<版本>.zip`
5. 生成 `SHA256SUMS.txt`
6. 创建 GitHub Release，上传全部资产

发布说明优先使用 `docs/release-notes/<tag>.md`，不存在时由 GitHub 自动生成。tag 带 `-`（如 `v3.1.0-beta`）时自动标记为预发布。

## 版本号

版本号只有一个来源：**`typelens_version.h`**。

* 修改其中的 `TYPELENS_VERSION_MAJOR` / `MINOR` / `PATCH` 与 `TYPELENS_VERSION_STRING`
* `typelens.rc` 通过 `#include "typelens_version.h"` 生成 VERSIONINFO，编译出的 exe 带版本资源
* `installer/typelens.iss` 不再写死版本，安装包版本与文件名都从 `typelens.exe` 读取
* `installer/install.ps1` 同样从 `typelens.exe` 读取版本，用于注册表显示名
* 发布时 tag 必须与 exe 版本一致，`release` 工作流会校验并直接失败

发版时别忘在 `docs/release-notes/` 下加对应的 `<tag>.md`。