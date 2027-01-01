# 动作数据导出（gyro_sidecar）

Z6III C2.01 实验版，在停录后保存同名 GRAW2 原始包文件。现阶段用于核对采集频率和丢包，物理轴向、比例及视频同步待实测。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型与固件为 Nikon Z6III C2.01，Core ABI 3，EL0 Portable 模块。
- 配套 Port 需要提供 `camera.motion.gyro` v1 的 `CLIP_META`（14）、`CLIP_TIMING`（17，格式标记 3）、`CLIP_PACKETS`（20）。同时依赖 `card.files`、`z63.menu` 与 `z63.gate`。旧版服务缺少上述能力时跳过该片段并报告错误。

## 功能与使用

进入「设定 → 扩展功能 → 视频功能 → 动作数据导出」，默认关闭。启用后按首个录像文件的名称派生同目录 `.grt`，写满并完成关闭后改名为 `.graw`。停录后等待写卡结束，保留视频原片和同名原始文件。

配套 H21 Port 在原始包完整提交后只导出一份同名 `.gcsv`。Port 根据原厂机身减震状态决定是否应用 C4–C6 实验补偿。用 Gyroflow 打开原片并载入同名运动数据，每包一行，相对时间单位为微秒，仍需逐片同步。临时文件 `.gct` 不作为完成文件。H20 Port 仅提供基础版给此插件，未提供 GCSV 能力的 Port 保留原始包流程。

原始文件以 8 字节 `M6GAGRY2` 开头，接 88 字节 `FxZ63GyroClipMeta` 和 48 字节 `FxZ63GyroClipTiming`。偏移 144 起为 `meta.samples` 个 176 字节原始包。每次 op 20 最多读取四包，逐字节保留。包数仅表示接收记录数。旧版 `tools/gyro_calibrate.py` 仅识别 GRAW1。旧版 scale 误差见 `docs/z63-known-issues-20261224.md`。

使用 `python3 tools/inspect_graw2.py DSC_0001.GRAW` 只读检查包速率、六字段变化率、丢包和有效历史点。视频帧率只作记录。相同数值的独立发布也保留，包速率不代表硬件采样频率。

## 测试记录

宿主机回归使用 `python -B -m unittest discover -s plugins/gyro_sidecar/tests -v`。测试通道编译使用 `python -B scripts/build_plugin.py gyro_sidecar --channel beta --compile`。真机保存频率和连续录像待验证。

## 更新日志

### v0.6.3 (2026-12-31)

- 原始数据和 CSV 分别重试改名，失败时释放服务且保留已写入的有效数据。关闭结果不确定时不重复关闭。配套 H22.17 加快积压处理，正常停录后解绑时可补写有界尾批。

### v0.6.2 (2026-12-31)

- 配套 H22.16 录像时分批写入 GRAW2 和同名 GCSV 的临时文件，停录后回填头、核对行数并先提交原始文件。短片和老服务仍支持停录后导出。
- 收尾遇到忙时保留当前句柄并退避重试。拔卡、关机、卡速不足仍可能造成丢包或临时文件残留。请等待卡灯熄灭。

### v0.6.1 (2026-12-31)

- H21 保留原始 GRAW，按配套 Port 选择的补偿方式写一份同名 GCSV。停止写入或导出失败时保留已提交的原始文件。

### v0.6.0 (2026-12-31)

- H20 在 GRAW 提交成功后按配套 Port 的能力标记导出基础和 C4–C6 补偿 GCSV。分别关闭并改名，补偿导出失败不回滚已保存的原始数据。

### v0.5.1 (2026-12-30)

- H10 将停录检查间隔从 200 ms 调到 66 ms。写入 GRAW 头后，支持批量写入的 Port 在第二个返回值提供 64，此时使用 WRITE_PACKETS（21）一次最多写 64 个原包。旧 Port 仍走每批 4 包的 CLIP_PACKETS（20）。
- 每批核对本次和累计包数。短写、计数不符或中断时不发布残片。仍需留出停录后的写卡时间，立即关机可能没有 GRAW。

### v0.5.0 (2026-12-30)

- [changed] 仅写出 GRAW2，每包 176 字节，逐包保留原厂数据。
- [compat] 需同时更新配套底座。旧版接口拒绝采集时保留错误。

### v0.4.0 (2026-12-29)

- [added] R5 新增独立的 GVR 历史数据文件，保留三路五点原值、有效计数、历史时间、校正输入、二维合并值和电子减震结果块，支持在电脑端核对 GRAW 并分表导出 CSV。
- [compat] 保留 GRAW 和 GCSV 格式。R4 底座继续输出双文件，更早的底座按能力回退到 GCSV。原厂菜单与默认关闭状态保持不变。

### v0.3.0 (2026-12-29)

- [added] 在支持 op 16、17 的底座上一次拉取样本，分别写出四列 GCSV 和六通道 GRAW。保留原始时间计数、录制参数、丢样数和采集事件时间。
- [added] 提供离线工具读取原片时间、分析六通道、按已知转角标定、同步导出和比较画面运动。
- [compat] 对不支持 op 17 的旧底座继续使用三通道读取和 GCSV 导出。开关默认关闭，原厂减震菜单不变。

### v0.2.2 (2026-12-29)

- [fixed] 配套 Port 和插件同时识别 MP4 正式文件名。文件头记录片段丢样数，缺少录制帧率时不将参考帧率推算标为已校准。
- [fixed] 停机时释放采集与文件服务，关闭菜单和开关绑定后发送 FX_LIFE_FINISH，忙时重试。配套 Core 对扩展返回 FX_STATE 时，改由停机队列读空确认完成。

- [fixed] 开关查询成功且文件服务确认可用后才绑定采集。配套 Port 检查 APP_READY、总开关和两条已有路由，撤销授权时关停。支持与 Port 一致的 `.NEV` 片段名。
- [fixed] 校验首样本起点及跨批次时间戳。取消或丢失写入确认时放弃未完成片段，不再预删同名临时文件。只在有效行全部写入并关闭成功后提交 `.gcsv`。这取代了旧版中途停止时保留短文件的规则。
- [compat] 新增宿主 SDK 交换测试，覆盖服务拒绝、重启、停止时回复丢失和关闭重试。采样轴向、比例及视频同步仍待真机标定。

### v0.2.1 (2026-12-26)

- 校验输出路径、采样数量和长度，提前结束或关闭失败时不提交文件，不预删已有成品。
- 对齐 `port_gyro.h` 新增的 `FX_Z63_GYRO_CLIP_META`（op 14）、`FX_Z63_GYRO_RATE_CONFIG`（op 15）、`FxZ63GyroClipMeta`（88 B）、`FxZ63GyroRateConfig`（24 B）与 `CLIP_GET` `value[1..3]`。
- 新增 `gyro_sidecar_format_header_ex()` / `gyro_sidecar_plan_stop_ex()`，支持动态 `gscale_ppb`（默认回退 `1000000` 即 `0.001`）与 `tscale_fs`（从 `tick_hz` 精确推导），并写出 `# fps` / `# sample_rate_hz` / `# scale_flags` 注释行（未校准则诚实标注 `uncalibrated`）。
- `GyroClipWriter` 在 `CLIP_GET` 后查询 `CLIP_META`；旧 Port 拒绝 op 14 时自动优雅回退到 `CLIP_GET value[1..3]` 或 `0.001` 原行为。

### v0.2.0 (2026-12-26)

- 从 `origin/dev-all-features-20261224:plugins/gyro_sidecar/` 迁入并适配 `m6ga.plugin/v1` 规范：去掉 `../../include` 相对路径逃逸，补齐 `maintainers: ["@Ran-ying"]` 与 `service:` 依赖前缀。
- 内联自包含 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `origin/dev-all-features-20261224` `camera.motion.gyro` v1 真实 ABI，不含固件地址）与 `include/m6ga_menu2_toggle.h`。
- 补齐独立 `Makefile`、5 节中文 `README.md`（如实记录 `camera.motion.gyro` Port 依赖与 `z63-known-issues-20261224.md` 中的 scale 误差问题）及宿主机单元测试 `tests/test_gyro_sidecar_host.py`。
