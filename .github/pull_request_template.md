## 变更说明

- 插件 ID：`<id>`
- 目标版本：`vX.Y.Z`（`main` 仅收稳定版）
- 简要说明本次新增 / 修复内容：

## 自查清单

- [ ] 分支命名符合 `plugin/<id>` 或 `plugin/<id>/<topic>`
- [ ] **仅改动了 `plugins/<id>/` 内部文件**（未修改 `release.json`、`Makefile`、`scripts/`、`schemas/` 或其他插件目录）
- [ ] `plugins/<id>/plugin.json` 使用 `m6ga.plugin/v2`（或存量 `v1`），已填写 `maintainers`、展示名、分类、菜单定位与 `compat`，且通过 `python3 -B scripts/build_plugin.py <id>`
- [ ] **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单仅保留 ON/OFF 开关或只读状态；所有选择内容均已挂入原厂菜单及对应 `i` 菜单（未完成原厂槽位的请在说明中标为阻塞待验收）
- [ ] `plugins/<id>/README.md` 包含全部 5 个必填章节；若准备发版，已提升 `version` 并在 `## 更新日志` 顶部按 `### vX.Y.Z (YYYY-MM-DD)` 倒序补充日志（推荐带 `[added]`/`[fixed]`/`[changed]`/`[breaking]`/`[compat]`/`[security]` 前缀）
- [ ] 已完成真机验收，`version` 无预发布后缀，且在 `compat.verified_hardware` 中如实填入实测记录
- [ ] 已使用匹配的 `M6GA-Fenestra` SDK 编译通过
- [ ] 已为 `menu.help_zh` / `menu.help_en`（及源码中注册的 `menu2` 行）填写通俗易懂、尼康风格的 `?` 详情说明（≤30 UTF-16 字符）
- [ ] 真机已验证功能、原厂菜单与 i 菜单一致性、冷启动、关机与快速热重启、总开关关闭回滚
- [ ] 已通过 `make test`、`make check` 与 `python3 -B scripts/build_plugin.py --check-pr main`
