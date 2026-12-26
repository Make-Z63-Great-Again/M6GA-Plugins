# 自定义快门声 (`shutter`)

在尼康 Z6III 原厂「设定菜单 › 相机声音 › 类型」菜单中直接列出 `FENESTRA/SHUTTER_SOUND/` 下的自定义 WAV 文件（排在原厂 Type A–E 之后），同时支持试听、开关机自动恢复和 3 种播放方式。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机身与固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 依赖服务：
  - `service:card.files`
  - `service:camera.photo.wav_shutter`（v2，含原生类型菜单扩展操作 `NATIVE_SET_LIST` / `NATIVE_POLL` / `PREVIEW`）
  - `service:z63.menu`
- 音频目录：`<启动盘>:\FENESTRA\SHUTTER_SOUND\`（自动适配 CFexpress `A:` 与 SD `B:`）
- WAV 格式：16-bit PCM、8–48 kHz、单声道或立体声、最长 1.5 秒（自动线性重采样为 48 kHz 立体声并加 32 帧淡出）
- 文件名：纯 ASCII，扩展名 `.wav`（不区分大小写），按字母序排列，最多列出 13 个（5 原厂 + 13 自定义 = 18 行）

## 功能与使用

> **菜单边界阻塞提示（`AGENTS.md` §0）**：自定义 `.wav` 选择已接入原厂 **设定菜单 › 相机声音 › 类型** 菜单；但扩展功能子页（`FXH_PLACE_ASSIST`）目前仍保留了「声音」与「播放方式」两项选择行，因 Port 侧 `camera.photo.wav_shutter` v2 尚未提供播放方式的原厂声音菜单槽位，**待 Port 侧补齐后迁移，当前状态为未完全合规 / 阻塞待验收**。

1. 将 `shutter.wlm` 放入 `<启动盘>:\FENESTRA\PLUGINS\`。
2. 新建 `<启动盘>:\FENESTRA\SHUTTER_SOUND\`，放入 `.wav` 文件（仓库默认随附 `plugins/shutter/assets/HAJIMI.WAV`）。
   - 插件启动时自动遍历该目录下的所有 `.wav` 文件（最多 13 个，纯 ASCII 文件名），**无需填写任何配置文件**。
3. 原厂菜单位置（声音选择）：开机后进入原厂 **设定菜单 › 相机声音 › 类型**：
   - 前 5 项仍为原厂 Type A–E，选中即切回机身原厂快门声。
   - 后续条目为卡上的 `.wav` 文件，选中后立即应用并试听，且上级菜单摘要显示当前文件名。
4. 扩展功能菜单（当前含待迁移选择项）：**Fenestra › 拍摄辅助 › 快门声** 可查看状态，并暂存播放方式选择：
   - `间隔后完整播放`（默认，模式 4）
   - `立即完整播放`（模式 3）
   - `仅机身声音长度`（模式 1）
5. 选择自动保存在 `<启动盘>:\FENESTRA\SHUTSND.CFG`，运行日志写入 `SHUTTER.LOG`。
6. 若在未包含原厂菜单扩展的旧版 Port 上运行，插件会自动回退为仅在 Fenestra 菜单中选择。

## 测试记录

- 宿主机单元测试：`make -C plugins/shutter test`（覆盖 48 kHz 立体声直通、16 kHz 单声道上采样、22.05 kHz 立体声重采样、192 B 对齐、尾部淡出、非法格式拒绝、`port_wav_shutter.h` ABI 尺寸校验）。
- 实机测试：**已通过**（2026-12-26，Nikon Z6III C2.01，配合含原生 `0x2f1`/`0x2ef` 扩展的 `P_236BBD.BIN`）。

## 更新日志

- **0.3.0**（2026-12-26）：目录改为 `FENESTRA/SHUTTER_SOUND/`；接入原厂「相机声音 › 类型」菜单（Type A–E + 最多 13 个自定义 WAV）与即时试听；Fenestra 控制面板迁至「拍摄辅助」。
- **0.2.2**：历史社区分支版本（`FENESTRA/SOUNDS/` + 8–48 kHz 重采样）。
