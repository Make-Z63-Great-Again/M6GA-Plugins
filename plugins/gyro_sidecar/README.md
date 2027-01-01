# 动作数据与防抖观察（gyro_sidecar）

适用于尼康 Z6III（C2.01），默认关闭。录像结束后生成同名的四列 Gyroflow 1.3 `.gcsv`。配套 R4 及更新底座还会生成六通道原始记录 `.graw`。R5 增加同名 `.gvr`，保存原厂三路历史采样、校正输入、二维合并值和两条电子减震路径的结果。R1 在这些原始记录旁增加一个只读 IBIS 观察器：连续 8 个输入窗口、连续 3 次确认后才给出偏置候选；候选只写入 GCSV 注释和离线 JSON/CSV，不直接改相机控制器。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 最低底座：M6GA-Fenestra Port `v0.5.2-beta.5`（Core ABI 3）。双文件功能要求提供 `CLIP_RAW_SAMPLES`（op 16）、`CLIP_TIMING`（op 17）及双文件句柄的 R4 底座。R5 由 op 17 声明可用版本，`CLIP_MOTION`（op 18）读取历史记录，`CLIP_RESULTS`（op 19）读取版本 2 的原厂结果。Port 的 `IBIS_OBSERVER`（op 22）是可选的只读状态发布/查询能力，旧 Port 会自动跳过。
- 底座与服务要求：
  - 配套 Port 已登记 `camera.motion.gyro` v1。导出仍依赖采集端提供完整片段，实际视频同步效果待真机验证。
  - 若扩展 Port 提供 `CLIP_META`（op 14）或 `CLIP_GET` 附加返回值 `value[1..3]`，插件会动态写入 `gscale_ppb`、`tscale_fs` 并在表头添加 `# fps` / `# sample_rate_hz` / `# scale_flags` 注释行（未校准则标注 `uncalibrated`）；面对不含 op 14 的旧 Port 时自动优雅回退到固定 `gscale,0.001` 原行为。
- 依赖服务：
  - `service:camera.motion.gyro` v1
  - `service:card.files` v1
  - `service:z63.menu` v1/v2
  - `service:z63.gate` v1
- 闪存 / NVM：不直接写入；仅通过 `camera.motion.gyro` 的受限文件原语操作视频同目录的同名侧车文件。

### IBIS-R1 防抖观察器

实现基于 `Z-Firmware-Analysis` 的 `research/ibis-r7-r8-20270102`、提交 `1136c4a`。Port 公开的 `camera.motion.gyro v1` 只能保证六通道 EVR 观察值、历史结果和时间边界；它没有同步的 p0/p1 反馈服务，也没有公开的 IBIS 电机写入接口。因此这一版把研究算法落在可回退的数据层：

- 只把 `v[0..2]` 作为机身输入候选，保留 `v[3..5]` 原样，不把任何字段命名成角速度单位、Hall 单位、像素或执行器行程。
- 使用 8 点窗口、3 次连续确认、内部计数绝对值 256、窗口跨度 16 的 fail-closed 静止候选。时间戳非单调、丢样或窗口不安静时输出 `hold/reject`，偏置清零。
- 不改变 Nikon 的 PI、积分器、Hall 映射、限速、软启动或端止；GRAW/GVR 原始值仍是权威输入。
- `python3 -B tools/ibis_optimize.py DSC_0001.graw --json DSC_0001.ibis.json --csv DSC_0001.ibis.csv` 生成新文件。输出中的 `corrected_candidate` 只是审阅用的减偏置轨迹，不能直接回灌相机。
- R8 的 `position_p0_p1` 反馈门已经在 C policy 中保留独立接口，但当前公开 gyro service 没有同步反馈输入，所以默认标记 `feedback,unavailable`。新 Port 的 `IBIS_OBSERVER`（op 22）只保存插件提交的 `hold/ready/reject`、样本计数和内部偏置候选，Port 强制标记 `read_only` 与 `feedback_unavailable`，不会把候选写入 Nikon 的 PI、Hall、执行器、限速、软启动或端止路径；停机、解绑、片段释放时清空。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/gyroside.wlm`。独立构建仍生成 `gyro_sidecar.wlm`。
- 菜单位置在「设定 › 扩展功能 › 视频功能 › 动作数据导出」。默认关闭，使用 `gyro_gcsv` 开关。原厂没有同名侧车文件导出控件，仅提供一个启停开关。保留原厂减震和电子减震的原有操作，不向视频拍摄菜单或 i 菜单添加档位。
- 导出流程：
  - R5 先将历史记录和原厂函数返回值写入 `.gvt`，每次最多 7 条历史或 4 条结果。两个队列都读到末尾并核对总数，关闭成功后改名为 `.gvr`。再按 R4 流程导出另外两份文件。写出失败后，底座已释放临时文件所有权时仍会尝试保存 GRAW 和 GCSV，并保留首个错误。介质删除失败可能留下 `.gvt`。
  - Port 按录制段分别缓存文件名、起点时间与样本（最多 8 段）。录像结束后插件逐段读取同一条样本队列。R4 按批次取最多 31 条原始样本（744 字节），六通道写入 `.grt`，前三通道及相对计数写入 `.tmp`。旧底座仅输出 GCSV。
  - 支持 `.MOV`、`.NEV`、`.MP4`（大小写不敏感）及录制临时后缀 `.~OV` / `.~EV` / `.~P4`。
  - 全部有效样本写完且两个文件都成功关闭后，先将 `.grt` 改名为 `.graw`，再将 `.tmp` 改名为 `.gcsv`。两次改名彼此独立。第二次失败时保留已完成的 GRAW，片段不计入成功数。
  - 关机、关闭开关或写入失败时放弃未写完的片段，仅清理本次已打开的临时文件。平时遇 `FX_BUSY` 退避重试，停机时若服务正忙则由底座在释放绑定时清理。
- 已知问题与限制（**重要**）：
  - **已知 `.gcsv` 表头/数值 scale 误差（见 `docs/z63-known-issues-20261224.md`）**：真机上可以写出完整文件，但陀螺仪数值的比例（scale）随录像帧率变化。本版已接入 `CLIP_META`（op 14）与 `CLIP_GET` `value[1..3]` 动态写入 `gscale` / `tscale` 并诚实标注 `uncalibrated`，但旧 Port 仍回退 `gscale,0.001`；全帧率真机标定尚未完成前，**不能直接用于 Gyroflow 稳定化验收**。
  - Port 样本环形缓冲区上限有限（嵌入式 65,535 条），装满后的样本会被丢弃，文件可能只覆盖录像前半段。若片段上报了丢样，表头会写明 `# dropped_samples` 计数，保留的时间戳仍相对首个有效样本。
  - 采样率按首尾样本间隔计算，与录像帧率分开记录。未配置视频帧率时保留 `# fps,unknown`，不使用采样率代替。使用参考帧率校准时，当前帧率缺失或换算失败都会标记 `uncalibrated`。轴序、比例和视频同步仍待真机标定，没有已确认的加速度计数据。
  - 单条录像产生多个文件（如副卡、代理或分段）时，以首个打开的视频文件命名。

### 六通道原始数据格式

同名 `.graw` 文件使用小端序，临时文件为 `.grt`。头部依次为 8 个 ASCII 字节 `M6GAGRY1`、88 字节 `FxZ63GyroClipMeta`（`<3Q16I`）和 48 字节 `FxZ63GyroClipTiming`（`<4Q4I`）。偏移 144 起为 `samples` 条 24 字节 `FxZ63GyroRawWire`（`<Q6hI`），依次为绝对计数器、EVR 解码后的六个原始通道、保留零。字段排列以 `include/fenestra_z63_sdk.h` 为准。当 `fps_source` 为 3 时，帧率来自录像设置，实拍时间仍须用原片核对。时间观测是文件创建、首末有效样本和停录事件，标志位 1、2、4 分别表示创建、首末样本、停录有效。它们都不代表视频帧 PTS。六个通道均未确认物理单位或轴向，不能据此单独判定机身、镜头或电子减震的补偿量。

### R5 历史记录和防抖计算结果

完整功能使用 Port `v0.5.2-beta.8` 和插件 `0.4.0`。同名 `.gvr` 为小端序。前 144 字节除魔数 `M6GAVR02` 外与 GRAW 一致。接下来 8 个无符号 32 位整数依次为版本 2、历史行宽 96、历史行数、历史丢行数、结果版本 1、结果行宽 176、结果行数、结果丢行数。旧格式 `M6GAVR01` 只有前四个整数，版本号为 1。

- 从偏移 176 起为历史记录，格式为 `<3Q2I6h15h2h2B4I`。按片号、从零开始的 `index`、计数器和六路原值核对 GRAW。一次观察最多保留 7 批，含补读。同一批重复出现时仅保留一次带时间的历史数据。
- 每批保留五组三路值，按时间从早到晚排列。历史标志有效且 `count` 为 1 到 5 时取最后 `count` 组。前一批时间已知时还要核对时间差。时间回拨、发布未完成和内容不符时标记缺口，保留可确认的快照。标志、辅助量权重和六组比例码见 [电脑工具说明](tools/VIDEO.txt)。
- 接下来为独立的计算结果记录，格式为 `<QI2BH6h16s132s`。类型 1 保留原厂二维合并值及可用输入，类型 2 和 3 分别保留两处电子减震调用的 132 字节结果。检查 `observed` 时按当时已采样的总数解读。计算可能异步返回，不能直接将它当作视频帧号。
- 启用后，六路、历史和计算结果三个缓存分别占 1.5、6、2.75 MiB，最多保留 65,535、65,535、16,383 条。可用内存不足时依次保留六路、历史、结果。各自统计损失。没有采到某个函数的返回值也不能据此判断减震开关。

在插件目录运行 `python3 -B tools/gyro_motion.py DSC_0001.gvr --graw DSC_0001.graw --csv history.csv --results-csv results.csv`。工具会核对配对、有效点、结果时序与合并运算。两张表分别保留推算和实际函数返回。机身和镜头的执行机构行程、物理轴向、比例、曝光相位与最终画面裁切轨迹仍待确认。

### R6 新包时钟与独立标定

旧文件的 `sample_rate_hz` 计的是观察行。新版加注 `rate_basis,observation_rows`。成功写入 GVR 后，头部另列新包数、重复包数、可用历史点数、未分类数和 `matched_packet_hz`。遇断链、溢出或新包不足时，匹配率为 `unknown`。原始丢样和结果丢失需另看 GRAW、GVR。新包率只表示观察到的发布节奏。不可按奇偶行或相同数值筛包。

用 Python 3.10+ 在本目录运行。新包仅取无缺口且有效的 PRIMARY、MATCH 记录。检查命令创建新目录，保留前三路包的绝对微秒 stamp 和观察 ticks，另存后三路历史有效尾槽。历史槽的 8 ms 是名义间距。无逐点独立时钟，不把它们写成角速度。

```sh
python3 -B tools/gyro_packets.py inspect A.GVR A.GRAW --out report-A
python3 -B tools/gyro_packets.py fit A.GVR A.GRAW a-turns.json trial.json --setup body1-build1-24mm-vroff
python3 -B tools/gyro_packets.py check B.GVR B.GRAW b-turns.json trial.json verified.json --setup body1-build1-24mm-vroff
python3 -B tools/gyro_video.py timeline C.MOV video.json --raw C.GRAW
python3 -B tools/gyro_packets.py export C.GVR C.GRAW verified.json anchors.json video.json C-aligned.gcsv --setup body1-build1-24mm-vroff
```

A 和 B 各录一条独立的定角标定片，关掉可控防抖。用同步转台或参考 IMU，静止后依次绕右手系 X、Y、Z 正反转，每个窗口留静止余量。以下仅示范格式，秒数相对各自首个有效匹配包，角度须用实测值替换。

```json
{"still":[0,1],"fit":[["X",2,4,90],["Y",5,7,90],["Z",8,10,90]],"check":[["X",11,13,-90],["Y",14,16,-90],["Z",17,19,-90]]}
```

仅在前三路里选轴。先测零偏和噪声，按相邻包真实时差积分，估计符号和比例。B 沿用 A 的全部参数，对两个方向和串扰逐项检查，误差上限为参考转角的 5%。静止偏差和噪声各限 1°/s。不同机身、版本、光学配置和防抖状态用不同 setup，录制模式和帧率自动分开核对。工具不能识别虚报的参考角度和 setup。

C 的同步文件至少提供三个独立事件，形如 `[[1234567,0.1],[2234567,1.1],[3234567,2.1]]`。每对为新包绝对 stamp_us 与视频相对首帧 PTS 秒。以片头、中段、片尾同步信号为准，不能填 24 MHz ticks。拟合漂移上限 5000 ppm，残差上限 2 ms。缺覆盖、丢样、缺口、饱和、未通过独立验证均拒绝导出。输出保留真实包间隔，零时刻只在覆盖区间内插值。原始文件不覆盖。旧流程使用另一时钟，不能互换配置和同步点。

### 离线标定与视频同步

[完整步骤、自动同步与减震对照](tools/VIDEO.txt) 包含采集条件、命令、失败处理和数据边界。

在插件目录运行以下命令。需要 Python 3.10 或更高版本，读取视频还需要 FFmpeg。标定片和待处理视频分别生成时间报告，使用同一机身、录像模式和帧率。

```sh
python3 -B tools/gyro_calibrate.py inspect DSC_0001.graw --csv channels.csv
python3 -B tools/gyro_video.py timeline DSC_0001.MOV turns-video.json --raw DSC_0001.graw
python3 -B tools/gyro_calibrate.py fit DSC_0001.graw turns.json profile.json --video turns-video.json
python3 -B tools/gyro_video.py timeline DSC_0002.MOV video.json --raw DSC_0002.graw
python3 -B tools/gyro_calibrate.py export DSC_0002.graw profile.json anchors.json aligned.gcsv --video video.json
```

用静止段和三个方向的已知转角建立 `turns.json`，每个方向另留反向转动做独立验证。`anchors.json` 由同一事件的计数器读数与视频相对首帧的时间配对。格式及采集条件见 [标定工具](tools/gyro_calibrate.py) 的帮助。只有实测转角、轴向和同步点都可信时，输出才可用于对应机身和模式。需要对照防抖开关时，可用 [视频工具](tools/gyro_video.py) 的 `compare` 比较角运动与画面运动，差值为估计量。

## 测试记录

- 0.5.1（IBIS-R1）：新增纯整数 observer policy、8 点/3 次确认、非单调时间戳和掉样 fail-closed 回退、GCSV 只读观察注释，以及离线 `ibis_optimize.py`。宿主测试覆盖安静偏置、HOLD 清零、运动拒绝、时间戳拒绝和掉样拒绝；未做真机写入、未改变 Nikon 控制链。

- 0.4.1 通过 30 项工具测试与 4 项宿主测试。真实侧车回放中 2,037 行对应 1,020 个匹配包、1,017 条重复和 2,038 个历史点。源记录有丢失，仅限诊断。R12.18 的 QEMU 客体内单独替换测试模块，验证加载与模拟连续录制。未验收硬件采样、独立物理标定、机身写卡和成片。

- 宿主机单元测试：`python -B -m unittest discover -s plugins/gyro_sidecar/tests -v`（覆盖视频路径过滤与 `.gcsv`/`.tmp` 推导、Gyroflow 1.3 表头默认 `0.001` 与动态 `gscale_ppb`/`tscale_fs`/`fps`/`sample_rate_hz`/`scale_flags` 注释及 `uncalibrated`/`calibrated` 标注、三轴行格式含 `-32768`、环形缓冲满环丢弃与时间原点计算、启用/停用/停止计划、分支字解码与路由校验、`open`/`status` 回复解析、`GyroClipWriter` 完整导出含 `CLIP_META` op 14 / 旧 Port 无 op 14 优雅回退 / `CLIP_GET value[1..3]` 回退 / 空 clip 释放 / `FX_BUSY` 重试 / 中途停止清理 / 写失败清理、以及 manifest/README 与 ABI 自包含校验）。
- R5 离线 QEMU 使用 C2.01 原厂计算函数与合成输入，实测 11 条 EVR 观察、13 批历史、65 组三路值、13 对合并值和 26 个电子减震结果块。配套 EL0 插件完成模拟写出并经电脑端核对。另有 MOV、NEV、MP4 三组模拟录像用例。未连接相机。
- R5 宿主测试覆盖独立历史队列的多批次回读、零行溢出、三文件顺序、索引越界、计数不足、打开回复丢失、停写清理，以及各阶段文件操作失败后的 GRAW 和 GCSV 回退。
- R4 宿主测试覆盖两种旧版回退、双文件导出、原始值及极值、错误保留位、第二个打开回复丢失、双句柄停止、停机服务忙和写入、关闭、两次改名分别失败。工具测试可运行 `python3 -B -m unittest discover -s tools -v`。
- 历史测试通道构建通过 `python -B scripts/build_plugin.py gyro_sidecar --channel beta --compile`。
- R3 AArch64 QEMU 专项对照执行旧版和新版 EL0 WLM 以及配套 Port 陀螺仪服务。模拟菜单、卡、时钟、传感器输入和帧率配置，核对 MOV、NEV 和 MP4 三段各 100 条模拟样本、时间戳、三轴、丢样计数、比例标记及停机确认。
- 真机测试：依赖提供 `camera.motion.gyro` 的扩展 Port；历史测试分支已在相机端写出完整 `.gcsv` 文件，但存在上述随帧率变化的 scale 误差问题，**尚未具备可用稳定化验收条件**。

## 更新日志

### v0.5.1 (2027-01-01)

- [added] 与 Z6III C2.01 Port 对齐 `camera.motion.gyro` v1 op 22：在完成片段读取后可发布/查询只读 IBIS 观察候选，旧 Port 继续兼容。
- [compat] Port 端强制保留 `feedback_unavailable` 与 `read_only` 标志，候选不进入 Nikon 机械防抖控制链；掉样、无效状态和非完整窗口保持 fail-closed。

### v0.5.0 (2027-01-01)

- [added] 基于 IBIS-R8 研究增加只读防抖观察器：从六通道 EVR 记录中生成偏置与静止候选，非单调时间戳、掉样和不安静窗口 fail-closed。
- [added] GCSV 增加 `ibis_observer`、内部偏置、反馈可用性和回退原因注释；新增 `tools/ibis_optimize.py` 生成不覆盖原始文件的审阅报告。
- [compat] 保留原有 GCSV、GRAW、GVR 格式与默认关闭行为；不写 Flash/NOR/NAND/NVM，不调整 Nikon PI、积分或执行器保护链。

### v0.4.1 (2026-12-30)

- [added] 区分观察行、新包和历史点，使用匹配包微秒时钟做三轴定角标定、独立复核与视频同步。
- [fixed] 比例缺失时清除已校准标志。菜单提示增稳前需标定，保留原始数据和二进制格式。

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
