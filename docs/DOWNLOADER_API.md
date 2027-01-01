# M6GA-Plugins 下载器接口契约（v2 · 双通道与双模式）

本文档定义**官网下载器**与**本地桌面下载器（`M6GA-Installer`）**从 `M6GA-Plugins` 拉取插件目录、单插件独立产物、统一插件合集包、校验信息与更新日志的标准接口。

> 分支管源码（`main` / `dev`），GitHub Release 管不可变分发通道；当前第三轮内测状态、配套底座基线与插件台账见 [handoff.md](handoff.md)（每次更新必同步）。下载器不直接读取 Git 分支，而是读取固定 `catalog` Release 下的**双通道聚合索引**：
> - `release.json`：稳定版通道（由 `main` 分支发布，仅含已真机验收插件）
> - `release-beta.json`：测试版通道（以稳定版 `release.json` 为底，叠加 `dev` 分支发布的测试版插件与测试合集包，避免单插件遮蔽其他插件）

对应 Schema 文件：

- [schemas/plugin.schema.json](../schemas/plugin.schema.json)（`m6ga.plugin/v2`）
- [schemas/release.schema.json](../schemas/release.schema.json)（`m6ga.release/v2`）
- [schemas/changelog.schema.json](../schemas/changelog.schema.json)（`m6ga.changelog/v1`）

---

## 1. 核心架构：双常驻分支 + 三类不可变 Release

| 分支 | 定位 | 对应通道 |
|---|---|---|
| `main` | 仅收录已真机验收的稳定插件与基建（`infra`） | `stable`（`prerelease = false`） |
| `dev` | 唯一长期测试集成主干（多插件联调、修 Bug、内测） | `beta`（`prerelease = true`） |
| `plugin/<id>/<topic>` | 单插件短期开发/修复分支（合并即删） | 不直接发版 |

三类 GitHub Release 命名天然不冲突：

| 类型 | 稳定版 Tag（`main`） | 测试版 Tag（`dev`） | 附件内容 |
|---|---|---|---|
| **单插件独立发版** | `<id>@vX.Y.Z`（如 `shutter@v0.3.1`） | `<id>@vX.Y.Z-beta.N`（如 `nraw_tier@v0.3.0-beta.2`） | `<card_file>`、`M6GA-Plugin-<id>-v<ver>.zip`、`SHA256SUMS.txt`、`manifest.json`、`changelog.json`、配套 `assets` |
| **统一插件合集包** | `vX.Y.Z`（如 `v0.5.0`） | `vX.Y.Z-beta.N`（如 `v0.5.0-beta.2`） | `M6GA-Plugins-<tag>.zip`（含 `FENESTRA/PLUGINS/*.wlm`、配套资源、可选 `FENESTRA/BOOTPKG.BIN`、`SHA256SUMS.txt`）、外置 `SHA256SUMS.txt` |
| **固定聚合索引** | 固定 Release `catalog`（`latest=false`） | 同一个 `catalog` Release | `release.json`（稳定索引）、`release-beta.json`（测试索引）、`<id>.json`（单插件全量更新日志） |

> 已发布的版本 Tag 与 Release 永不覆盖；发现严重缺陷时通过 `--yank` 在索引中标记 `yanked: true` 与 `yanked_reason`。

---

## 2. 索引 JSON 字段说明（`m6ga.release/v2`）

```json
{
  "schema": "m6ga.release/v2",
  "channel": "beta",
  "generated_by": "scripts/build_plugin.py --update-release",
  "updated_at": "2026-12-28T17:30:00Z",
  "bundle": {
    "tag": "v0.5.0-beta.2",
    "stable": false,
    "date": "2026-12-28",
    "download_url": "https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download/v0.5.0-beta.2/M6GA-Plugins-v0.5.0-beta.2.zip",
    "sha256": "<64-char-lowercase-hex>",
    "size_bytes": 1234567,
    "includes_bootpkg": true,
    "min_port_version": "v0.5.0-beta.1",
    "plugin_ids": ["grid_unlock", "lang_switch", "nraw_tier", "shutter", "vorient"]
  },
  "plugins": [
    {
      "id": "nraw_tier",
      "manifest_schema": "m6ga.plugin/v2",
      "channel": "beta",
      "version": "0.3.0-beta.2",
      "tag": "nraw_tier@v0.3.0-beta.2",
      "date": "2026-12-28",
      "card_file": "nrawtier.wlm",
      "card_path": "FENESTRA/PLUGINS/nrawtier.wlm",
      "name_zh": "N-RAW 压缩档位",
      "name_en": "N-RAW Compression Tier",
      "description_zh": "提供 High、Fine、Normal、Basic 多档 N-RAW 压缩选择。",
      "description_en": "Select N-RAW compression tiers.",
      "category": "video",
      "maintainers": ["@Ran-ying"],
      "required_sdk_services": ["service:card.files", "service:camera.video.codec_nraw"],
      "conflicts": [],
      "min_port_version": "v0.5.0-beta.1",
      "default_state": "disabled",
      "source_dir": "plugins/nraw_tier",
      "compat": {
        "camera_models": ["Nikon Z6III"],
        "firmware": ["C2.01"],
        "min_port_version": "v0.5.0-beta.1",
        "verified_hardware": []
      },
      "menus": {
        "extensions_switch": {
          "place": "cat_video",
          "path_zh": "设定 › 扩展功能 › 视频功能 › N-RAW 压缩档位",
          "path_en": "Setup > Extensions > Video > N-RAW Compression Tier",
          "control": "toggle"
        },
        "native_menus": []
      },
      "size_bytes": 9563,
      "sha256": "<64-char-lowercase-hex>",
      "download_url": "https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download/nraw_tier@v0.3.0-beta.2/nrawtier.wlm",
      "package_url": "https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download/nraw_tier@v0.3.0-beta.2/M6GA-Plugin-nraw_tier-v0.3.0-beta.2.zip",
      "package_sha256": "<64-char-lowercase-hex>",
      "package_size_bytes": 6931,
      "changelog_url": "https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download/catalog/nraw_tier.json",
      "assets": [],
      "latest_notes": [
        { "type": "fixed", "text": "修复忙状态轮询期间旧档位被回写的问题。" }
      ],
      "yanked": false
    }
  ]
}
```

### 新增关键字段约定

- 顶层 `channel`：`"stable"` 或 `"beta"`，表明该索引文件对应的通道。
- 顶层 `bundle`：`null` 或当前通道最新统一插件合集包元数据（`tag`、`stable`、`date`、`download_url`、`sha256`、`size_bytes`、`includes_bootpkg`、`min_port_version`、`plugin_ids`）。
- 条目 `channel`：`"stable"` 或 `"beta"`。在 `release-beta.json` 中，尚未在 `dev` 单独发 beta 的插件会沿用 `main` 的稳定版条目并保留 `"channel": "stable"`，下载器可据此在卡片上精确显示每款插件自己的稳定/测试徽标。
- 条目 `package_url` / `package_sha256` / `package_size_bytes`（可选）：单插件独立 `.zip` 包地址与摘要。
- 条目 `icon_path` / `icon_url`（可选）：插件矢量图标仓内路径（如 `plugins/<id>/icon.svg`）与可访问 URL（可通过 `scripts/build_plugin.py --icon-url-base` 生成），供官网与桌面安装器卡片渲染。
- `menus`：继续严格执行 `AGENTS.md` §0（`extensions_switch.control` 仅允许 `"toggle"` / `"status"`，原厂选择项列在 `native_menus[]`）。

---

## 3. 全量更新日志 `changelogs/<id>.json`（`m6ga.changelog/v1`）

由 `scripts/build_plugin.py --gen-changelogs` 从 `plugins/<id>/README.md` 的 `## 更新日志` 自动生成，单源维护、禁止手改。`type` 枚举：`added` / `fixed` / `changed` / `breaking` / `compat` / `security` / `other`。

---

## 4. 本地下载器更新检查与双重校验流程

1. 查 `GET /repos/Make-Z63-Great-Again/M6GA-Plugins/releases?per_page=50`，若存在 `tag == "catalog"` 的 Release，按通道拉取 `release.json`（稳定）或 `release-beta.json`（测试），并通过 GitHub API 资产 `sha256` digest 校验。若仓库尚未创建 `catalog` Release，回退到旧版整包 Release 模式。
2. 校验 `schema === "m6ga.release/v2"`，过滤 `yanked === true` 的条目。
3. URL 白名单校验：所有下载链接必须严格匹配 `https://github.com/Make-Z63-Great-Again/M6GA-Plugins/releases/download/<tag>/<file>`（禁止任意第三方链接与路径穿越）。
4. **单插件安装**：按 `item.tag` 获取对应 Release，下载 `<card_file>` 及 `required: true` 资产，先后核对 GitHub API 资产 `sha256` 与索引中的 `sha256`，单事务写入 SD 卡。
5. **统一插件合集包安装**：按 `bundle.tag` 获取对应 Release，下载 `M6GA-Plugins-<tag>.zip`，校验 GitHub API `sha256`、索引 `sha256` 与包内 `SHA256SUMS.txt`；若包内含 `FENESTRA/BOOTPKG.BIN`（如 `FXBPKG02`），核对结构、CRC32/SHA-256 与当前 Port 目标身份后原子写入。
6. **底座提示**：`FXBPKG02`（静态分级启动包）模式下，Port 仅从 `BOOTPKG.BIN` 读取模块映射，不直接加载同名散装 `.wlm` 覆盖。单插件更新或统一合集包安装前须向用户提示兼容性与 `BOOTPKG.BIN` 状态。
