# M6GA-Plugins

本项目维护 Fenestra Portable（EL0）WLM 插件。仓库收敛为两条常驻分支：**`main`**（仅收录通过真机验收的稳定插件与基建，对应 `catalog/release.json`）与 **`dev`**（唯一长期测试集成主干，对应 `catalog/release-beta.json`）。支持单插件独立发版（`<id>@vX.Y.Z[-beta.N]`）与统一插件合集包发版（`vX.Y.Z[-beta.N]`）。

> **当前处于第三轮内测**：接手开发、修 Bug 或发版前请先读 [AGENTS.md](AGENTS.md) 与实时交接账本 [docs/handoff.md](docs/handoff.md)（每次更新必须同步更新）。短期开发/修复分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，合并即删。

## 核心规则

- **一插件一目录**：每个插件完全自包含于 `plugins/<id>/`（含 `plugin.json`、唯一的 `README.md`、源码与本地测试）。
- **零冲突 PR（CI 强制校验）**：插件 PR 从 `main` 切分支（`plugin/<id>` 或 `plugin/<id>/<topic>`），**只允许改动 `plugins/<id>/` 内部文件**，不得触碰根目录共享文件（`release.json`、`Makefile`、`scripts/` 等）。GitHub Actions（`.github/workflows/plugin-ci.yml`）会自动运行 `scripts/build_plugin.py --check-pr origin/main` 拦截越界改动；仅维护者打 `infra` 标签的基建 PR 可修改根目录文件。
- **两级 Makefile 构建**：每个插件目录内置独立的 `plugins/<id>/Makefile`，可进入目录直接 `make` / `make test` / `make validate` 单独编译与测试；根目录 `Makefile` 由维护者统一维护，决定全量/发布构建包含哪些插件。
- **单文档规范**：每个插件只维护一份 `plugins/<id>/README.md`，内含「维护者」与「更新日志」等固定章节。

详见 [完整开发与 Port 协同指南](docs/DEVELOPMENT_GUIDE.md)、[docs/handoff.md](docs/handoff.md)、[AGENTS.md](AGENTS.md)、[M6GA-Plugins 仓库规范](CONTRIBUTING.md)、[发布操作手册](docs/RELEASE_GUIDE.md)、[插件模板](docs/PLUGIN_TEMPLATE.md)、[下载器接口契约](docs/DOWNLOADER_API.md) 与 [致谢与参考仓库](CREDITS.md)。

## 常用命令

```sh
make validate       # main 稳定校验（要求正式版本号与非空 verified_hardware）
python3 -B scripts/build_plugin.py --channel beta  # dev 第三轮内测校验（放行预发布版本）
make plugins        # 编译 plugins/ 下所有已收录插件（需设置 FENESTRA_SDK_DIR）
make pack           # 将所选插件以 FAT32 短文件名放入 build/FENESTRA/PLUGINS
make pack PLUGINS="guide shutter" PACK_DIR=build/subset  # 改选插件时用新的输出目录，保留旧包
make test           # 运行仓库规范与所有 plugins/*/tests 宿主机测试
make check          # 运行公开导出脱敏检查
make release-json   # 从 plugins/*/ 全量生成聚合索引 release.json（m6ga.release/v2，维护者使用）

# 单插件发布元数据与更新日志解析（供 CI / release-plugin.yml 使用）
python3 -B scripts/build_plugin.py --plugin-info shutter --channel stable
python3 -B scripts/build_plugin.py --gen-changelogs --changelogs-dir build/changelogs shutter

# 统一合集包打包与测试通道索引更新（供 release-bundle.yml 使用）
python3 -B scripts/build_plugin.py --channel beta --compile --pack-bundle build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip <plugin_ids...>
python3 -B scripts/build_plugin.py --update-bundle build/release-beta.json --channel beta --base-release release.json --bundle-tag v0.5.0-beta.2 --bundle-artifact build/bundle/M6GA-Plugins-v0.5.0-beta.2.zip --release-url-base <URL>

# 单独构建/测试某个插件（插件目录完全自包含）
make -C plugins/lang_switch validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra
```

## 分组验证

`make pack` 使用清单中的 FAT32 短文件名，`release.json` 通过 `card_file` 列出对应关系。独立编译仍保留完整插件 ID。请勿直接把长文件名产物当作 FAT32 安装目录使用。切换插件组合时指定新的 `PACK_DIR`，防止混用旧文件。

Z6III C2.01 的 Alpha 4 开发版在 QEMU 中一次全量枚举时曾出现 `FX_BUDGET`，仅 22 个进入运行态。按下面两组（当前 12 个与 19 个，共 31 个插件）分别冷启动时均可进入运行态。此结果只覆盖启动，功能效果仍需逐项验证。

```sh
make pack PACK_DIR=build/group-a PLUGINS="af_overlay ai_model_switch battery_guard burst_c40 cfgmenu compose debug_bridge desqueeze facereg fn3 grid_unlock photo_look"
make pack PACK_DIR=build/group-b PLUGINS="guide gyro_sidecar hlrange lang_switch nlog_nr nraw_tier opengate photo_enhance photo_tools pixel_shift r3d_ne raw_precapture recfx safe_format shutter theme video_color_lut vidrate vorient"
```

## 许可证与致谢

本仓库代码按 [PolyForm Noncommercial 1.0.0](LICENSE) 提供，摄影用途额外许可见 [EXCEPTIONS.md](EXCEPTIONS.md)，署名声明见 [NOTICE](NOTICE)，上游项目致谢与参考仓库清单见 [CREDITS.md](CREDITS.md)。
