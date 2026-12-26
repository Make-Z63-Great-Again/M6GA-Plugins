# M6GA-Plugins 下载器接口契约（v2）

本文档定义**官网下载器**与**本地桌面下载器**从 `M6GA-Plugins` 拉取稳定版插件列表、产物、校验信息与更新日志的标准接口。

> `main` 分支仅收录已真机验收的稳定版，因此 `release.json` 采用**扁平稳定版结构**，不维护测试版双通道指针。

对应 Schema 文件：

- [schemas/plugin.schema.json](../schemas/plugin.schema.json)（`m6ga.plugin/v2`）
- [schemas/release.schema.json](../schemas/release.schema.json)（`m6ga.release/v2`）
- [schemas/changelog.schema.json](../schemas/changelog.schema.json)（`m6ga.changelog/v1`）

---

## 1. 核心架构：单仓库、独立发版、聚合索引

`M6GA-Plugins` 采用 monorepo 存放所有插件，但每个插件**独立演进版本号与发版**：

| 资源 | 固定地址 / 命名 | 特性 |
|---|---|---|
| 聚合索引（轻量） | `<CATALOG_BASE>/release.json`（推荐 GitHub Release `catalog` 附件） | 下载器唯一入口，仅在某插件发版时**增量替换该插件条目** |
| 插件全量更新日志 | `<CATALOG_BASE>/<id>.json`（`m6ga.changelog/v1`） | 展开历史版本时按需拉取，避免 `release.json` 膨胀 |
| 单插件版本包 | GitHub Release Tag **`<id>@v<X.Y.Z>`** | **不可变**：已发布版本永不覆盖，修复必须升版本号 |

> 说明：最终托管 URL（GitHub Release `catalog`、GitHub Pages 或自定义 CDN 镜像）由维护者在部署下载器时填入 `<CATALOG_BASE>`，JSON 内部结构保持完全一致。

---

## 2. `release.json` 字段说明（`m6ga.release/v2`）

```json
{
  "schema": "m6ga.release/v2",
  "generated_by": "scripts/build_plugin.py --update-release",
  "updated_at": "2026-12-26T15:30:00Z",
  "plugins": [
    {
      "id": "shutter",
      "manifest_schema": "m6ga.plugin/v2",
      "version": "0.3.1",
      "tag": "shutter@v0.3.1",
      "date": "2026-12-26",
      "card_file": "shutter.wlm",
      "card_path": "FENESTRA/PLUGINS/shutter.wlm",
      "name_zh": "自定义快门声",
      "name_en": "Custom Shutter Sound",
      "description_zh": "在原厂相机声音菜单中选用自定义 WAV 快门声，支持多种播放方式。",
      "description_en": "Pick custom WAV shutter sounds in the native Camera Sound menu.",
      "category": "audio",
      "maintainers": ["@Ran-ying"],
      "required_sdk_services": ["service:card.files", "service:camera.photo.wav_shutter", "service:z63.menu"],
      "conflicts": ["wav_shutter"],
      "min_port_version": "v0.4.0-alpha.4",
      "default_state": "disabled",
      "source_dir": "plugins/shutter",
      "compat": {
        "camera_models": ["Nikon Z6III"],
        "firmware": ["C2.01"],
        "min_port_version": "v0.4.0-alpha.4",
        "verified_hardware": [
          { "model": "Nikon Z6III", "firmware": "C2.01", "port_version": "v0.4.0-alpha.4", "date": "2026-12-26" }
        ]
      },
      "menus": {
        "extensions_switch": {
          "place": "cat_assist",
          "path_zh": "设定 › 扩展功能 › 拍摄辅助 › 自定义快门声",
          "path_en": "Setup > Extensions > Assist > Custom Shutter Sound",
          "control": "toggle"
        },
        "native_menus": [
          {
            "place": "native_sound_row",
            "path_zh": "设定菜单 › 相机声音 › 类型",
            "path_en": "Setup Menu > Camera Sounds > Type",
            "i_menu_path_zh": null,
            "i_menu_path_en": null,
            "control": "list"
          }
        ]
      },
      "size_bytes": 18432,
      "sha256": "<64-char-lowercase-hex>",
      "download_url": "https://github.com/<org>/M6GA-Plugins/releases/download/shutter@v0.3.1/shutter.wlm",
      "changelog_url": "https://github.com/<org>/M6GA-Plugins/releases/download/catalog/shutter.json",
      "assets": [
        {
          "source": "assets/HAJIMI.WAV",
          "card_path": "FENESTRA/SHUTTER_SOUND/HAJIMI.WAV",
          "required": false,
          "description_zh": "示例自定义快门声",
          "size_bytes": 12345,
          "sha256": "<64-char-lowercase-hex>",
          "download_url": "https://github.com/<org>/M6GA-Plugins/releases/download/shutter@v0.3.1/HAJIMI.WAV"
        }
      ],
      "latest_notes": [
        { "type": "fixed", "text": "仅在快门声应用成功后保存选择。" }
      ],
      "yanked": false
    }
  ]
}
```

### 关键字段约定

- `version` / `tag` / `date`：当前最新稳定版的正式版本号、不可变 GitHub Release 标签与发布日期。
- `card_file` / `card_path`：FAT32 8.3 短文件名与 SD 卡目标路径（主程序固定位于 `FENESTRA/PLUGINS/<card_file>`）。
- `menus`：直接对应 `AGENTS.md` §0：
  - `extensions_switch`：`control` 仅可能为 `"toggle"` 或 `"status"`（或整体为 `null`）；
  - `native_menus[]`：列出插件在相机原厂菜单与 `i` 菜单中的全部选择入口。
- `latest_notes`：来自 `README.md` `## 更新日志` 最新正式版本的要点，供列表页弹窗直接展示，无需二次请求。
- `yanked`：若某已发布版本发现严重缺陷，维护者可将该条目标记 `yanked: true` 并附带 `yanked_reason`，下载器应阻止新安装并提示降级/等待新版。

---

## 3. 全量更新日志 `changelogs/<id>.json`（`m6ga.changelog/v1`）

由 `scripts/build_plugin.py --gen-changelogs` 从 `plugins/<id>/README.md` 的 `## 更新日志` 自动生成，单源维护、禁止手改。

每条变更记录结构为 `{ "type": "<tag>", "text": "<说明>" }`，`type` 枚举：

| `type` | 来源前缀 | 含义 |
|---|---|---|
| `added` | `[added]` | 新增功能 |
| `fixed` | `[fixed]` | 问题修复 |
| `changed` | `[changed]` | 行为或体验调整 |
| `breaking` | `[breaking]` | 不兼容变更 |
| `compat` | `[compat]` | 机型 / 固件 / Port 兼容性调整 |
| `security` | `[security]` | 安全或防误操作加固 |
| `other` | 无前缀 | 通用说明 |

---

## 4. 本地下载器更新检查与安装流程

1. 拉取 `<CATALOG_BASE>/release.json`，校验 `schema === "m6ga.release/v2"`。
2. 过滤插件：跳过 `yanked === true` 的条目（并向用户展示 `yanked_reason` 提示）。
3. 兼容性检查：
   - 核对机身型号、固件版本（`compat.camera_models` / `compat.firmware`）。
   - 核对底座版本：若本地 SD 卡 Port 版本低于 `min_port_version`，禁止静默覆盖安装并提示先升级底座。
   - 核对互斥列表：`conflicts[]` 与已启用插件冲突时提示用户。
4. 更新判定：比较本地记录的 `installed_version` 与条目的 `version`（SemVer 比较）。
5. 下载与校验：
   - 先下载主文件到临时位置，严格校验 `size_bytes` 与 `sha256`；不匹配立即丢弃报错。
   - 遍历 `assets[]`：对 `required: true` 的资源必下并校验；可选资源按用户勾选下载。
6. 原子写入 SD 卡：主文件写入 `card_path`（`FENESTRA/PLUGINS/<card_file>`），附件写入各自的 `assets[].card_path`，成功后更新本地安装台账。
7. 历史日志：用户点击「查看更新日志」时，优先展示 `latest_notes`，需要完整历史时按需拉取 `changelog_url`。
