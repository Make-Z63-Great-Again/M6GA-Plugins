# R3D NE（r3d_ne）

Nikon Z6III C2.01 的 R3D NE 格式与命名策略便携 WLM 插件；默认关闭（`switch.default=false`）。仅迁移业务决策（不含固件地址、汇编或 cave 原语）。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.video.r3d_ne` v1、`service:camera.card.config` v1、`service:z63.menu`
- 冲突插件：无（实际站点占用与 cave 冲突由 Port 服务拒绝）
- 闪存 / NVM：不写入；Alpha 5 功能分支按模块文件名保存配置，保留旧编号文件但不自动读取。首次升级或改用不同文件名后，请重新确认开关。配置记录格式（开头 20 B，magic `0x52334431`，version 1，`value0` 仅接受 0/1）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/r3d_ne.wlm`
- 菜单位置：
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频 › R3D NE`（`cat_video`，`r3d_ne.gate`，ON/OFF 总开关；开启仅注册 `0x116` 互斥入口而不强切当前录制格式，关闭则注销入口并在已启用时发送 `CLEAR` 恢复原厂）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `MUTEX_OPTION` 直接接入 **`视频拍摄菜单 › 视频文件类型 (0x116)`** 的预留互斥行 `0x31E1`（`R3D NE`），与原厂格式互斥；选择其他原厂格式自动恢复默认且保留总开关（`KEEP_GATE`）。
- 启动时等待底座状态的 `READY` 标志。真实菜单操作优先于旧配置，不以文件服务绑定成功推断就绪。
- 选择前和应用后的状态查询遇忙时，最多重试 16 次查询。只有写入器就绪且实际文件类型为 7 时才确认开启。当前服务不提供 R3D 独立码率档位。
- 策略模块（`include/r3d_ne_policy.h` / `src/r3d_ne_policy.c`，纯 C11）：
  - Hook 决策：TENC fmt 7/6、NEV 命名与 DCF 选择器 13（`R3D`）、selector 3/0、container selector 5 → `0x17`、mode 3 → `NR3D` 模板、FourCC 与模板魔数改写。
  - 状态机：按 26 个站点与 cave 分类为 FOREIGN/STOCK/CAVE/ARMED，fail-closed 规划 enable/disable。
  - 服务校验与重试：SET 校验顺序（参数 → STALE → BUSY → CAPABILITY）、CLEAR 错误映射、`FX_BUSY` 重试严格限制 16 次。
- 停用与回滚：关闭开关或 `FX_EVENT_STOP` 时向 `camera.video.r3d_ne` 发送 CLEAR 恢复原厂状态。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/r3d_ne/tests -v`（通过，3/3：清单/README 校验、`r3d_ne_policy_test.c`、`r3d_ne_module_test.c`）
- 构建校验：`python -B scripts/build_plugin.py r3d_ne --compile`（通过，portable EL0，`required=0x350000`）
- 待 Port / 真机验证：需在含 `camera.video.r3d_ne` v1 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证菜单切换、配置恢复与实际 R3D NE 录制链路。

## 更新日志

### 未发布

- [fixed] 原厂菜单先应用格式、后送达选择事件时，插件按最新状态回读保存选择，避免下次启动恢复旧格式。
- [fixed] 原厂文件类型为 0 时，允许选择 R3D NE 并在下次启动时恢复已保存的选择。宿主测试覆盖选择、保存和恢复。真机菜单及录制文件仍待复验。
- [compat] 当前 `camera.video.r3d_ne` v1 只提供格式状态、启用和恢复。R3D 码率选择与回读仍需配套 Port 提供原生接口；Alpha 5 报告的 MOV/N-Log 文件不满足 R3D 录制验收条件。
- [fixed] 切回原厂视频格式后再次选择 R3D NE 时，先读取机身当前状态，避免旧缓存吞掉第一次选择。待真机复验。
- [fixed] 视频文件类型切换被拒绝时，按实际格式恢复勾选。配套 Port 从插件读取 R3D NE 标题和帮助，原厂格式确认后才退出 R3D NE。
- [fixed] 仅在底座确认 APP_READY 后访问配置。提前操作会跳过旧配置，录制忙时每 500 毫秒重试关闭，回读确认后才保存。
- [compat] 配套 Port 在关闭或停用时只撤销本次启用的改动，保留用户后来选择的格式。录制期间延至空闲处理，真机待验收。

### v0.1.0 (2026-12-26)

- 根据底座就绪标记或有效的用户菜单事件加载配置，拒绝短回复和无效开关值。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h`，对齐最新版 `z63_ext_abi.h` 与 `origin/dev-all-features-20261224` 服务 ABI。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
