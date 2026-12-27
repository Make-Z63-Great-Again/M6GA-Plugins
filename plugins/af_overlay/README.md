# 单点 AF 主体叠加（af_overlay）

Nikon Z6III（C2.01）单点 AF 主体叠加插件，默认关闭。插件在照片实时取景中标出原厂已检测到的一个主体，不驱动镜头。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 必需依赖：`service:z63.menu`（v1 绑定，v2 菜单操作）、`service:z63.gate` v1、`service:camera.af.subject_overlay` v1。
- 可选依赖：`service:camera.af.subjects` v1、`service:camera.display.scene` v1（缺失或能力不足时自动降级回仅门控/状态模式，不破坏旧 Port 兼容）
- 冲突插件：无
- 闪存 / NVM：不写入

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/afoverly.wlm`。独立构建仍生成 `af_overlay.wlm`。
- 先在「设定 › 扩展功能 › 对焦与识别」打开「单点 AF 主体叠加」。这里仅提供功能开关。菜单行使用 Port 目录中的 `af_subject_overlay`，对应固定功能码 `22`。同时通过 `z63.menu` v3 `INSERT_ROW`（条件绑定功能码 `22`）挂载至照片 AF 主体侦测 `2:0x0092` 与视频 AF 主体侦测 `2:0x016A`。写入后回读实际值，拒绝时纠正显示。菜单或门控绑定失效时先关闭旧绑定，再按当前值重新注册。
- 再在「照片拍摄菜单 › AF 主体侦测 › 单点 AF 主体叠加」（`0x92` → `0x7031`）选择开启。选择 AF-S 或 AF-C、单点 AF、单张释放和有效的主体类别，回到实时取景。视频及 `i` 菜单没有此入口。关闭功能后清框，重新开启功能后需在照片菜单重新选择。
- C2.01 原厂页使用 `3369..3373`（`Z63_TEXT_BASE + 58..62`），分别显示状态、标题、关、开和返回。`3424` 属于 menu2 第九行帮助，不能用作原厂行标题。需配套含 `e0a6384d` 文本分派和 `0x92` 注册修复的 Port。当前未接入 AI 原厂菜单回调，AI 初始化与停止均保留 AF 行。
- 只观察相机已经输出的主体。要求配套 Port 提供 `FX_Z63_AF_OP_OBSERVE`，并确认启动完成、总开关和功能开启、照片模式、录像空闲、原厂温度监测已就绪且无警告。旧 Port 缺此操作或任一可选服务时不画框。
- 原厂四路温度采样都推进后才读取取景区和主体表。两次观察相隔达到 500 毫秒须重新建立基准，任一路 2 秒未推进即失效。主体帧号也必须前进。只请求 `SUBJECTS_LOOK`，不读图像像素，不启动检测，不移动焦点，不更改拍摄设置。
- 每次观察至少间隔 200 毫秒。最多绘制一个框，优先显示当前跟踪主体的绿色四角，其余有效人脸用青色、其他主体用黄色。每次最多 8 个矩形，双像素对齐后合计不超过 2048 像素。首次提交后检查本图层的帧号和显示状态，继续绘制还要求显示服务有新绘制、单次耗时不超过 1 毫秒且无拒绝或漏绘。
- 没有有效主体时隐藏框。停用、退出实时取景、模式变化或观察失效时清理自身图层并回滚。Port 在提交前复核当前模式、温度和取景区域，观察满 250 毫秒不得提交。任务停顿时，Port 在距该次观察满 500 毫秒后的服务检查中清框。重新启用需重新取得观察数据。
- 扩展采集计划仍受 `af_codec_gate_core` 限制。尚无经验证的编码、读出、尺寸、帧率、位深组合及传感器、编码器、介质的持续与预留带宽，保持关闭。显示层耗时仅用于限制观察框开销。

## 测试记录

- 设置 `FENESTRA_SDK_DIR` 为配套 Port 根目录，`M6GA_PLUGINS_DIR` 为插件仓的 `plugins` 目录。
- 插件仓运行 `python -B -m unittest discover -s plugins/af_overlay/tests -v` 和 `python -B scripts/build_plugin.py af_overlay --compile`。已通过宿主用例和独立 WLM 编译。
- Port 仓运行 `python -B -m unittest tests.test_ms_photo_af_overlay tests.test_af_overlay_runtime tests.test_native_page_override tests.test_z63_menu_paging -v`。宿主联测使用模拟相机内存和时钟，链接实际插件、门控、menu2、文本分派、AF 和显示服务。6 种调度节奏各测冷启动和资源争用，覆盖简繁体文本共存、外部开关变更、注销后重新注册、清框和退出。另测 AI 与 AF 两种注册顺序。拒绝、忙和中断回复由插件宿主测试注入。
- 配套 Alpha 5 Port 与独立 WLM 的离线指令回放通过。以模拟开关事件、时钟、原厂主体和取景缓冲验证绘制、温度告警清框、录像模式切换、停用、500 毫秒停顿后重新开启和退出。该回放没有验证实体菜单点击。
- 尚未真机验收。需在 Z6III C2.01 确认原厂在单点 AF 下是否持续输出有效主体、坐标是否对齐、实际刷新成本以及停用和切换模式后的恢复。没有原厂数据时应保持无框。

## 更新日志

### 未发布

- [fixed] 修复原厂 AF 页文案占用 menu2 帮助槽、绑定失效后开关卡住和写入被拒时显示不一致的问题。
- [compat] 扩展开关行标识从 `af_overlay.gate` 改为 `af_subject_overlay`，避免分配与功能码 22 无关的动态开关。
- [added] 增加只读原厂主体单框观察，检查原厂热状态、取景区、主体帧和显示服务反馈。
- [fixed] 证据过期、停用和任务退出时回收本插件的场景与读取绑定，保留其他用户的图层。
- [compat] 旧版 Port 保持仅状态模式，扩展采集计划仍待完整性能证据和真机验收。

### v0.2.0 (2026-12-26)

- 只在单点对焦且状态有效时绘制主体框，状态丢失或停用时清除残留。
- 接入可选服务 `camera.af.subjects` v1 与 `camera.display.scene` v1（缺失时自动降级回仅门控/状态模式，不加入必需 `requires`）。
- 新增 `af_overlay_scene.{h,c}`：最多绘制 4 个主体框，活跃 AF 目标使用绿色四角角标，其余使用细矩形框，严格限制在 `DS_COMMANDS=32` 与 `DS_PIXELS=32768` 内。
- 内联同步最新版 `include/port_subjects.h` 与 `include/port_scene_view.h`。
- 补充 `af_overlay_scene` 宿主机单元测试与 ABI 一致性检查。

### v0.1.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`z63.menu` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.af.subject_overlay` v1 对齐 `dev-all-features-20261224`）。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
