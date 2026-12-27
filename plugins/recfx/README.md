# 录音处理（recfx）

录像时在声音编码之前对机内音频进行声道选择、高通低切与带限幅增益处理，并可选集成机身底噪陷波滤波（24 Hz 低切 + 4 固定陷波），适用于尼康 Z6III（C2.01）。不写闪存 / NVM，默认全部关闭。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 必选依赖服务：
  - `service:card.files`（读写配置与日志）
  - `service:camera.audio.record` v1
  - `service:z63.menu` v2
- 可选服务（运行时安全探测，缺失时优雅降级不报错）：
  - `service:camera.audio.capture_filter` v1（原 `noise_filter` 插件能力：24 Hz 低切 + 28.8 / 80.6 / 155.6 / 1648.4 Hz 四级固定陷波，Q2.30 系数内联于 `include/port_audio_capture_filter.h`）
  - 缺少可选滤波服务时，底噪陷波行显示需要新版 Port，声道、低切与增益仍可独立调整。
  - 在提供 `camera.audio.capture_filter` 的扩展 Port 上可正常探测、下发系数、清除并在门禁恢复后自动重发。
- 冲突插件：`noise_filter`（能力已作为可选选项合入本插件）。
- 闪存 / NVM：不写入；仅通过命名服务请求 Port 在编码前处理采样副本，停止 / 卸载后立即恢复原厂音频路径。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_video`）仅放置总开关。已通过 `z63.menu` v3 `INSERT_ROW` 从视频根页 `2/0x10A` 迁至音频输入选择 `2/0x16D` 与音频灵敏度 `2/0x16E`；待配合新 Port 真机回归验收。

- 插件放置：`<启动盘>:\FENESTRA\PLUGINS\recfx.wlm`
- 菜单位置（`z63.menu` v3）：
  - `设定 › 扩展功能 › 视频功能 › 录音处理`：仅 ON/OFF 总开关
  - `视频拍摄菜单 › 音频输入选择 (2/0x16D) › 录音处理` 与 `音频灵敏度 (2/0x16E) › 录音处理`：五行子页入口（已从视频根页 `2/0x10A` 迁出）：
  - **声道**：`不变` / `仅左声道` / `仅右声道` / `左右混合` / `左右交换`
  - **低切**：`关闭` / `80 Hz` / `120 Hz` / `200 Hz`（24 dB/倍频程）
  - **增益**：`关闭` / `+6 dB, 带限幅` / `+12 dB, 带限幅` / `+18 dB, 带限幅`
  - **底噪陷波**：`关闭` / `开启`（需要提供 `camera.audio.capture_filter` 的 Port；旧 Port 显示 `需新版 Port`；门禁未放行显示 `未就绪`；下发被拒显示 `下发失败`）
  - **状态**：显示当前生效状态、占用 / 失败提示或已处理段数
- 音频处理范围：
  - `camera.audio.record` 仅在录制前处理 48 kHz 双声道采样，机内电平表与耳机监听不受影响，效果需回放录制的视频文件确认。
  - 其他格式保持原样并在状态行提示「此格式不处理」或「部分录音未处理」。
  - `camera.audio.capture_filter` 作用于 48 kHz 双声道 32 位容器采集块；系数来源于 ShuGuangP 在 `M6GA-Fenestra` PR 67 中的实测值，不同机身频点可能存在差异。
- 配置文件与日志：
  - `RECFX.CFG`：4 位数字设置（声道、低切、增益、底噪陷波索引），向后兼容旧版 3 位配置（底噪陷波默认 `0` 关闭）。
  - `RECFX.LOG`：记录当前设置、主录音 Port 状态、可选 `capture_filter` 探测/计数状态及最近 8 段录音的格式摘要，不含录音内容。
- 停用与回滚：所有选项设为关闭，或停用 / 卸载插件后自动恢复原厂录音。

## 测试记录

- 宿主机单元测试：`python -B -m unittest discover -s plugins/recfx/tests -v`（覆盖默认关闭、旧 3 位与新 4 位配置兼容、声道 / 低切 / 增益循环、`RECORD_TAKEN` / `RECORD_FAILED` / 旧版 Port 降级提示、`camera.audio.capture_filter` 缺失优雅降级 / 存在下发系数与 `FX_STALE` 重试 / 关闭 `CLEAR` / 门禁未就绪提示与轮询重发、`RECFX.LOG` 记录与 ABI 校验）。
- 构建校验：`python -B scripts/build_plugin.py recfx --compile`（基于 `M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3` 编译验证，字节数见最终提交说明）。
- 真机测试：
  - MOV 录音在历史版本上已做相机端验证。
  - MP4（AAC，16 位 / 32 位输入）及同时录制的 MP4 代理文件已在模拟器中核对，**待新版底座真机复测**。
  - 可选底噪陷波（`camera.audio.capture_filter`）仅完成宿主机测试与编译校验，**待支持该服务的扩展 Port 上真机确认滤波效果、声音格式与性能**。

## 更新日志

### 未发布（仅宿主机验证）

- [fixed] 总开关重新开启后，释放失效的录音和陷波服务令牌，重新绑定并下发当前设置。陷波参数版本过期时只刷新状态。
- 录音状态查询暂时失败后继续轮询。关闭陷波失败时显示错误并重试，按实际启用状态和服务就绪状态显示结果。录音设置被拒时保留原配置。
- 新增宿主测试覆盖状态恢复、关闭陷波遇忙后重试及设置拒绝。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。

### v0.3.0 (2026-12-26)

- 将原 `noise_filter` 的底噪滤波能力（`camera.audio.capture_filter` v1：24 Hz 低切 + 28.8 / 80.6 / 155.6 / 1648.4 Hz 固定陷波）作为**可选服务**合并进 `recfx`，内联协议与 Q2.30 系数到 `include/port_audio_capture_filter.h`。
- 菜单扩展至 5 行，新增「底噪陷波」选项；在 `M6GA-Fenestra` v0.4.0-alpha.3 上服务缺失时优雅降级显示「需新版 Port」，`plugin.json` 保持仅声明必选服务与 `conflicts: ["noise_filter"]`。
- `RECFX.CFG` 扩展为 4 位数字并向后兼容旧版 3 位配置；`RECFX.LOG` 增加可选滤波状态与块计数摘要。

### v0.2.2 (2026-12-26)

- 按 `m6ga.plugin/v1` 规范迁入仓库，补齐维护者、`service:` 依赖前缀、独立 `Makefile`、5 节 `README.md` 与宿主机单元测试。
- 同步 `plugins/grid_unlock` 最新版 `include/common/*`、`src/common/*`。
- 同步 `M6GA-Fenestra` v0.4.0-alpha.3 权威 ABI 头文件 `port_record_sound.h`。
- 声明与 `noise_filter` 冲突。
