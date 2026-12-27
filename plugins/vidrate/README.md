# 录像码率（vidrate）

为尼康 Z6III（C2.01）请求 H.265 目标码率和 ProRes 422 档位。默认关闭，不写闪存或 NVM。当前配套 Port 的常规构建只允许原厂 H.265 码率和 ProRes 422 HQ，其他档位阻塞待真机验收。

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

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_video`）仅放置 `vidrate.gate` 总开关。通过 `z63.menu` v3 移除 `0x116` 上的独立「录像码率」行：ProRes 422 / LT / Proxy 通过 `MUTEX_OPTION` 与原厂 `ProRes 422 HQ` 并列（`prores.ready == 0` 时不注册，保持 HQ 锁定）；H.265 码率子页通过 `INSERT_ROW` + `COND_PARENT_ROW_EQ(0x31BA)` 仅在 H.265 10-bit 的色调模式页下显示。待配合新 Port 真机回归验收。

- 插件放置：`<启动盘>:\FENESTRA\PLUGINS\vidrate.wlm`
- 菜单位置（`z63.menu` v3）：
  - `设定 › 扩展功能 › 视频功能 › 录像码率`：仅 ON/OFF 总开关（`vidrate.gate`）
  - `视频拍摄菜单 › 视频文件类型 (2:0x0116)`：当 `prores.ready == 1` 时并列显示 `ProRes 422` / `ProRes 422 LT` / `ProRes 422 Proxy`（`group_key=1`, `11821..11823`）
  - `视频拍摄菜单 › 视频文件类型 (H.265 10-bit) › 色调模式 (2:0x0117) › H.265 码率`：进入插件子页（`H.265 码率` / `ProRes 422` / `状态`）
- 使用注意事项：
  - 码率越低，细节与暗部损失越大。
  - 少数 H.265 格式降低后会触发原厂切换编码类，Port 将保持原厂码率，状态行显示「此格式仍为原厂」。
  - ProRes 422 切换为较小档位后，机身仍按 HQ 估算剩余时间与单段上限，因此可能早于存储卡实际写满前停止。
  - 录像中修改设置会显示「录完再生效」，当前段结束后自动应用新设置。
  - ProRes RAW、N-RAW、H.264 与音频不受影响。
  - 两个服务分别确认能力、设置应答和状态回读。任一项回读异常会请求恢复原厂，忙时等该服务恢复可写后再确认，保留上次已保存的偏好。
- 配置文件与日志：
  - `VIDRATE.CFG` 保存 H.265 和 ProRes 档位索引，依次为 `0–4` 和 `0–3`。接受两位数字、两位数字加 LF 或 CRLF。缺文件时沿用原厂 `00`，首次确认变更后才创建。格式损坏、读取或关闭失败时，两项都不恢复，本次运行也不覆盖该配置。
  - 只保存经服务确认的变更。等待录像收尾期间不写卡。写入或关闭失败时保留内存中的选择，等下一次确认变更再保存。卡服务使用截断写，写入中断时无法保证原文件完整。
  - `VIDRATE.LOG` 记录初始化查询、录像段号、阶段和采样到的编码行结果变化。启动时只记在内存中，采到录像结束并确认空闲后才写出。停用时不补写配置或日志。
    - `blocked` 是 H.265 当前限制原因，`unverified` 是待验证项位掩码。`used` 是行副本中的目标值（bit/s），`row_applied 1` 仅说明本段编码配置副本已缩放。未采到有效行时的零值不代表文件码率。
    - `ms` 取自底座 `time_ms`，为系统计数器换算成毫秒后的低 32 位。`ms 10687` 表示采样时读数为 10.687 秒，单条记录无法推算开机、插件加载或录像时长。
    - `ready` 和 `reason` 只描述 ProRes 422 的非 HQ 档位。`ready 0 reason 3` 表示底座限制为原厂 HQ（`FX_CAPABILITY`）。默认设置下查询成功也会出现，若请求 422、LT 或 Proxy 则无法生效。H.265 码率另看 `h265`、`result`、`stock` 和 `used`。

## 测试记录

- 宿主机单元测试：设置 `FENESTRA_SDK_DIR` 后运行 `python -B -m unittest discover -s plugins/vidrate/tests -v`（通过，4/4）。覆盖 60 种合法配置组合、整条拒绝损坏配置、两路独立恢复与重试、`FX_STALE`、`RWHQ_ROW_KEEPS_CLASS`、ProRes 策略校验、旧版 Port 降级和 ABI 头文件一致性。使用 SDK 内存应答验证分段读写、提前 EOF、关闭失败、单槽复用、延迟保存与停用。
- 构建校验：`python -B scripts/build_plugin.py vidrate --compile`（通过，portable EL0，`required=0x370000`）。
- 宿主补充验证覆盖单路服务缺失、暂时不可写、恢复应答与回读不符、录制期间失去能力以及先进入准备阶段再收到编码行的情况。
- 真机测试：**待真机验证**。需验证机身按键及遥控录像的准备至收尾窗口。获准验证后，H.265 应在同场景、同规格下核对视频轨数据量、时长、解码和丢帧情况。ProRes 应逐档核对编码器、成片 FourCC（HQ / 422 / LT / Proxy 对应 apch / apcn / apcs / apco）、实际数据量和回放。两路都要复验停用后下一段回到原厂。

## 更新日志

### 未发布

- [fixed] 配置两位全部有效且读完并成功关闭后才恢复。缺文件与读卡失败分开处理，保存失败或服务撤回时保留其他已保存档位。
- [changed] 启动和停用不写配置或日志。录像中更改的档位等收尾后确认再保存。写配置时若打开文件返回忙，最多自动再试一次。
- [changed] 配置与日志依次打开，只保留一个文件槽位，不改变栈和日志容量。
- [fixed] 两个服务独立重试，回读异常后的恢复也须再次查询确认。日志区分目标码率、行副本缩放与能力限制。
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
