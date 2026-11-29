---
name: release
description: Cut a TypeLens release end to end: bump the version, build, run the storage tests, package the installer, write the release notes, tag and push, verify the CI assets and SHA256 values, then prepare and submit the winget manifest update. Use when asked to release, publish or ship a new TypeLens version.
---

# TypeLens 发版流程

按顺序执行，每一步确认通过再进入下一步。所有路径相对仓库根目录 `D:\Github\KeyCastOW`。

## 1. 改版本号

只改 `typelens_version.h`（唯一的版本来源），例如：

```c
#define VERSION_MAJOR 3
#define VERSION_MINOR 0
#define VERSION_PATCH 5
```

改完顺手 `grep -rn "3\.0\.[0-9]"` 检查还有没有硬编码的旧版本号（`docs/`、`website/` 里的历史说明不用动）。

## 2. 构建 + 测试

```powershell
cmd /c build.bat
cmd /c tests\run-storage-test.bat
```

要求：构建 **0 warning**，存储测试全部 passed。有任何 warning 先修掉再继续。
不要启动 `Release\typelens.exe` 自测（会抢全局键盘钩子），界面交给用户手测。

## 3. 本地打安装包

```powershell
cmd /c installer\build-installer.bat
```

产物应为 `Release\TypeLens-Setup-<version>.exe`，脚本会从 exe 的 FileVersion 读版本号，确认文件名里的版本是新的。

## 4. 写更新说明

新建 `docs/release-notes/v<version>.md`，中文为主、分「新增 / 改进 / 修复」三类，结尾带上：

- 升级说明（覆盖安装即可保留设置与统计）
- 系统要求
- 开源与署名（KeyCastOW / MIT）

这个文件会被 CI 直接当作 GitHub Release 正文。

## 5. 提交并打 tag

```powershell
git add -A
git commit -m "Release TypeLens <version>"
$env:HTTPS_PROXY='http://127.0.0.1:10808'
git push origin master        # 或带 token 的 https 地址
git tag -a v<version> -m "TypeLens <version>"
git push origin v<version>
```

tag 会触发 `.github/workflows/release.yml`：编译 → 安装包 → 便携包 → winget 清单包 → 发布 Release。

## 6. 等 CI 并核对产物

等 release workflow 成功，确认 Release 页面有四个资产：

- `TypeLens-Setup-<version>.exe`
- `TypeLens-Portable-<version>.zip`
- `TypeLens-Winget-<version>.zip`
- `SHA256SUMS.txt`

记录 Setup 的 SHA256（第 7 步要用），并核对 `SHA256SUMS.txt` 与自己算的一致。

## 7. 生成 winget 清单

在 `packaging/winget/manifests/t/TypeLens/TypeLens/<version>/` 放 4 个文件：

- `TypeLens.TypeLens.yaml`（version）
- `TypeLens.TypeLens.installer.yaml`
- `TypeLens.TypeLens.locale.en-US.yaml`
- `TypeLens.TypeLens.locale.zh-CN.yaml`

要点：

- `PackageIdentifier` 永远是 `TypeLens.TypeLens`
- `PackageName`：`TypeLens - Keystroke Visualizer` / `TypeLens 按键可视化`（避开商店同名的 TypeLens 字体浏览器）
- `InstallerSha256` 用上一步 Setup 的真实值，`InstallerUrl` 指向 `releases/download/v<version>/TypeLens-Setup-<version>.exe`
- 提交前本地校验：`winget validate --manifest <目录>`

## 8. 提 PR 到 winget-pkgs

- 分支里**只能有当前版本的目录**。如果 fork 的 master 还带着旧版本目录，提交时要把它们从分支树里删掉（否则报 `more than one manifest`）。
- PR 标题：`New package: TypeLens.TypeLens version <version>`（已收录后改为 `Update: TypeLens.TypeLens ...`）
- PR 正文勾选 CLA / 重复 PR / `winget validate` / schema 四项。
- CLA：需要用户本人到 PR 里回复 `@microsoft-github-policy-service agree`，不要代发。
- 提交后确认标签依次变成 `Validation-Completed` + `Azure-Pipeline-Passed`，然后等志愿者 moderator 合并。

## 9. 汇报

给用户输出：版本号、Release 链接、三个资产的 SHA256、winget PR 链接与当前状态。

## 常见坑

- `typelens.rc` / `resource.h` 是 UTF-16LE，改它们必须用 PowerShell `UnicodeEncoding`。
- 含中文的 `.cpp` 必须是 UTF-8 **带 BOM**。
- PowerShell 批量替换要用文件自身 EOL 拼字符串，否则静默不命中。
- 安装包版本号来自 exe 的 FileVersion，`typelens_version.h` 没改会导致包名还是旧的。
- 发版前确认工作区干净，避免把无关改动带进 release commit。
