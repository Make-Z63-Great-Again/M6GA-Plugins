# 录像码率（vidrate）

降低相机自带 H.265 录像码率，或选择 ProRes 422 的较小档位（422 / LT / Proxy），延长单卡录制时长，适用于尼康 Z6III（C2.01）。不写闪存 / NVM，默认均为原厂设置。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：
  - `service:card.files`（读写配置与日志）
  - `service:camera.video.quality` v2
  - `service:camera.video.prores` v1
  - `service:z63.menu` v2
- 冲突插件：`h265_quality`、`prores_ctrl`
  - 说明：本插件已整合原 `h265_quality`（H.265 码率缩放）与 `prores_ctrl`（ProRes 422 HQ/422/LT/Proxy 档位选择及 `RwprPolicyRecord` v3 策略构建）的能力，同时安装会冲突。
- 闪存 / NVM：不写入；仅在录像期间由 Port 按请求调整码率/档位，待机、回放及停止/卸载插件后恢复原厂码率。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：H.265 与 ProRes 码率选择已迁出扩展功能菜单，声明于 `FXH_PLACE_NATIVE_VIDEO_FILE`（原厂视频文件类型菜单 `0x116`）；待配合新 Port 真机回归验收。

- 插件放置：`<启动盘>:\FENESTRA\PLUGINS\vidrate.wlm`
- 菜单位置：原厂视频文件类型菜单 `0x116`（`FXH_PLACE_NATIVE_VIDEO_FILE`）› **录像码率**（三行）：
  - **H.265 码率**：`100%, 原厂` / `60%` / `45%` / `30%` / `20%`
  - **ProRes 422**：`HQ, 原厂` / `422` / `LT` / `Proxy`
  - **状态**：显示等待录像 / 准备录像 / 正在录像 / 正在收尾、录完再生效，或不可用原因
- 使用注意事项：
  - 码率越低，细节与暗部损失越大。
  - 少数 H.265 格式降低后会触发原厂切换编码类，Port 将保持原厂码率，状态行显示「此格式仍为原厂」。
  - ProRes 422 切换为较小档位后，机身仍按 HQ 估算剩余时间与单段上限，因此可能早于存储卡实际写满前停止。
  - 录像中修改设置会显示「录完再生效」，当前段结束后自动应用新设置。
  - ProRes RAW、N-RAW、H.264 与音频不受影响。
  - 常规框架默认可能锁定相关能力（状态显示「用不了」），需配合已开放对应服务的底座构建验证。
- 配置文件与日志：
  - `VIDRATE.CFG`：2 位数字设置（H.265 档位索引、ProRes 档位索引），开机自动恢复，默认均为原厂（`00`）。
  - `VIDRATE.LOG` 在初始化查询后和检测到录像段号或阶段变化时，记录格式、帧率、原厂与目标码率、ProRes 档位信息。
    - `ms` 取自底座 `time_ms`，为系统计数器换算成毫秒后的低 32 位。`ms 10687` 表示采样时读数为 10.687 秒，单条记录无法推算开机、插件加载或录像时长。
    - `ready` 和 `reason` 只描述 ProRes 422 的非 HQ 档位。`ready 0 reason 3` 表示底座限制为原厂 HQ（`FX_CAPABILITY`）。默认设置下查询成功也会出现，若请求 422、LT 或 Proxy 则无法生效。H.265 码率另看 `h265`、`result`、`stock` 和 `used`。

## 测试记录

- 宿主机单元测试：`python -B -m unittest discover -s plugins/vidrate/tests -v`（通过，3/3，覆盖默认原厂与配置读写、H.265 档位与 `FX_STALE` 重试、`RWHQ_ROW_KEEPS_CLASS`、ProRes 422 档位与 `rwpr_policy_valid` CRC/格式校验、`FX_BUSY` 录完自动补发、`VIDRATE.LOG`、旧版 Port 降级提示、ABI 头文件一致性校验）。
- 构建校验：`python -B scripts/build_plugin.py vidrate --compile`（通过，portable EL0，`required=0x370000`）。
- 真机测试：**待真机验证**（尚未在 Nikon Z6III 实机上完成新版底座端到端录像验证）。

## 更新日志

### 未发布

- [fixed] 启动恢复和切换档位均先查能力，检查设置应答后再回读百分比、格式范围或 ProRes 档位及启用标志。未确认的请求不保存，忙时等录制结束。已确认的设定只代表下一条适用记录的目标，不能证明实际文件码率。
- [compat] Alpha 5 默认构建仍禁止 H.265 降码率和 ProRes 非 HQ，未放开录制阶段或码率使用方的验证条件。

### v0.1.2 (2026-12-26)

- 在日志中说明系统时间戳和 ProRes 422 档位限制，保留原有数字字段。宿主测试对齐底座返回码，覆盖原厂 HQ、非 HQ 可用与服务缺失的日志。

### v0.1.1 (2026-12-26)

- 忽略截断配置。底座拒绝设置时回退，录像期间暂缓保存，档位生效后才写入配置。
- 按 `m6ga.plugin/v1` 规范迁入仓库，补齐维护者、`service:` 依赖前缀、独立 `Makefile`、5 节 `README.md` 与宿主机单元测试。
- 同步 `plugins/grid_unlock` 最新版 `include/common/*`、`src/common/*`（含 `FXH_PLACE_*` 枚举与 `menu2` 轮询/刷新修复）。
- 同步 `M6GA-Fenestra` v0.4.0-alpha.3 权威 ABI 头文件 `port_video_rates.h`、`h265_quality_record.h`、`record.h`。
- 声明与 `h265_quality`、`prores_ctrl` 冲突，明确本插件已整合两者能力。
- 修复 `src/module.c` 中 `look()` 返回 `FX_OK` 覆盖 `failed[k] == FX_BUSY` 导致录像结束后未能自动补发 `apply(k)` 的问题。
