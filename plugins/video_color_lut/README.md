# 视频色彩 LUT（video_color_lut）

Nikon Z6III C2.01 的视频 Log 曲线（N-Log / S-Log3 / Log3G10）、`.cube` 3D LUT 预览/录制与 tone×file 互锁便携 WLM 插件；默认关闭（`switch.default=false`）。不碰固件地址、cave、MMU、NOR 或直接卡 I/O。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.video.color` v2、`service:camera.video.tone` v1、`service:camera.video.photo_log` v1、`service:camera.video.log_display` v2、`service:camera.card.config` v1、`service:z63.file` v1、`service:z63.menu`、`service:z63.gate` v1
- 自定义 LUT 文件列表需要 Alpha 5 的只读目录枚举，旧底座可能无法列出文件。
- 冲突插件：无
- 闪存 / NVM：不写入；配置为 `A:\FENESTRA\LUT.CFG`（FXLUT3 248 B，兼容迁移 FXLUT1/FXLUT2）

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/videocol.wlm`。独立构建仍生成 `video_color_lut.wlm`。
- 把 17、33 或 65 点 `.cube` 放到 `FENESTRA/LUTS/` 下对应的 `NLOG`、`SLOG3` 或 `LOG3G10` 目录。17³、33³ 保留原网格，65³ 等距采样到 33³。
- 每种 Log 分别缓存曲线和预览参数。更换同名文件后需重新选择文件或重启才能重新读取。首次加载大文件时仍需等待读卡和解析。
- 打开原厂 View Assist 后，未选外部 LUT 或关闭外部 LUT 时，S-Log3 和 Log3G10 各用自己的内置还原表。当前接口只接收一套显示参数，后屏与取景器共用旧版后屏校准。独立取景图标仍依赖底座支持。
- 测试外部 LUT 时先选“仅预览”。“创意”先解码再应用效果，“直通”直接输入 Log 码值。新配置中 Log3G10 默认直通，已有设置保留。预览用曲线和矩阵近似，录制只应用中性轴曲线，无法完整记录三维颜色变化。
- 菜单位置（`z63.menu` v3 原生绑定 + v2 兼容行）：
  - `设定 › 扩展功能 › 视频 › 视频色彩 LUT`：仅 ON/OFF 总开关（`videocol.gate`）
  - `视频拍摄菜单 › 色调模式 (2:0x0117)`：通过 `MUTEX_OPTION` 与原厂 `N-Log` 并列显示 `S-Log3` / `Log3G10`（受总开关门控并实时同步选中态；当前 `video_color_svc.c` 仅对 H.265 10-bit 启用自定义曲线，ProRes 保持原厂 SDR/N-Log）
  - `视频拍摄菜单 › 色调模式 › N-Log / S-Log3 / Log3G10` 按右键：通过 `ATTACH_SUBPAGE` 挂载 `OWN_PAGE` LUT 文件列表、强度、类型、路线与照片联动；v3 全部注册成功后自动隐藏 `0x0117` 底部重复的 `videocol.lut` 行（老 Port 自动回退显示）
  - 原厂监视器 View Assist 页（`native_monitor_assist`，`videocol.va`）：4 选 1 预览模式（受总开关门控，关闭开关时隐藏）
- 注意事项：
  - 机身菜单字体缺「监」字，菜单文案使用「预览」。
  - 录制路线曲线按场景亮度排列（`out[i] = LUT(base[i])`）；“预览+录制”时 View Assist 记录仅补颜色。
  - 自定义 Log 始终使用 tone 2 N-Log 载体，不发送 tone 3。
  - N-Log 为相机原生设置，已保存的 N-Log LUT 开机自动恢复；S-Log3 / Log3G10 开机后回到 N-Log。
- 模块划分：
  - `src/lut3d.c` / `include/vcl_lut3d.h`：`.cube` 解析、tetrahedral 采样、229 点中性轴重采样。
  - `src/lut_config.c` / `include/vcl_lut_config.h`：FXLUT3 严格编解码、旧版迁移与目录排序。
  - `src/log_curves.c` / `include/vcl_log_curves.h`：Log3G10 / S-Log3 229 点 Q15 曲线与 View Assist 显示曲线推导。
  - `src/log_interlock.c` / `include/vcl_log_interlock.h`：tone×file 互锁矩阵与标签选择。
  - `src/view_assist_policy.c` / `include/vcl_view_assist.h`：View Assist 激活条件与 280 B 记录生成。
  - `src/menu.c` / `include/vcl_menu.h`：自声明菜单 v2 行与列表构建。
- 停用与回滚：切回 `N-Log`、禁用插件或 `FX_EVENT_STOP` 时关闭打开文件、恢复色彩事务、清理照片 Log 与 Log 显示缓存。

## 测试记录

- 宿主机运行 `python -B -m unittest discover -s plugins/video_color_lut/tests -v`。完整的六项测试需要带 10 位 libx265 的 FFmpeg；契约测试同时验证 `menu3` 事件排空优先于 `SET_VALUE` 同步，避免覆盖待消费的 S-Log3/Log3G10 选择。
- `test_rgb16_video_routes` 用 33³ 测试表把纯红映射成黄色，检查品红、青色和中灰保持不变。覆盖关闭、仅监看、仅录制、双路四种输出，再对 10 位 H.265 无损编码逐帧解码比对。
- RGB16 接口要求输入已经进入 LUT 空间。双平面参考接口 `vcl_lut3d_render_frame` 接受显式指定的 8 位 NV12 或 10 位 XV15、XV20、BE10 4:2:0 / 4:2:2，按有限范围 BT.709 或 BT.2020 非恒定亮度转换，按 2×1 或 2×2 块平均色度差。暂不支持压缩帧、自动格式识别或跨色域转换。
- 调用方须固定整帧的网格和 Log 绑定，等所有读者及重复帧完成后才能复用暂存区。当前 C2.01 Port 未提供取景和编码前的像素，机内仍使用原有预览拟合与录制曲线。
- 构建校验：`python -B scripts/build_plugin.py video_color_lut --compile`（通过，portable EL0，`required=0x350000`）
- 待 Port / 真机验证：需在含 `camera.video.color/tone/photo_log/log_display` 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证 `DIAG.TXT` 菜单槽位、View Assist 管线顺序、`.cube` 预览与录制链路。

## 更新日志

### 未发布

- [fixed] STOP now unregisters all registered z63.menu v3 and v2 handles before sending `FX_LIFE_FINISH`; host resilience coverage verifies menu cleanup and lifecycle completion.

- [fixed] `menu3` 注册完成后以及收到 `FX_OK` 事件后先持续 `POLL_EVENT` 排空队列至 `FX_EMPTY`，再执行 `SET_VALUE` 状态同步，防止在原厂选择事件被消费前误发 `SET_VALUE(0)` 把 S-Log3/Log3G10 闪回清零。
- [fixed] 统一 `plugin.json` 中扩展菜单开关标题与帮助文案为「视频色彩 LUT」/「Video Color LUT」，与运行态 `videocol.gate` 保持一致，避免打开总开关时名称由「Log 格式」跳变为「视频色彩 LUT」。

- [added] 离线处理支持显式指定大端 10 位 4:2:2，逐行保留色度采样。机身字节排列尚待对照。

- [added] 离线参考支持独立的 NV12 取景源。两路输入布局不同时分别处理，录像保留原位深。未自动识别机身格式。

- [added] 增加 10 位双平面逐像素参考处理和格式、行跨度、照片模式、网格版本与 Log 绑定检查，仅供离线验证。

- [added] 增加 RGB16 逐像素四面体插值、双路输出及宿主机编码验证。机身实时帧接入待验证，未启用。
- [fixed] 加快原厂色调选择的轮询。切换 Log 时按目录、文件名、强度、类型和路线复用结果，避免读到一半更换绑定。配套 Port 在照片模式停用视频曲线、监看表和取景图标。
- [changed] 共用一个最高 33³ 的解析缓冲。外部 LUT 预览矩阵拟合使用 9³ 个候选颜色点，保留 Q13 精度。录制端仍只接收 229 点中性轴曲线。
- [fixed] 恢复两种自定义 Log 的内置预览还原，修正仅预览时创意与直通处理相同的问题。即使底座拒绝挂载 LUT 子页，仍接收已注册的原生 Log 选择事件。
- [compat] 配套 Alpha 5 文件服务补齐只读目录枚举。APP_READY 后只列当前 Log 目录，默认关闭时仅列 N-Log 候选文件，首次选择前不加载曲线文件。旧底座仍缺枚举能力。
- [fixed] 每次最多检查 256 个目录项，保留最多 64 个可打开的文件名。超限、读取或关闭出错均丢弃本次列表。颜色事务须回读同一代的已提交状态，失败则恢复原厂。尚待真机核对监看与实录输出。

### v0.1.3 (2026-12-26)

- 校验菜单事件、配置和 LUT 数值。解析完成前不启用，失败或停用时恢复监看原值。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h`，对齐最新版 `z63_ext_abi.h` 与 `origin/dev-all-features-20261224` 全部视频色彩服务 ABI。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
