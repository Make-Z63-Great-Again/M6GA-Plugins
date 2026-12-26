## 变更说明

- 插件 ID：`<id>`
- 目标版本：`vX.Y.Z`
- 简要说明本次新增 / 修复内容：

## 自查清单

- [ ] 分支命名符合 `plugin/<id>` 或 `plugin/<id>/<topic>`
- [ ] **仅改动了 `plugins/<id>/` 内部文件**（未修改 `release.json`、`Makefile`、`scripts/` 或其他插件目录）
- [ ] `plugins/<id>/plugin.json` 已填写 `maintainers`，且通过 `python3 -B scripts/build_plugin.py <id>`
- [ ] `plugins/<id>/README.md` 已包含「维护者」「支持环境与依赖」「功能与使用」「测试记录」「更新日志」并已更新本次日志
- [ ] 遵守 [AGENTS.md](AGENTS.md) §0：扩展功能菜单仅放功能开关，所有选择内容均位于原厂菜单（及对应 `i` 菜单）
- [ ] 已使用匹配的 `M6GA-Fenestra` SDK 编译通过
- [ ] 真机已验证功能、冷启动、关机与快速热重启、总开关关闭回滚
- [ ] 已通过 `make test`、`make check` 与 `python3 -B scripts/build_plugin.py --check-pr main`
