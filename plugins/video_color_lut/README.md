# Log 与Lut（video_color_lut）

Nikon Z6III C2.01 的视频 Log 曲线（N-Log / S-Log3 / Log3G10）、`.cube` 还原 LUT 预览与 tone×file 互锁便携 WLM 插件；默认关闭（`switch.default=false`）。不碰固件地址、cave、MMU、NOR 或直接卡 I/O。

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
- 启用还原预览后，选择自动会载入各自目录中的标准文件。缺少文件时，打开原厂 View Assist 后，S-Log3 和 Log3G10 各用自己的内置还原表。当前接口只接收一套显示参数，后屏与取景器共用旧版后屏校准。独立取景图标仍依赖底座支持。
- 还原开关在插件启用后默认打开。仅使用与当前 Log 匹配的还原文件。直通输入，100% 预览，曲线与矩阵近似，不烧入录制。
- 菜单位置（`z63.menu` v3 原生绑定 + v2 兼容行）：
  - `设定 › 扩展功能 › 视频 › Log 与Lut`：仅 ON/OFF 总开关（`videocol.gate`）
  - `视频拍摄菜单 › 色调模式 (2:0x0117)`：通过 `MUTEX_OPTION` 与原厂 `N-Log` 并列显示 `S-Log3` / `Log3G10`（受总开关门控并实时同步选中态；当前 `video_color_svc.c` 仅对 H.265 10-bit 启用自定义曲线，ProRes 保持原厂 SDR/N-Log）
  - 选中视频拍摄菜单中的当前 Log 后按右键，进入「还原 LUT」「还原」「创意」。两个列表直接显示卡上文件。02_Creative 中的表归入创意，其他表归入还原。选「自动」使用该曲线默认表。目录名限 23 个可打印 ASCII 字符，目录名、分隔符与文件名合计不超过 50 字符。最多 64 个目录和合计 64 份可选文件，目录与文件扫描总上限 256 项。
  - 自定义 Log 始终使用 tone 2 N-Log 载体，不发送 tone 3。
  - 选中的 Log 在成功提交后保存。开机处于 H.265 10 位且机身为 N-Log 时恢复自定义曲线，保留原有还原 LUT 开关。SDR、HLG 和 ProRes 不自动切换自定义曲线。
- 模块划分：
  - `src/lut3d.c` / `include/vcl_lut3d.h`：`.cube` 解析、tetrahedral 采样、监看拟合。
  - `src/lut_config.c` / `include/vcl_lut_config.h`：FXLUT3 严格编解码、旧版迁移与目录排序。
  - `src/log_curves.c` / `include/vcl_log_curves.h`：Log3G10 / S-Log3 229 点 Q15 曲线与 View Assist 显示曲线推导。
  - `src/log_interlock.c` / `include/vcl_log_interlock.h`：tone×file 互锁矩阵与标签选择。
  - `src/view_assist_policy.c` / `include/vcl_view_assist.h`：View Assist 激活条件与 280 B 记录生成。
  - `src/menu.c` / `include/vcl_menu.h`：自声明菜单 v2 行与列表构建。
- 停用与回滚：切回 `N-Log`、禁用插件或 `FX_EVENT_STOP` 时关闭打开文件、恢复色彩事务、清理照片 Log 与 Log 显示缓存。

## 测试记录

- 宿主机运行 `python -B -m unittest discover -s plugins/video_color_lut/tests -v`。完整的六项测试需要带 10 位 libx265 的 FFmpeg；契约测试同时验证 `menu3` 事件排空优先于 `SET_VALUE` 同步，避免覆盖待消费的 S-Log3/Log3G10 选择。
- `test_rgb16_video_routes` 检查还原关闭和开启两种状态。监看可以改变，录制输入始终逐字节保持原样。
- RGB16 接口要求输入已经进入 LUT 空间。双平面参考接口 `vcl_lut3d_render_frame` 接受显式指定的 8 位 NV12 或 10 位 XV15、XV20、BE10 4:2:0 / 4:2:2，按有限范围 BT.709 或 BT.2020 非恒定亮度转换，按 2×1 或 2×2 块平均色度差。暂不支持压缩帧、自动格式识别或跨色域转换。
- 调用方须固定整帧的网格和 Log 绑定，等所有读者及重复帧完成后才能复用暂存区。当前 C2.01 Port 未提供取景和编码前的像素，机内仍使用原有预览拟合与录制曲线。
- 构建校验：`python -B scripts/build_plugin.py video_color_lut --compile`（通过，portable EL0，`required=0x350000`）
- 待 Port / 真机验证：需在含 `camera.video.color/tone/photo_log/log_display` 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证 `DIAG.TXT` 菜单槽位、View Assist 管线顺序、`.cube` 预览与录制链路。

## 更新日志

### v0.1.16 (2027-01-01)

- 中文菜单改为「Log 与Lut」，保留原曲线、监看和存档。

### v0.1.15 (2026-12-31)

- 配套 H22.17 拒绝过期的 LUT 菜单选择，重试读取暂时不可用的配置，保存失败时保留选择。监看保持直通，录像不烧入 LUT。

### v0.1.14 (2026-12-31)

- 目录读取中断时丢弃不完整列表，延迟重试。曲线和监看 LUT 选择遇到暂时写入错误时重试保存。

### v0.1.13 (2026-12-31)

- [fixed] 目录首次打开遇到临时读卡错误时重试一次，列表传输中断后从第一行重发。配套菜单仅在收到完整列表后显示，原生容量内连续滚动。

### v0.1.12 (2026-12-31)

- [added] 还原和创意独立选表与翻页。可选的 `FENESTRA/LUTS/names.json` 用 LUTS 下的相对路径映射短名，未登记时显示文件名。文件上限 8192 字节，短名为 1 至 23 个可打印 ASCII 字符。文件内容和记忆路径保持原样。

### v0.1.11 (2026-12-31)

- [fixed] 省去分类页，直接选择 IPP2、C/ 创意与个人文件，按相对路径分别记忆。
- [fixed] 关闭 Log 还原时同时关闭并回读原厂查看辅助，释放时恢复接管前状态。录制不应用监看 LUT。

### v0.1.10 (2026-12-31)

- [fixed] 兼容 RED IPP2 v1.13 输出端最大 1.000003 的舍入误差，在监看 Q16 量化时饱和到白点。输入域仍严格要求 0–1，不改写原始文件。
- [changed] Log3G10 按卡上目录生成可翻页列表，支持空目录及旧平铺文件，按相对路径恢复选择。录制中沿用安全门禁。回退到旧版前请先选自动，旧版不支持子目录选择。

### v0.1.9 (2026-12-31)

- [added] Log3G10 目录中存在 IPP2 或 RED 风格表时，增加技术还原、创意风格和其他文件分类。自动项仍使用 RED BASE，浏览其他分类时置顶已选文件。按曲线保存文件名，重启后按所选文件恢复分类。
- [changed] 复用原有 64 个自定义文件名和 1 个自动选项，不修改卡配置格式。仍然仅供监看。

### v0.1.8 (2026-12-31)

- [fixed] 格式不匹配单独报告。监看表提交成功且状态代次匹配后清除旧安装错误，保留真实失败。
- [changed] 还原 LUT 只用于监看。旧配置的路线 2、3 自动迁移到监看，禁用照片联动，移除录制曲线重采样。

### v0.1.7 (2026-12-31)

- [added] 用 LUT.CFG 的 flags 第 8、9 位保存曲线，0、1、2 分别对应 N-Log、S-Log3、Log3G10。旧配置按 N-Log 处理。回退 0.1.6 前请先选 N-Log 或恢复升级前备份，旧版不识别这两位。

### v0.1.6 (2026-12-31)

- [added] 还原 LUT 默认开启，自动按 Log 目录匹配还原文件。自定义文件分曲线保存，关闭预览不删除文件选择。

### v0.1.5 (2026-12-30)

- [fixed] 还原 LUT 在预览提交后确认文件名和勾选，三种 Log 固定直通，仅预览。旧配置保留文件名，忽略录制、强度与照片联动。

### v0.1.4 (2026-12-29)

- [fixed] 文件类型页分开提交两个原厂色调标签。H.265 10 位使用 S-Log3 或 Log3G10 时，ProRes 422 系列保留原厂 N-Log。只修改显示配置，曲线与 LUT 处理沿用原实现。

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
