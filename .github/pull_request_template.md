## 变更说明

- 插件 ID：`<id>`
- 目标版本：`vX.Y.Z`
- 简要说明本次新增 / 修复内容：

## 自查清单

- [ ] 分支命名符合 `plugin/<id>` 或 `plugin/<id>/<topic>`
- [ ] **仅改动了 `plugins/<id>/` 内部文件**（未修改 `release.json`、`Makefile`、`scripts/` 或其他插件目录）
- [ ] `plugins/<id>/plugin.json` 已填写 `maintainers`，且通过 `python3 -B scripts/build_plugin.py <id>`
- [ ] `plugins/<id>/README.md` 已包含「维护者」「支持环境与依赖」「功能与使用」「测试记录」「更新日志」并已更新本次日志
- [ ] 已使用匹配的 `M6GA-Fenestra` SDK 编译通过
- [ ] 存在原厂对应位置的功能已接入原生菜单与 **i 菜单**（双端体验一致、无凭空割裂入口；若暂时回退分类页已在 `README.md` 说明）
- [ ] 已为 `menu.help_zh` / `menu.help_en`（及源码中注册的 `menu2` 行）填写通俗易懂、尼康风格的 `?` 详情说明（≤30 UTF-16 字符，避免内部术语）
- [ ] 真机已验证功能、原厂菜单与 i 菜单一致性、冷启动、关机与快速热重启、总开关关闭回滚
- [ ] 已通过 `make test`、`make check` 与 `python3 -B scripts/build_plugin.py --check-pr main`
