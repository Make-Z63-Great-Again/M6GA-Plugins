# gyro_sidecar

Z6III C2.01 陀螺仪 `.gcsv` sidecar 与状态页的纯业务策略切片（阶段 3 迁移；
默认关闭）。插件 ID 为 `gyro_sidecar`，对应原 Port 门控 / WLM 功能名
`gyro_gcsv`、绑定 `camera.motion.gyro` 与菜单 `shooting.display.gyro_gcsv`。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/gyro_sidecar.c` / `gyro_sidecar.h`、
`wlm-src/gyro_gcsv.c` 与 `wlm-src/cfgmenu/gcsv_codec.c` / `.h`。

插件只保留可在主机独立验证的业务规则：

- **视频与路径**：仅接受 `.mov`（大小写不敏感）与原厂录制临时后缀
  `.~OV` / `.~EV` / `.~P4`，路径长度 12..259；从 96 字节路径窗口推导同名
  `.gcsv`（文件名含后缀 < 16、目录/文件名保留原分隔符），再把 `.gcsv`
  换成同目录 `.tmp`。
- **Gyroflow 1.3 文本**：固定头 `GYROFLOW IMU LOG`、`version,1.3`、
  `id,Nikon_Z6III_Fenestra`、`orientation,XYZ`、`gscale,0.001`、由
  `tick_hz` 四舍五入得到的 15 位小数 `tscale` 与列头 `t,gx,gy,gz`；
  每行只输出 `ticks,v0,v1,v2` 三轴（`int16`，含 `-32768`），缓冲区不足
  直接返回失败。
- **采集与时间线**：仅 `armed && app_ready && enabled && movie_state==2`
  接受新样本；录制态 `1/2` 视为 live，`live && !was_live` 为开始，
  `!live && was_live` 为结束；首个入环样本夹取时间原点与 `tick_hz`，后续
  样本按 `sample_ticks - origin` 输出，早于原点的样本跳过；`samples` 为
  开机累计计数，reset 只清 `capturing/start_ticks/tick_hz`。单生产者环
  保留一个空槽，满环丢弃并累加 `dropped`。
- **结果与事务**：每个 clip 开始时行数/四项 IO 结果清零，四槽初值为
  `RESULT_NONE`，`last_result` 只记录首个非零错误、单项槽每次覆写；
  停止前必须同时有路径、可推导 `.tmp`、时间原点、样本和 `tick_hz`；
  `close` 需 flush 与 close 同时成功；仅 rename 成功才累加 `clips_done`。
- **开关与路由**：`APP_READY` 前启用请求为空操作；启用清采集/路径/结果/
  live 状态，停用立即清 hook 并在 `app_ready && recording` 时关闭当前
  clip；路由开启需 `app_ready && enabled`，仅当分支指令是 AArch64 `B`
  且目标落在 veneer 区间、不是原厂继续地址时置 `route_installed` 与
  `hook_armed`；分支解码与区间比较由调用方传入站点、原厂目标和区间，
  插件不含任何固定地址。
- **状态页**：`camera.motion.gyro` 打开回复在能力未满足且无绑定时 5000 ms
  后重试，无绑定成功返回错误码 4，成功时才记录 binding；状态回复需
  `reply_ok && bytes >= 16`，按小端解析 `clips_done/rows/recording/
  last_error` 并设 64 次自动刷新延迟；文本优先显示 `写入错误 <错误码>`，
  否则显示 `录制中/已导出 <clips_done> 段，本段 <rows>`，不可用时显示
  `陀螺仪状态不可用`；动作控件激活提交状态并清延迟，其它事件刷新页面，
  无延迟时下一轮提交状态。

本分支同时接收 C12：`thermal_guard` 的温度阈值/滞回、`write_watermark`
的写速窗口算法、录制等级到热档位/写速上限的映射与安全停录状态机均由本插件
持有。Port 侧 `camera.video.movie_trace` 只观测原厂调用、维护已打开句柄，
并机械执行插件发布的 flush/stop 命令。

Port 侧继续独占：固定固件地址、e-VR msg10 hook 与 6 轴采样读取、
`*_routes.S` / veneer 安装与写码、`APP_READY` 信号、原子状态槽与路径
seqlock、环形存储区与缓冲、卡文件 open/write/close/remove/rename、
诊断快照、菜单/门控持久化与 `gyro_gcsv` catalog 开关。本目录不含任何
裸地址、路由汇编、cave 或直接 I/O，不写卡、Flash 或 NVM。

## 清单与入口

- 插件 ID：`gyro_sidecar`；版本：`0.1.0`；开关 `switch.default=false`，
  关闭时保持原厂路径。
- 依赖服务：`camera.video.movie_trace`（C12 原始观测与 flush/stop 命令）、
  `camera.motion.gyro`（状态/打开绑定与 hook 状态）、
  `card.files`（`.tmp` 打开/写入/关闭/删除/改名）、`z63.menu`（导出页与
  开关行）、`z63.gate`（功能门控与 APP_READY 准入）。Port 门控 catalog id
  仍为 `gyro_gcsv`。
- 入口：`src/module.c` 导出 `fenestra_module_entry`（C12 rounds 已接
  movie_trace 服务；gyro sidecar 接线在 C13 完成）；纯策略位于
  `gyro_sidecar_policy`、`thermal_guard`、`write_watermark` 与
  `movie_trace_policy/runtime`。
- 停用方式：保持开关关闭，或不安装 / 将 `gyro_sidecar.wlm` 重命名为
  `.wlm.disabled`。后续 SDK 接入需 `export_sdk` 暴露上述四个服务绑定与
  页面/门控符号。

## 构建与验证

- 入口构建：`scripts/build_plugin.py gyro_sidecar --compile`，需要
  `FENESTRA_SDK_DIR` 指向导出的 SDK 头目录（含 `fenestra_sdk.h`）；
  无该目录时仅校验 manifest。
- Host 测试：`python -B tests/run_tests.py` 自动查找 `gcc` / `clang`，
  编译并运行 `tests/gyro_sidecar_policy_test.c` + 策略源，随后校验清单、
  默认关闭、无裸地址、无路由汇编、纯策略无原子/Port I/O 记号，以及
  `tools/check_public_export.py` 0 违规。

## 来源与许可

原实现随 M6GA-Fenestra 按 CC BY-NC-SA 4.0 提供，摄影例外见上游
`EXCEPTIONS.md`。

## 验收边界

当前仅通过 host 单元测试、清单校验与脱敏检查；未针对 SDK 编译 WLM、
未跑 QEMU、未上真机，未验证真实 e-VR 采样、录像结束写卡、菜单接线或
持久化。本仓库不写卡、不写 Flash/NVM。
