# 动作数据导出（gyro_sidecar）

录像结束后，在视频文件旁生成同名的 Gyroflow 1.3 `.gcsv` 陀螺仪数据文件（默认关闭），适用于尼康 Z6III（C2.01）。不写闪存 / NVM，插件仅包含策略、格式化与状态机，所有采集和文件操作均经命名服务完成。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 最低底座：M6GA-Fenestra Port `v0.5.2-beta.5`（Core ABI 3）。
- 底座与服务要求：
  - 配套 Port 已登记 `camera.motion.gyro` v1。导出仍依赖采集端提供完整片段，实际视频同步效果待真机验证。
  - 若扩展 Port 提供 `CLIP_META`（op 14）或 `CLIP_GET` 附加返回值 `value[1..3]`，插件会动态写入 `gscale_ppb`、`tscale_fs` 并在表头添加 `# fps` / `# sample_rate_hz` / `# scale_flags` 注释行（未校准则标注 `uncalibrated`）；面对不含 op 14 的旧 Port 时自动优雅回退到固定 `gscale,0.001` 原行为。
- 依赖服务：
  - `service:camera.motion.gyro` v1
  - `service:card.files` v1
  - `service:z63.menu` v1/v2
  - `service:z63.gate` v1
- 闪存 / NVM：不直接写入；仅通过 `camera.motion.gyro` 的受限文件原语在视频同目录先写 `.tmp` 再原子改名为 `.gcsv`。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/gyroside.wlm`。独立构建仍生成 `gyro_sidecar.wlm`。
- 菜单位置在「设定 › 扩展功能 › 视频功能 › 动作数据导出」。默认关闭，使用 `gyro_gcsv` 开关。原厂没有同名侧车文件导出控件，仅提供一个启停开关。保留原厂减震和电子减震的原有操作，不向视频拍摄菜单或 i 菜单添加档位。
- 导出流程：
  - Port 按录制段分别缓存文件名、起点时间与样本（最多 8 段）。录像结束后插件逐段拉取，先写同目录 `.tmp`，写入头与三轴数据并关闭，再改名为同名 `.gcsv`。
  - 支持 `.MOV`、`.NEV`、`.MP4`（大小写不敏感）及录制临时后缀 `.~OV` / `.~EV` / `.~P4`。
  - 关机或关闭开关时放弃未写完的片段。仅在全部有效样本写完且文件关闭成功后提交 `.gcsv`。
  - 失败时关闭文件并删除 `.tmp`；遇 `FX_BUSY` 会退避重试，避免丢弃样本。
- 已知问题与限制（**重要**）：
  - **已知 `.gcsv` 表头/数值 scale 误差（见 `docs/z63-known-issues-20261224.md`）**：真机上可以写出完整文件，但陀螺仪数值的比例（scale）随录像帧率变化。本版已接入 `CLIP_META`（op 14）与 `CLIP_GET` `value[1..3]` 动态写入 `gscale` / `tscale` 并诚实标注 `uncalibrated`，但旧 Port 仍回退 `gscale,0.001`；全帧率真机标定尚未完成前，**不能直接用于 Gyroflow 稳定化验收**。
  - Port 样本环形缓冲区上限有限（嵌入式 65,535 条），装满后的样本会被丢弃，文件可能只覆盖录像前半段。若片段上报了丢样，表头会写明 `# dropped_samples` 计数，保留的时间戳仍相对首个有效样本。
  - 采样率按首尾样本间隔计算，与录像帧率分开记录。未配置视频帧率时保留 `# fps,unknown`，不使用采样率代替。使用参考帧率校准时，当前帧率缺失或换算失败都会标记 `uncalibrated`。轴序、比例和视频同步仍待真机标定，不包含加速度计数据。
  - 单条录像产生多个文件（如副卡、代理或分段）时，以首个打开的视频文件命名。

## 测试记录

- 宿主机单元测试：`python -B -m unittest discover -s plugins/gyro_sidecar/tests -v`（覆盖视频路径过滤与 `.gcsv`/`.tmp` 推导、Gyroflow 1.3 表头默认 `0.001` 与动态 `gscale_ppb`/`tscale_fs`/`fps`/`sample_rate_hz`/`scale_flags` 注释及 `uncalibrated`/`calibrated` 标注、三轴行格式含 `-32768`、环形缓冲满环丢弃与时间原点计算、启用/停用/停止计划、分支字解码与路由校验、`open`/`status` 回复解析、`GyroClipWriter` 完整导出含 `CLIP_META` op 14 / 旧 Port 无 op 14 优雅回退 / `CLIP_GET value[1..3]` 回退 / 空 clip 释放 / `FX_BUSY` 重试 / 中途停止清理 / 写失败清理、以及 manifest/README 与 ABI 自包含校验）。
- 测试通道构建通过 `python -B scripts/build_plugin.py gyro_sidecar --channel beta --compile`。
- AArch64 QEMU 专项对照执行旧版和新版 EL0 WLM 以及配套 Port 陀螺仪服务。模拟菜单、卡、时钟、传感器输入和帧率配置，核对 MOV、NEV 和 MP4 三段各 100 条模拟样本、时间戳、三轴、丢样计数、比例标记及停机确认。
- 真机测试：依赖提供 `camera.motion.gyro` 的扩展 Port；历史测试分支已在相机端写出完整 `.gcsv` 文件，但存在上述随帧率变化的 scale 误差问题，**尚未具备可用稳定化验收条件**。

## 更新日志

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
