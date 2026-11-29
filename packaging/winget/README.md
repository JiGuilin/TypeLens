# winget 包清单

清单目录结构与 [microsoft/winget-pkgs](https://github.com/microsoft/winget-pkgs) 保持一致，可以直接复制提交：

```
packaging/winget/manifests/t/TypeLens/TypeLens/3.0.1/
  TypeLens.TypeLens.yaml                  版本清单
  TypeLens.TypeLens.installer.yaml        安装程序清单
  TypeLens.TypeLens.locale.en-US.yaml     默认语言（en-US）
  TypeLens.TypeLens.locale.zh-CN.yaml     中文语言
```

## 发版时自动生成

`release` 工作流在构建完成后会自动调用 `new-manifest.ps1`，用 CI 刚构建的安装包生成当前版本的
4 个清单，并打包成 Release 资产 `TypeLens-Winget-<版本>.zip`。压缩包内部保持
`manifests/t/TypeLens/TypeLens/<版本>/` 的目录结构，解压后直接复制进 `microsoft/winget-pkgs` 即可提 PR。

本地手动生成（补发、排查用）：

```
packaging\winget\new-manifest.ps1 -Version 3.0.1 -Validate
```

注意：脚本计算的是**本机安装包**的 SHA256。如果本机重新构建过安装包，哈希会和 Release 里的
资产不一致，这种清单不能直接提 PR。需要时把 `-SetupPath` 指向从 Release 下载的官方安装包。

## 校验

```
winget validate --manifest packaging\winget\manifests\t\TypeLens\TypeLens\3.0.1
winget show --manifest packaging\winget\manifests\t\TypeLens\TypeLens\3.0.1
```

`validate` 应输出「清单验证成功」并返回 0。

## 提交到 winget 源

1. Fork https://github.com/microsoft/winget-pkgs
2. 把 `3.0.1` 整个目录复制到 fork 的 `manifests/t/TypeLens/TypeLens/3.0.1/`
3. 提交 PR，标题用：`New package: TypeLens.TypeLens version 3.0.1`
4. 机器人会跑自动校验（schema、hash、安装器检测），之后人工审核，通常 1–3 天

审核要点（容易被退回的地方）：

- `InstallerSha256` 必须与实际下载的文件一致
- `ReleaseDate` 用发布当天的 UTC 日期（`YYYY-MM-DD`）
- 描述里不要写价格、促销或第三方评价
- 每个新版本单独一个目录，不改动旧版本目录

## 发布新版本

1. 新建目录 `manifests/t/TypeLens/TypeLens/<新版本>/`（或直接用 CI 生成的 `TypeLens-Winget-<版本>.zip`）
2. 更新：`PackageVersion`、`InstallerUrl`、`InstallerSha256`、`ReleaseDate`、`AppsAndFeaturesEntries`、`ReleaseNotesUrl`
3. SHA256 从 Release 页面的 `SHA256SUMS.txt` 读取
4. 重新跑 `winget validate`，然后按上面的流程提 PR（更新版本用 `Update: TypeLens.TypeLens version <新版本>`）
5. 本地重新生成可以执行 `packaging\winget\new-manifest.ps1 -Version <新版本> -Validate`

## 说明

- 包 ID：`TypeLens.TypeLens`
- 安装类型 `inno`，`Scope: user`，不需要管理员权限
- 默认语言是 en-US，中文用户会看到 zh-CN 字段
- 清单只负责安装，不负责卸载逻辑（由安装包的卸载程序处理）

## 名字冲突提醒

Microsoft Store 上已经有一个同名应用 TypeLens（字体浏览器，发布者 mod_jk，ID `9PM25MQ9B5KZ`）。
winget 搜索 `TypeLens` 时会出现两个结果：

```
TypeLens  TypeLens.TypeLens   3.0.1    winget
TypeLens  9PM25MQ9B5KZ        Unknown  msstore
```

不影响本包的收录（不同源、不同 ID），但：

- 用户搜索时可能混淆，描述里要写清「按键可视化」
- 如果以后想上 Microsoft Store，这个名字已被占用，需要改名或加后缀