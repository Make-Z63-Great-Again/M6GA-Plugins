# N-RAW/H.265 开放式画幅（opengate）

Nikon Z6III C2.01 N-RAW 4K/6K、ProRes 与 H.265 3:2 Open Gate 格式/档位策略与运行时发布器 portable WLM 插件，默认关闭。

> [!IMPORTANT]
> 本插件在首次发布前已从主线 Port（`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）移除，需配合 `thin-all-20261223` 或后续重新合入 `z63.opengate` v2 服务的 Port 使用。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 编译底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 运行时依赖：`thin-all-20261223` 或后续重新合入 `z63.opengate` v2 服务的 Port
- 依赖服务：`service:z63.opengate` v2、`service:z63.menu` v1/v2、`service:z63.gate` v1
- 冲突插件：无（独占 `z63.opengate` 策略绑定）
- 闪存 / NVM：不写入；不含固件地址、指针、卡 I/O 或原生几何/AF/HDR 表。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/opengate.wlm`
- 默认状态：关闭（`switch.default=false`）。
- 菜单位置：原厂视频文件类型菜单（`native_video_file`，`order: 60`，`Open Gate 3:2`）。
- 模块结构：
  - `include/opengate_policy.h` + `src/opengate_policy.c`：纯策略状态机（plan 选择、几何表同步与回退、N-RAW 头与 dims/sensor 规则、分类器、帧适配与 AF 映射）。
  - `include/opengate_config.h` + `src/opengate_config.c`：紧凑策略表，与 `fenestra_opengate_service.h` 中 `FxZ63OpenGatePolicy` 尺寸严格一致。
  - `src/module.c`：运行时打开 `z63.opengate` v2，读取 `STATUS.revision` 后发布一次 `POLICY`；遇 `FX_STALE` / `FX_BUSY` 重读重试；退出时关闭绑定由 Port 还原 stock 几何。
- 停用与回滚：退出时关闭绑定，空闲态立即还原、录制中延迟到空闲；也可保持开关关闭或重命名为 `opengate.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py opengate`（通过）
- 编译产物：`python -B scripts/build_plugin.py opengate --compile`（通过，`opengate.wlm` 12,116 B，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/opengate/tests -v`（通过，2/2）
- 真机验证：未验证（需配合含 `z63.opengate` v2 服务的 Port）。

## 更新日志

### v0.2.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_opengate_service.h`、`include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`，移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
