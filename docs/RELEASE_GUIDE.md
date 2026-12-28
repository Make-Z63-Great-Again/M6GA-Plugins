# M6GA-Plugins 发布操作手册

本文档面向维护者与 AI Agent，说明 `M6GA-Plugins` 的**双通道索引架构**、**单插件独立发版**、**统一插件合集包发版**与**紧急撤回（Yank）**标准操作流程（SOP）。

> 规范依据与联动文档：硬约束见 [AGENTS.md](../AGENTS.md)、仓库规范见 [CONTRIBUTING.md](../CONTRIBUTING.md)、下载器接口契约见 [DOWNLOADER_API.md](DOWNLOADER_API.md)、第三轮内测实时状态见 [handoff.md](handoff.md)。

---

## 1. 发版体系总览

`M6GA-Plugins` 采用**分支管源码、GitHub Release 管不可变分发通道、固定 `catalog` Release 管聚合索引**的三层设计：

| 常驻分支 | 定位与准入门槛 | 分发通道 | 固定 `catalog` 索引文件 |
|---|---|---|---|
| `main` | 仅收已真机验收的稳定插件与根目录基建（`infra`） | `stable`（`prerelease = false`） | `release.json` |
| `dev` | 唯一长期测试集成主干（当前第三轮内测 32 个插件） | `beta`（`prerelease = true`） | `release-beta.json`（以 `release.json` 为底防遮蔽） |

三类不可变 Release Tag 命名互相正交，并行共存且互不遮蔽：

| Release 类型 | 稳定版 Tag（`main`） | 测试版 Tag（`dev`） | 更新 `catalog` 范围 |
|---|---|---|---|
| **单插件独立发版** | `<id>@vX.Y.Z`（如 `shutter@v0.3.1`） | `<id>@vX.Y.Z-beta.1`（如 `nraw_tier@v0.3.0-beta.1`） | 仅替换 `plugins[]` 中对应 `<id>` 条目 |
| **统一插件合集包** | `vX.Y.Z`（如 `v0.5.0`） | `vX.Y.Z-beta.1`（如 `v0.5.0-beta.2`） | **仅更新顶层 `bundle` 指针**，保留既有单插件条目与下载链接 |
| **固定聚合索引** | `catalog`（`latest = false`） | 同一个 `catalog` Release | 承载 `release.json`、`release-beta.json` 与 `<id>.json` 全量更新日志 |

- **不可变铁律**：所有版本 Tag 与 Release 一经发布，严禁覆盖、强推、删除重发或私下替换附件。
- **防遮蔽原则**：
  - `release-beta.json` 每次更新都会通过 `--base-release` 以 `release.json` 为底合并，未单独发 beta 的插件继续保留稳定条目与 `"channel": "stable"` 标识。
  - `release-bundle.yml` **不会**用合集包 Tag 覆盖各插件 `download_url`，防止把单插件下载链接指向不存在的单文件附件而引发 404。
  - `release-plugin.yml` 发布稳定版时，仅当 `release-beta.json` 中不存在该插件或现有 beta 版本 `<=` 本次稳定版时才回填 `release-beta.json`，避免稳定补丁覆盖更高版本的测试版。

---

## 2. 版本号与更新日志硬规则

### 2.1 SemVer 升级准则

- `MAJOR`（主版本）：配置格式或服务 ABI 出现不兼容变更。
- `MINOR`（次版本）：新增用户可见功能或适配新原厂菜单能力。
- `PATCH`（修订号）：缺陷修复、兼容性调整、稳定性优化。
- 预发布后缀（仅允许在 `dev` / `beta` 通道使用）：`-alpha.1`、`-beta.1`、`-rc.1` 等以数字结尾的 SemVer 预发布标记。

### 2.2 `plugin.json` 与 `README.md` 单源同步

每个插件目录内仍严格保持**唯一一份 `README.md`**，禁止手工新增 `changelog.json` 或手改根目录 `release.json`：

1. 先更新 `plugins/<id>/plugin.json` 中的 `version`。
2. 在 `plugins/<id>/README.md` 的 `## 更新日志` 下新增顶部正式标题 **`### vX.Y.Z (YYYY-MM-DD)`**，严格按 SemVer 倒序排列且不得重复。
3. 允许在最顶部暂存 `### 未发布`（或 `### Unreleased`）草稿，解析器会自动跳过；**第一个正式版本标题必须与 `plugin.json` 的 `version` 完全一致**。
4. 条目使用 `- ` 列表，推荐使用分类标签：`[added]`、`[fixed]`、`[changed]`、`[breaking]`、`[compat]`、`[security]`。

示例：

```markdown
## 更新日志

### v0.3.1 (2026-12-28)

- [fixed] 修复应用失败时未回滚原厂状态的问题。
- [compat] 对齐 M6GA-Fenestra 0.5.1 SDK 接口。

### v0.3.0 (2026-12-20)

- [added] 支持在原厂菜单追加自定义选项。
```

### 2.3 稳定版准入铁律

合入 `main` 并作为 `stable` 发版的插件必须同时满足：

- `plugin.json` 使用 `"schema": "m6ga.plugin/v2"`；
- `version` 为无预发布后缀的正式版本号；
- `compat.verified_hardware` 非空且如实记录机型、固件、Port 版本与实测日期；
- 菜单职责边界严格符合 [AGENTS.md](../AGENTS.md) §0（扩展功能菜单仅放开关或只读状态，选择内容进入原厂菜单与对应 `i` 菜单）。

---

## 3. 一次性环境与 GitHub Actions 变量配置

云端工作流 `.github/workflows/release-plugin.yml` 与 `.github/workflows/release-bundle.yml` 依赖以下仓库变量（`Settings › Secrets and variables › Actions › Variables`）：

| 变量名 | 推荐值 | 用途 |
|---|---|---|
| `FENESTRA_SDK_REPO` | `Make-Z63-Great-Again/M6GA-Fenestra` | 云端编译插件时拉取的底座 SDK 仓库 |
| `FENESTRA_SDK_REF` | `0.5.1`（当前第三轮内测配套分支） | 默认检出的 SDK 分支或 Tag，可在手动触发时用 `sdk_ref` 覆盖 |

使用 GitHub CLI 配置或核查：

```sh
gh variable set FENESTRA_SDK_REPO -R Make-Z63-Great-Again/M6GA-Plugins -b "Make-Z63-Great-Again/M6GA-Fenestra"
gh variable set FENESTRA_SDK_REF -R Make-Z63-Great-Again/M6GA-Plugins -b "0.5.1"
gh variable list -R Make-Z63-Great-Again/M6GA-Plugins
```

本地编译与自检依赖：

- Python 3.11+；
- LLVM 工具链（`clang`、`ld.lld`、`llvm-nm`、`llvm-objcopy`）；
- `FENESTRA_SDK_DIR` 指向匹配版本的 `M6GA-Fenestra` 源码目录（包含 `fenestra.py` 与 `include/fenestra_sdk.h`）。

---

## 4. SOP A — 单插件测试版发布（`dev` → `beta`）

### 4.1 本地自检

```sh
# 1. beta 通道清单、菜单边界与更新日志校验
python3 -B scripts/build_plugin.py <id> --channel beta

# 2. 查看解析出的 Tag、短文件名与附带资产
python3 -B scripts/build_plugin.py --plugin-info <id> --channel beta

# 3. 跑仓库/插件宿主机单测与公开导出脱敏检查（必须 0 违规）
make test && make check
```

### 4.2 触发云端工作流 `Release Plugin`

打开 GitHub Actions › **Release Plugin** › **Run workflow**：

| 输入字段 | 填写要求 |
|---|---|
| Branch（分支） | 选择 **`dev`** |
| `plugin_id` | 目标插件 ID（如 `nraw_tier`） |
| `channel` | 选择 **`beta`** |
| `beta_suffix` | 可选，若 `plugin.json` 为正式版本号则追加此后缀（如 `beta.1`；留空默认 `beta.1`） |
| `sdk_ref` | 可选，覆盖 `FENESTRA_SDK_REF`（如 `0.5.1`） |
| `dry_run` | **首次务必先勾选 `true` 预演**，确认无误后再取消勾选实发 |

等价 CLI 预演命令：

```sh
gh workflow run release-plugin.yml -R Make-Z63-Great-Again/M6GA-Plugins \
  --ref dev -f plugin_id=nraw_tier -f channel=beta -f dry_run=true
```

### 4.3 产物核对

正式发布后，GitHub 会创建不可变 Pre-release `<id>@vX.Y.Z-beta.1` 并包含以下附件（Release Notes 通过临时文件传入，不会混入附件）：

- `<card_file>`（FAT32 8.3 短文件名 `.wlm`）
- `M6GA-Plugin-<id>-v<ver>.zip`（含 `FENESTRA/PLUGINS/<card_file>`、声明的 `assets` 与内置 `SHA256SUMS.txt`）
- `SHA256SUMS.txt`（覆盖散装文件与单插件 zip）
- `manifest.json`（构建清单）
- `changelog.json`（由 `README.md` 解析生成）
- `plugin.json` `assets[]` 声明的附加资源（按文件名平铺上传）

同时固定 `catalog` Release 中的 `release-beta.json` 与 `<id>.json` 会完成增量更新。

---

## 5. SOP B — 单插件稳定版发布（`main` → `stable`）

1. **完成真机验收**：在目标机型与对应 `M6GA-Fenestra` 版本上完成冷启动、关机唤醒、原厂菜单与 `i` 菜单一致性、总开关关闭回滚验证。
2. **准备单目录 PR**：从 `main` 切出分支 `plugin/<id>` 或 `plugin/<id>/<topic>`，**仅修改 `plugins/<id>/` 内部文件**（不要同时修改 `docs/handoff.md`、`release.json` 或其他目录，以免被 `plugin-ci.yml` 的 `--check-pr origin/main` 拦截）。
3. **本地自检**：

   ```sh
   python3 -B scripts/build_plugin.py <id> --channel stable
   python3 -B scripts/build_plugin.py --check-pr main
   make test && make check
   ```

4. **合并与自动发布**：PR 合入 `main` 后，`.github/workflows/release-plugin.yml` 自动检测变更的 `plugins/<id>/`，若不可变 Tag `<id>@vX.Y.Z` 尚未存在，则自动编译、创建正式 Release、更新 `catalog/release.json`，并在 beta 条目未领先时同步回填 `catalog/release-beta.json`。
5. **手动补发**：若需重跑未创建 Tag 的稳定版，在 Actions › **Release Plugin** 选分支 **`main`**、`channel=stable`、`plugin_id=<id>` 手动触发（工作流会拒绝从非 `main` 分支发布 `stable`）。
6. **补齐交接账本**：稳定 PR 合入 `main` 后，在 `dev` 或带 `infra` 标签的维护提交中更新 [handoff.md](handoff.md)。

---

## 6. SOP C — 统一插件合集包发布（`Release Bundle`）

### 6.1 标准合集包（云端工作流）

打开 GitHub Actions › **Release Bundle** › **Run workflow**：

| 输入字段 | 填写要求 |
|---|---|
| Branch（分支） | `beta` 选 **`dev`**；`stable` 选 **`main`** |
| `tag` | `beta` 须含 `-` 后缀（如 `v0.5.0-beta.2`）；`stable` 严禁含 `-`（如 `v0.5.0`） |
| `channel` | `beta` 或 `stable`（`stable` 仅允许从 `main` 触发） |
| `plugins` | 空格分隔的插件 ID 列表；留空默认包含 `plugins/` 下全部插件 |
| `exclude_burst_c40` | 默认 `true`（排除暂停占位插件 `burst_c40`） |
| `min_port_version` | 可选，写入顶层 `bundle.min_port_version`（如 `v0.5.0-beta.1`） |
| `sdk_ref` | 可选，覆盖 `FENESTRA_SDK_REF` |
| `dry_run` | **先设为 `true` 预演**校验插件清单与 `make check`，确认通过后再设为 `false` 实发 |

等价 CLI 预演命令：

```sh
gh workflow run release-bundle.yml -R Make-Z63-Great-Again/M6GA-Plugins \
  --ref dev -f tag=v0.5.0-beta.99 -f channel=beta -f dry_run=true
```

产物包含 `M6GA-Plugins-<tag>.zip`（确定性 zip，内含 `FENESTRA/PLUGINS/*.wlm`、声明的资源与 `SHA256SUMS.txt`）以及外置 `SHA256SUMS.txt`。工作流仅调用 `--update-bundle` 更新对应通道索引的顶层 `bundle` 指针，不篡改既有单插件条目。

### 6.2 内嵌 `FENESTRA/BOOTPKG.BIN`（`FXBPKG02`）的本地合集包

当底座联调或整包发布需要随合集包分发 `FXBPKG02` 分级按需启动包时，在本地打包后上传并更新 `bundle` 指针：

```sh
# 1. 本地编译并打包内嵌 BOOTPKG.BIN 的确定性合集包
FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra \
python3 -B scripts/build_plugin.py --channel beta --compile \
  --pack-bundle build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip \
  --bootpkg /path/to/BOOTPKG.BIN \
  <plugin_ids...>

# 2. 更新测试通道索引顶层 bundle 指针（标记 includes_bootpkg=true）
python3 -B scripts/build_plugin.py --update-bundle build/catalog/release-beta.json \
  --channel beta \
  --base-release build/catalog/release.json \
  --bundle-tag v0.5.0-beta.2 \
  --bundle-artifact build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip \
  --includes-bootpkg \
  --min-port-version v0.5.0-beta.1 \
  --release-url-base https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download \
  <plugin_ids...>
```

> **重要运行时边界（`FXBPKG02`）**：当 SD 卡 `FENESTRA/` 下存在合法的 `FXBPKG02` `BOOTPKG.BIN` 时，Port 会直接从 `BOOTPKG.BIN` 加载模块映射，**不会**扫描或用同名散装 `FENESTRA/PLUGINS/*.wlm` 覆盖包内模块。使用 `FXBPKG02` 的环境升级插件时，必须重新打包 `BOOTPKG.BIN` 或通过统一合集包整包升级；散装单插件安装模式仅适用于无 `BOOTPKG.BIN` 的加载环境。

---

## 7. SOP D — 紧急撤回（Yank）与修复重发

发现已发布版本存在严重缺陷、崩溃或数据风险时：

1. **严禁**删除历史 Tag、强推或覆盖已有 Release 附件。
2. 从 `catalog` Release 下载当前通道索引，使用 `--yank` 与 `--yank-reason` 标记问题条目后回传：

   ```sh
   gh release download catalog -p "release.json" -D build/catalog --clobber
   python3 -B scripts/build_plugin.py --update-release build/catalog/release.json <id> \
     --channel stable --tag <id>@vX.Y.Z \
     --yank --yank-reason "简述撤回原因与建议升级版本"
   gh release upload catalog build/catalog/release.json --clobber
   ```

   （若需撤回测试通道条目，将 `release.json` 替换为 `release-beta.json`，并将 `--channel stable` 改为 `--channel beta --base-release build/catalog/release.json`。）
3. 修复缺陷、提升 `plugin.json` 与 `README.md` `## 更新日志` 的版本号，按 SOP A / SOP B 重新发布新版本。

---

## 8. 发版后收尾核对清单

- [ ] 对应 GitHub Release 存在且附件完整（无多余临时文件如 `notes.md`），校验 `SHA256SUMS.txt` 与实际文件一致。
- [ ] `catalog` Release 中 `release.json` / `release-beta.json` 可正常解析，`download_url`、`package_url`、`changelog_url` 与 `bundle.download_url` 均无 404。
- [ ] 确认未误覆盖 `release-beta.json` 中领先的 beta 条目，也未因合集包发布而破坏单插件下载链接。
- [ ] 若为 `dev` 改动或 `main` 合入后的维护收尾，已同步更新 [handoff.md](handoff.md) 第 5 节插件台账与第 7 节交接更新日志。
- [ ] 本地运行 `make check`（`tools/check_public_export.py`）确认 0 违规。
