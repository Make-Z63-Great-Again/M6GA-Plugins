# 自定义快门声 (`shutter`)

在尼康 Z6III 原厂「设定菜单 › 相机声音 › 类型」菜单中直接列出 `FENESTRA/SHUTTER_SOUND/` 下的自定义 WAV 文件（排在原厂 Type A–E 之后），同时支持试听、开关机自动恢复和 3 种播放方式。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 机身与固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 依赖服务：
  - `service:card.files`
  - `service:camera.photo.wav_shutter`（v2，含原生类型菜单扩展操作 `NATIVE_SET_LIST` / `NATIVE_POLL` / `PREVIEW`）
  - `service:z63.menu`
- 音频目录：`<启动盘>:\FENESTRA\SHUTTER_SOUND\`（自动适配 CFexpress `A:` 与 SD `B:`）
- WAV 格式：16-bit PCM、8–48 kHz、单声道或立体声、最长 1.5 秒（自动线性重采样为 48 kHz 立体声并加 32 帧淡出）
- 文件名：纯 ASCII，扩展名 `.wav`（不区分大小写），按字母序排列，最多列出 13 个（5 原厂 + 13 自定义 = 18 行）

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：自定义 WAV 选择已在原厂「设定菜单 › 相机声音 › 类型」（`0x2f1`/`0x2ef`）；播放方式与状态面板已迁至 `FXH_PLACE_NATIVE_SOUND_ROW`（原厂相机声音菜单 `0x2ef`）；待配合新 Port 真机回归验收。

1. 将 `shutter.wlm` 放入 `<启动盘>:\FENESTRA\PLUGINS\`。
2. 新建 `<启动盘>:\FENESTRA\SHUTTER_SOUND\`，放入 `.wav` 文件（仓库默认随附 `plugins/shutter/assets/HAJIMI.WAV`）。
   - 插件启动时自动遍历该目录下的所有 `.wav` 文件（最多 13 个，纯 ASCII 文件名），**无需填写任何配置文件**。
3. 开机后进入原厂 **设定菜单 › 相机声音 › 类型**：
   - 前 5 项仍为原厂 Type A–E，选中即切回机身原厂快门声。
   - 后续条目为卡上的 `.wav` 文件，选中后立即应用并试听，且上级菜单摘要显示当前文件名。
4. 返回原厂 **设定菜单 › 相机声音**，在 **快门声** 页（`FXH_PLACE_NATIVE_SOUND_ROW`）切换播放方式或查看状态：
   - `间隔后完整播放`（默认，模式 4）
   - `立即完整播放`（模式 3）
   - `仅机身声音长度`（模式 1）
5. 选择自动保存在 `<启动盘>:\FENESTRA\SHUTSND.CFG`，运行日志写入 `SHUTTER.LOG`。
6. 原厂声音槽位需底座支持。扩展功能菜单仅用于启停插件。

## 测试记录

- 单槽优化分支已通过宿主机截断后重开、72,000 / 72,001 帧边界及独立 WLM 编译。BSS 从 325,344 降至 318,168 字节。调整后待真机复验。
- 宿主机单元测试：`make -C plugins/shutter test`（覆盖 48 kHz 立体声直通、16 kHz 单声道上采样、22.05 kHz 立体声重采样、192 B 对齐、尾部淡出、非法格式拒绝、`port_wav_shutter.h` ABI 尺寸校验）。
- 实机测试：**已通过**（2026-12-26，Nikon Z6III C2.01，配合含原生 `0x2f1`/`0x2ef` 扩展的 `P_236BBD.BIN`）。

## 更新日志

### 未发布（仅宿主机验证）

- 原厂类型列表与快门声页面都在快门声应用成功后才保存选择。WAV 解码或发布失败时请求恢复机身声音，保留错误提示及上次配置。目录重扫失败时保留原列表。
- 选择机身声音时也保留播放方式。新增宿主测试覆盖两个入口的失败回退、试听和配置保存。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。
- WAV、配置和日志依次打开并关闭，共用一个文件句柄槽。保留 13 个自定义条目和 288,000 字节 PCM 容量。

### v0.3.0 (2026-12-26)

- 目录改为 `FENESTRA/SHUTTER_SOUND/`；接入原厂「相机声音 › 类型」菜单（Type A–E + 最多 13 个自定义 WAV）与即时试听；Fenestra 控制面板迁至「拍摄辅助」。
- 历史社区分支版本 `0.2.2`：`FENESTRA/SOUNDS/` + 8–48 kHz 重采样。
