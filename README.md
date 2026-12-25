# M6GA-Plugins

本项目收录**已通过验证、可正式发布**的 Fenestra Portable（EL0）WLM 插件。

> 历史未逐一验收的插件已归档至本地分支 `archive/pack2plus-20261225`，`main` 分支仅保留正式规范与已验收插件。

## 核心规则

- **一插件一目录**：每个插件完全自包含于 `plugins/<id>/`（含 `plugin.json`、唯一的 `README.md`、源码与本地测试）。
- **零冲突 PR**：插件 PR 从 `main` 切分支（`plugin/<id>` 或 `plugin/<id>/<topic>`），**只允许改动 `plugins/<id>/` 内部文件**，不得触碰根目录共享文件（`release.json`、`Makefile`、`scripts/` 等）。
- **单文档规范**：每个插件只维护一份 `plugins/<id>/README.md`，内含「维护者」与「更新日志」等固定章节。

详见 [M6GA-Plugins 仓库规范 v1](CONTRIBUTING.md) 与 [插件模板](docs/PLUGIN_TEMPLATE.md)。

## 常用命令

```sh
make validate       # 校验所有插件的 plugin.json 与 README.md
make plugins        # 编译 plugins/ 下所有已收录插件（需设置 FENESTRA_SDK_DIR）
make test           # 运行仓库规范与插件测试
make check          # 运行公开导出脱敏检查
make release-json   # 从 plugins/*/plugin.json 自动生成 release.json（维护者发版时使用）
```

## 许可证

本仓库代码按 [PolyForm Noncommercial 1.0.0](LICENSE) 提供，摄影用途额外许可见 [EXCEPTIONS.md](EXCEPTIONS.md)，署名声明见 [NOTICE](NOTICE)。
