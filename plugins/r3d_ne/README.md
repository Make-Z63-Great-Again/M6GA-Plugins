# R3D NE（r3d_ne）

Nikon Z6III C2.01 的 R3D NE 格式与命名策略便携 WLM 插件；默认关闭（`switch.default=false`）。仅迁移业务决策（不含固件地址、汇编或 cave 原语）。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）可完成便携 `.wlm` 编译；业务服务 `camera.video.r3d_ne` v1 **需配合含对应服务的扩展 Port（`dev-all-features-20261224` 或后续合入 `main`）**
- 依赖服务：`service:camera.video.r3d_ne` v1、`service:camera.card.config` v1、`service:z63.menu`
- 冲突插件：无（实际站点占用与 cave 冲突由 Port 服务拒绝）
- 闪存 / NVM：不写入；配置保存于插件自身记录文件（开头 20 B，magic `0x52334431`，version 1，`value0` 仅接受 0/1）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/r3d_ne.wlm`
- 菜单位置：原厂视频文件类型页（`native_video_file`，`order: 50`，开关行 `r3d_ne.mode`）。
- APP_READY 门禁：先通过无副作用的 `z63.file` attach 探测确认 APP_READY，再打开 `camera.card.config`；目标缺少该探针时延迟到首个原生 UI 事件后才触卡。
- 策略模块（`include/r3d_ne_policy.h` / `src/r3d_ne_policy.c`，纯 C11）：
  - Hook 决策：TENC fmt 7/6、NEV 命名与 DCF 选择器 13（`R3D`）、selector 3/0、container selector 5 → `0x17`、mode 3 → `NR3D` 模板、FourCC 与模板魔数改写。
  - 状态机：按 26 个站点与 cave 分类为 FOREIGN/STOCK/CAVE/ARMED，fail-closed 规划 enable/disable。
  - 服务校验与重试：SET 校验顺序（参数 → STALE → BUSY → CAPABILITY）、CLEAR 错误映射、`FX_BUSY` 重试严格限制 16 次。
- 停用与回滚：关闭开关或 `FX_EVENT_STOP` 时向 `camera.video.r3d_ne` 发送 CLEAR 恢复原厂状态。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/r3d_ne/tests -v`（通过，3/3：清单/README 校验、`r3d_ne_policy_test.c`、`r3d_ne_module_test.c`）
- 构建校验：`python -B scripts/build_plugin.py r3d_ne --compile`（通过，`r3d_ne.wlm` 12,882 B，portable EL0，`required=0x350000`）
- 待 Port / 真机验证：需在含 `camera.video.r3d_ne` v1 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证菜单切换、配置恢复与实际 R3D NE 录制链路。

## 更新日志

### v0.1.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h`，对齐最新版 `z63_ext_abi.h` 与 `origin/dev-all-features-20261224` 服务 ABI。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
