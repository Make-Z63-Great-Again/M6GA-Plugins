# R3D NE（r3d_ne）

Nikon Z6III C2.01 的 R3D NE 格式便携 WLM 插件，默认关闭（`switch.default=false`）。WLM 管理菜单选择和配置，配套 Port 负责录制。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座 ABI：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。录制需配套包含 R3D NE 原厂 N-RAW 路径的 Port。
- 依赖服务：`service:camera.video.r3d_ne` v1、`service:camera.card.config` v1、`service:z63.menu`
- 冲突插件：无（录制路由异常时 Port 服务拒绝启用）
- 闪存 / NVM：不写入；Alpha 5 功能分支按模块文件名保存配置，保留旧编号文件但不自动读取。首次升级或改用不同文件名后，请重新确认开关。配置记录格式（开头 20 B，magic `0x52334431`，version 1，`value0` 仅接受 0/1）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/r3d_ne.wlm`
- 菜单位置：
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频 › R3D NE`（`cat_video`，`r3d_ne.gate`，ON/OFF 总开关；开启仅注册 `0x116` 互斥入口而不强切当前录制格式，关闭则注销入口并在已启用时发送 `CLEAR` 恢复原厂）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `MUTEX_OPTION` 接入 **`视频拍摄菜单 › 视频文件类型 (0x116)`** 的互斥行 `0x31E1`（`R3D NE`）。选中后，父页同一视频文件类型行（`0x31B8`）显示 `R3D NE`。明确选回 N-RAW 或其他原厂格式会取消已保存或待恢复的 R3D NE 偏好，总开关保持开启。
  - 取景显示需配套支持 R3D NE 图标的 Port。确认选中后，取景画面的文件类型标识显示 `R3D NE`，切回原厂格式或关闭功能后在下次刷新时还原。仅打开扩展功能开关不会更换图标。
  - 录制品质沿用原厂 **`视频拍摄菜单 › 视频品质（N-RAW）`** 的高品质或标准选项，R3D NE 与 N-RAW 共享该偏好。
- 启动时等待底座状态的 `READY` 标志。真实菜单操作优先于旧配置，不以文件服务绑定成功推断就绪。
- 选择前和应用后的状态查询遇忙时最多重试 16 次。服务 v1 的 SET 仍使用逻辑请求号 7。只有 Port 确认已启用并报告原厂文件类型 6 时，插件才确认并保存 R3D NE。
- 配套 Port 走原厂 N-RAW 的 RAW 录像请求，为本次 R3D NE 录制使用专属 `.R3D` 文件路径及 `NR3D` 视频轨道样本描述。真机生成的文件、解码兼容性和录制稳定性待验证。
- 停用与回滚：关闭开关或 `FX_EVENT_STOP` 时向 `camera.video.r3d_ne` 发送 CLEAR 恢复原厂状态。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/r3d_ne/tests -v`（通过，3/3：清单/README 校验、`r3d_ne_policy_test.c`、`r3d_ne_module_test.c`）
- 第三轮 #13 的 `queued-pick` 和 `inflight-pick` 用例覆盖注册后立即点选、写回期间点选、反向切回和徽标已撤销时的停用清理。配套 Port 的 `python -B -m unittest tests.test_z63_menu3 tests.test_ms_video_color -v` 覆盖父页刷新、取景图标切换与还原。
- 构建校验：`python -B scripts/build_plugin.py --channel beta r3d_ne --compile`（通过，portable EL0，`required=0x350000`）
- 取景显示已完成宿主和离线控件回放。机身屏幕、电子取景器及菜单返回时的实际刷新时机待真机确认。
- 待真机验证：在 Nikon Z6III C2.01 上验证菜单切换、两档品质、配置恢复、实际 `.R3D` 文件及兼容性。

## 更新日志

### 未发布

- [fixed] 使用原厂 N-RAW 录像路径。服务报告格式 6 且选中已确认才保存 R3D NE，旧端报告格式 7 时保持未选中。
- [added] 原厂视频文件类型父页显示 R3D NE。品质沿用原厂 N-RAW 高品质和标准，重选 N-RAW 会清除 R3D NE 偏好。
- [fixed] 原厂菜单先应用格式、后送达选择事件时，插件按最新状态回读保存选择，避免下次启动恢复旧格式。
- [fixed] 原厂文件类型为 0 时，允许选择 R3D NE 并在下次启动时恢复已保存的选择。宿主测试覆盖选择、保存和恢复。真机菜单及录制文件仍待复验。
- [fixed] 切回原厂视频格式后再次选择 R3D NE 时，先读取机身当前状态，避免旧缓存吞掉第一次选择。待真机复验。
- [fixed] 视频文件类型切换被拒绝时，按实际格式恢复勾选。配套 Port 从插件读取 R3D NE 标题和帮助，原厂格式确认后才退出 R3D NE。
- [fixed] 仅在底座确认 APP_READY 后访问配置。提前操作会跳过旧配置，录制忙时每 500 毫秒重试关闭，回读确认后才保存。
- [compat] 配套 Port 在关闭或停用时只撤销本次启用的改动，保留用户后来选择的格式。录制期间延至空闲处理，真机待验收。

### v0.1.1 (2026-12-29)

- [fixed] 启动时优先处理已排队的文件类型选择，按确认结果同步勾选和父页标识。徽标已撤销时仍能清理 R3D NE 选项。
- [compat] 配套 Port 在确认选择后刷新父页，并在取景画面独立显示和还原 R3D NE 文件类型图标。

### v0.1.0 (2026-12-26)

- 根据底座就绪标记或有效的用户菜单事件加载配置，拒绝短回复和无效开关值。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h`，对齐最新版 `z63_ext_abi.h` 与 `origin/dev-all-features-20261224` 服务 ABI。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
