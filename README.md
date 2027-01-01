# M6GA-Plugins

本项目维护 Fenestra Portable（EL0）WLM 插件。仓库收敛为两条常驻分支：**`main`**（仅收录通过真机验收的稳定插件与基建，对应 `catalog/release.json`）与 **`dev`**（唯一长期测试集成主干，对应 `catalog/release-beta.json`）。支持单插件独立发版（`<id>@vX.Y.Z[-beta.N]`）与统一插件合集包发版（`vX.Y.Z[-beta.N]`）。

> **当前处于第三轮内测**：接手开发、修 Bug 或发版前请先读 [AGENTS.md](AGENTS.md) 与实时交接账本 [docs/handoff.md](docs/handoff.md)（每次更新必须同步更新）。短期开发/修复分支命名为 `plugin/<id>` 或 `plugin/<id>/<topic>`，合并即删。

## 核心规则

- **一插件一目录**：每个插件完全自包含于 `plugins/<id>/`（含 `plugin.json`、唯一的 `README.md`、源码与本地测试）。
- **零冲突 PR（CI 强制校验）**：插件 PR 从 `main` 切分支（`plugin/<id>` 或 `plugin/<id>/<topic>`），**只允许改动 `plugins/<id>/` 内部文件**，不得触碰根目录共享文件（`release.json`、`Makefile`、`scripts/` 等）。GitHub Actions（`.github/workflows/plugin-ci.yml`）会自动运行 `scripts/build_plugin.py --check-pr origin/main` 拦截越界改动；仅维护者打 `infra` 标签的基建 PR 可修改根目录文件。
- **两级 Makefile 构建**：每个插件目录内置独立的 `plugins/<id>/Makefile`，可进入目录直接 `make` / `make test` / `make validate` 单独编译与测试；根目录 `Makefile` 由维护者统一维护，决定全量/发布构建包含哪些插件。
- **单文档规范**：每个插件只维护一份 `plugins/<id>/README.md`，内含「维护者」与「更新日志」等固定章节。
- **插件矢量图标**：每个插件在 `plugins/<id>/icon.svg` 提供统一风格的原创 SVG 图标（`64×64`、`viewBox="0 0 64 64"`、零外链/零位图内嵌，按分类配色，深浅背景皆可读），仅供官网与下载器展示，不写入 `plugin.json` 的 `assets[]`（不随插件打入存储卡运行目录）。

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

本仓库代码按 [PolyForm Noncommercial 1.0.0](LICENSE) 提供，摄影用途额外许可见 [EXCEPTIONS.md](EXCEPTIONS.md)，署名声明见 [NOTICE](NOTICE)，上游项目致谢与参考仓库完整表格见 [CREDITS.md](CREDITS.md)。

### 上游致谢与参考项目

本项目参考了 **RdWing 的 z63patch**（<https://github.com/RdWing/z63patch>）的研究成果和思路，并同时致谢及参考了以下全部上游开发者与社区开源项目。**所有上游项目均仅作技术研究、功能行为对照、架构启发或离线仿真调试参考与致谢；本仓库不并入任何与 `PolyForm-Noncommercial-1.0.0` 不兼容的 AGPL / GPL 源代码、二进制载荷、模型权重、固件、图标或其他受保护资产。**

- **RdWing / z63patch**（<https://github.com/RdWing/z63patch>）— AGPL-3.0-only（上游注明 `DO_NOT_FLASH`）：参考了 RdWing 的 z63patch 的研究成果和思路（Nikon Z6III 固件补丁研究、功能行为对照与模拟器研究）；未并入其 AGPL-3.0-only 代码或资产。
- **WonderLantern / Fenestra**（<https://github.com/WonderLantern/Fenestra>）— CC BY-NC-SA 4.0（附 `EXCEPTIONS.md` 商业摄影许可）：相机固件扩展运行时、`.wlm` Portable EL0 模块架构、服务 ABI 与 AnyZCam 卡启动打包设计上游；遵循各自 `LICENSE`/`NOTICE` 署名与边界。
- **NLoader Developers（ShiSheng233）**（<https://github.com/ShiSheng233/NLoader>、<https://github.com/ShiSheng233/NLoader-apps>）— MIT + Commons Clause v1.0：面向 Nikon EXPEED 7 全系的开源扩展加载器、SDK、CLI 与相机端示例应用；启发早期插件生命周期与机内交互参考（本仓库仅面向 Fenestra Portable EL0 ABI）。
- **RdWing / z8-qemu**（<https://github.com/RdWing/z8-qemu>）— GPL-2.0：Nikon Z8 C3.11 QEMU 实验性仿真器（虚拟存储与多图层 UI 调试参考）；仅作参考/致谢，未并入 GPL-2.0 代码或资产。
- **XinmiaoZhao / NikonFirmwarePatch**（<https://github.com/XinmiaoZhao/NikonFirmwarePatch>）— GPL-3.0-only：Nikon Z8 C3.11 社区补丁与高级摄影/视频功能行为对照参考；仅作参考/致谢，未并入 GPL-3.0-only 代码或资产。
- **WonderLantern / z63-qemu**（<https://github.com/WonderLantern/z63-qemu>）— 未声明顶层统一许可证（面向 QEMU 派生部分须按 QEMU GPL-2.0 核实）：Nikon Z6III QEMU 补丁与离线模拟/PTP 调试工具链参考；仅作离线调试参考/致谢，未并入不兼容代码或资产。
- **71031123 / z63-qemu**（<https://github.com/71031123/z63-qemu>）— GPL-2.0：Z6III 全硬件基线离线 QEMU 仿真环境、虚拟存储与显示/录制扩展调试参考；仅作离线调试参考/致谢，未并入 GPL-2.0 代码或资产。
- **WonderLantern / zr-qemu**（<https://github.com/WonderLantern/zr-qemu>）— GPL-2.0：Nikon ZR 独立 QEMU 仿真器参考；仅作参考/致谢，未并入 GPL-2.0 代码或资产。
- **WonderLantern / nikon-fw-key-tool**（<https://github.com/WonderLantern/nikon-fw-key-tool>）— GPL-3.0：早期 Nikon 固件密钥方案对照研究参考；仅作参考/致谢，未并入 GPL-3.0 代码或资产。
- **WonderLantern / z30-sapp**（<https://github.com/WonderLantern/z30-sapp>）— MIT：Nikon Z30 裸机 `SAPP.BIN` 引导机制参考；仅作参考/致谢。
- **WonderLantern / e7-bird-network**（<https://github.com/WonderLantern/e7-bird-network>）— 未声明统一软件许可（`NOTICE` 明确模型资产不附统一许可）：EXPEED 7 鸟类识别神经网络 CPU 复现与验证研究参考；仅作参考/致谢，不复制模型资产。
- **AnyZcam / zplugin-examples**（<https://github.com/AnyZcam/zplugin-examples>）— AGPL-3.0：SAPLUGIN v6/v7 `.zplugin` 格式与卡启动加载示例参考；仅作参考/致谢，未并入 AGPL-3.0 代码或资产。
- **AnyZcam / ZFlashCore · ZFlashKit · ZFlashCli · cardtool**（<https://github.com/AnyZcam/ZFlashCore>、<https://github.com/AnyZcam/ZFlashKit>、<https://github.com/AnyZcam/ZFlashCli>、<https://github.com/AnyZcam/cardtool>）— CC BY-NC-SA 4.0：AnyZCam 免密钥卡启动安装、校验、回滚与启动卡工具链参考；仅作参考/致谢。
- **Ran-ying / Z63**（<https://github.com/Ran-ying/Z63>）— MIT：EXPEED 7 固件容器结构与研究笔记参考；仅作参考/致谢。
- **PIPA12344 / Fenestra-Z8-C311-source**（<https://github.com/PIPA12344/Fenestra-Z8-C311-source>）— CC BY-NC-SA 4.0（附商业摄影例外）：Nikon Z8 C3.11 Fenestra 移植源码与工具链参考；仅作参考/致谢。
- **QHXWL / zf-burst-precapture**（<https://github.com/QHXWL/zf-burst-precapture>）— CC BY-NC-SA 4.0：Nikon Zf C3.01 Fenestra 连拍 / 预拍模块参考；仅作参考/致谢。
- **QHXWL / zf-topscreen**（<https://github.com/QHXWL/zf-topscreen>）— CC BY-NC-SA 4.0：Nikon Zf C3.01 肩屏信息定制模块参考；仅作参考/致谢。
- **JKWTCN / z7ii-extensions**（<https://github.com/JKWTCN/z7ii-extensions>）— MIT：Nikon Z7 II（EXPEED 6）开源固件扩展项目参考；仅作参考/致谢。
- **PuzzleFF / zfc-patchkit**（<https://github.com/PuzzleFF/zfc-patchkit>）— MIT：Nikon Zfc 功能补丁工具包参考；仅作参考/致谢。
- **YCX81 / expeed7-models**（<https://github.com/YCX81/expeed7-models>）— 未声明顶层统一许可证（`README` 仅标注 `measurement/` 为 AGPL-3.0-only，模型与权重按上游单独条款处理）：EXPEED 7 主体识别模型研究与模型文件格式说明参考（本仓库不托管模型权重，需用户自行获取）；仅作参考/致谢，不复制模型或测量脚本。

以上项目的详细说明与合规边界同步维护于 [CREDITS.md](CREDITS.md) 与 [NOTICE](NOTICE)。
