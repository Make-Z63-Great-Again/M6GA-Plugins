# N-RAW 档位（nraw_tier）

Nikon Z6III C2.01 的 N-RAW 档位映射、码率预算、6K Open Gate 安全上限与剩余时长行策略插件；默认关闭（`switch.default=false`）。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）可完成便携 `.wlm` 编译；业务服务 `camera.video.codec_nraw` v2 **需配合含对应服务的扩展 Port（`dev-all-features-20261224` 或后续合入 `main`）**
- 依赖服务：`service:camera.video.codec_nraw` v2、`service:z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入；配置为 `A:/DCIM/100NCZ63/b_nraw.cfg`（20 B，APP_READY 前无卡 I/O）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/nraw_tier.wlm`
- 菜单位置：原厂视频 N-RAW 页（`native_video_nraw`，`order: 20`，子页 `nraw.tier`），提供 **默认 / High / Fine / Normal / Basic** 五个单选行，实时反映 Port 应用状态（`未选` / `已生效` / `失败`）。
- 运行时行为：
  - 打开 `camera.video.codec_nraw` v2，先读 72 B STATUS，再以 `expected_revision` 发送 396 B `FxZ63NrawPolicySet`（完整参数由插件持有，Port 不保存第二份策略表）。
  - 选择档位后发送 v2 SET，忙时有限重试；关闭、`FX_EVENT_STOP`、capability/stale 或绑定 detach 时发送 CLEAR 恢复原厂直通。
- 策略与数据（`include/nraw_tier_policy.h` / `src/nraw_tier_policy.c`，纯 C11）：
  - factor 表 `10,20,30,40,50,60,70,15,25`，按 `factor * width * height / 80` 向上对齐 512 B。
  - Lease 映射：Fine 将 stock High(2) 降到 1；Basic 将 stock Normal(7) 降到 0；High 在 6K Open Gate 映射到 8 并受 6,753,792 B 上限封顶到 1。
  - 剩余时长 46 行按 High/Normal 行对插值 `norm + (high - norm) * (factor - 15) / 15`；仅 MovieFileType 6 生效。
- 停用与回滚：在菜单选「默认」或禁用插件即可恢复原厂 N-RAW 直通。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/nraw_tier/tests -v`（通过，3/3：清单/README 校验、`nraw_tier_policy_test.c`、`nraw_tier_module_test.c` 含 `select`/`refused`/`status`/`disable` 四组模式）
- 构建校验：`python -B scripts/build_plugin.py nraw_tier --compile`（通过，`nraw_tier.wlm` 12,052 B，portable EL0，`required=0x310000`）
- 待 Port / 真机验证：需在含 `camera.video.codec_nraw` v2 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证真实 N-RAW 录制、Open Gate 录速与回放。

## 更新日志

### v0.3.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_nraw_service.h` 与 `include/fenestra_z63_sdk.h`，移除外部头路径依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
