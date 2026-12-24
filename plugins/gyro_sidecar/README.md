# gyro_sidecar

录像结束后，在视频旁边写一个同名的 Gyroflow `.gcsv` 文件（默认关闭）。插件 ID
为 `gyro_sidecar`，对应 Port 功能名 `gyro_gcsv`、绑定 `camera.motion.gyro`，
菜单行为 `gyroside.gate`。

## 写文件的过程

- 每条录像的名字、起点时间和样本由 Port 分开保存，最多 8 条。插件逐条取出：
  先写 `.tmp`，写完关闭，再改名为 `.gcsv`。上一条还在写的时候可以开始下一条。
- 录像进行中不写本条的数据，只在录像结束后写。上一条没写完时又开始录，写入会
  和新的录像同时进行。
- 请求失败时先关闭文件，再删掉 `.tmp`，然后继续下一条。Port 一时忙则稍后重试，
  不丢数据。
- 写到一半时关机或关掉开关：已写入的行保留，成为较短的 `.gcsv`；一行都没有则
  删除。没写的部分不保留。
- 需要 Port 提供 `FX_Z63_GYRO_CLIP_GET/SAMPLES/RELEASE`。旧 Port 会拒绝这些请求，
  插件不写文件。

## 状态记录

`FENESTRA/GYROSTAT.TXT` 记下这次开机以来看到和做了什么，用来查“为什么没有
`.gcsv`”。插件运行后写一次，每次录像处理完再写一次，录像进行中不写。需要 Port
提供 `FX_Z63_GYRO_TRACE`，旧 Port 没有这个文件，其他功能不变。写卡连续失败三次后
不再尝试。

- `port`：功能是否打开、采样点是否接上、当前录像状态。
- `sensor`：采样点在各个录像状态下执行的次数，`kept` 是留下的样本数。
- `clip`：最近 4 条录像的样本数、行数、时间跨度、平均每秒行数（`per_s`）、各步写卡
  结果和视频文件名。
- `open`：最近 7 次相机新建或打开的文件，`named=1` 表示当作录像文件；`state` 是相机
  自己的状态字，用机身按键录像时一直是 0；`open_ms` 是文件开了多久，`-` 表示还没关或
  不知道。
- `state`：最近 12 次录像状态变化（0 空闲，1 开始，2 录像，3 停止）。Port 以录像文件的
  新建和关闭为准。文件开了不到 1 秒就关时，再等 5 秒看同名文件会不会重新打开。

## 已知限制

- Port 的样本缓冲最多 65535 个。装满后的样本不记录，文件只有前面一段，时间仍然
  正确。
- 采样率、单位比例（`gscale,0.001`）和轴向没有在真机上量过，没有加速度数据。
- 从新建视频文件时开始记，比第一帧画面早多少没有量过，对齐时以 Gyroflow 的自动同步为准。
- 相机用别的方式新建视频文件时（例如机内剪辑、卡间复制），也可能多出一个 `.gcsv`。
- 一条录像有多个文件（副卡、代理、分段）时，用第一个打开的视频文件命名。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/gyro_sidecar.c` / `gyro_sidecar.h`、
`wlm-src/gyro_gcsv.c` 与 `wlm-src/cfgmenu/gcsv_codec.c` / `.h`。

插件只保留可在主机独立验证的业务规则：

- **视频与路径**：仅接受 `.mov`、`.nev`（大小写不敏感）与原厂录制临时后缀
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

Port 侧继续独占：固定固件地址、e-VR msg10 hook 与 6 轴采样读取、
`*_routes.S` / veneer 安装与写码、`APP_READY` 信号、原子状态槽与路径
seqlock、环形存储区与缓冲、每条录像的名字和起点、卡文件 open/write/close/remove/rename、
诊断快照、菜单/门控持久化与 `gyro_gcsv` catalog 开关。本目录不含任何
裸地址、路由汇编、cave 或直接 I/O，不写卡、Flash 或 NVM。

## 清单与入口

- 插件 ID：`gyro_sidecar`；版本：`0.3.1`；开关 `switch.default=false`，
  关闭时保持原厂路径。
- 依赖服务：`camera.motion.gyro`（状态/打开绑定与 hook 状态）、
  `card.files`（`.tmp` 打开/写入/关闭/删除/改名）、`z63.menu`（导出页与
  开关行）、`z63.gate`（功能门控与 APP_READY 准入）。Port 门控 catalog id
  仍为 `gyro_gcsv`。
- 入口：`src/module.c` 导出 `fenestra_module_entry`，负责开关、菜单和停止；
  `src/gyro_clip_writer.c` 负责写文件，`src/gyro_status_record.c` 写状态记录；纯策略在 `src/gyro_sidecar_policy.c`，
  不依赖 SDK 头、无全局状态、无动态内存。
- 停用方式：保持开关关闭，或不安装 / 将 `gyro_sidecar.wlm` 重命名为
  `.wlm.disabled`。

- 下一段录像的文件开着时，相机有时找不到刚写好的 `.tmp`，改名会失败。文件会先留着，
  之后每秒再试，停用或关机前也再试一次（最多同时等 4 个）。

## 构建与验证

- 入口构建：`scripts/build_plugin.py gyro_sidecar --compile`，需要
  `FENESTRA_SDK_DIR` 指向导出的 SDK 头目录（含 `fenestra_sdk.h`）；
  无该目录时仅校验 manifest。
- Host 测试：`python -B tests/run_tests.py` 自动查找 `gcc` / `clang`，
  编译并运行 `tests/gyro_sidecar_policy_test.c` + 策略源，随后校验清单、
  默认关闭、无裸地址、无路由汇编、纯策略无原子/Port I/O 记号，以及
  `tools/check_public_export.py` 0 违规。

## 来源与许可

许可证见仓库根目录的 `LICENSE`（PolyForm Noncommercial 1.0.0）和 `EXCEPTIONS.md`。

## 验收边界

已通过 host 测试（含连续录像、写卡失败、Port 忙、写入中途停止和关开关）与脱敏检查。
模拟器没有陀螺仪和录像流水线，真实采样、录像结束写卡和 Gyroflow 里的效果都还没有
在真机上确认。真机两次录像都没有得到 `.gcsv`（0.2.0），0.3.0 和 0.3.1 的修改还没有上过真机。
本插件只在卡上写 `.tmp`、`.gcsv` 和 `GYROSTAT.TXT`，不写 Flash/NVM。
