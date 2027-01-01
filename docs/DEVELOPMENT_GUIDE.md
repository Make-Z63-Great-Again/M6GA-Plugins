# M6GA-Plugins 完整开发与 Port 协同指南

本文是 **`M6GA-Plugins`**（Portable EL0 `.wlm` 插件）与 **`M6GA-Fenestra`**（共享 Core + Nikon Z6III C2.01 PIE Port）的端到端开发与跨仓协同权威手册。开始编码前请同步阅读 [AGENTS.md](../AGENTS.md)（硬约束与菜单职责边界）与 [handoff.md](handoff.md)（第三轮内测实时账本，每次更新必同步）。

---

## 1. 三仓架构与运行链路全景

M6GA Z6III C2.01 采用三仓解耦架构，各层边界清晰、独立演进：

```mermaid
flowchart LR
  L["M6GA-Loader (8 KiB NOR Loader)"] --> C["M6GA-Fenestra Core (BOOT.BIN, ABI 3)"]
  C --> P["M6GA-Fenestra Port (P_236BBD.BIN / FPB1)"]
  P --> W["M6GA-Plugins EL0 WLM (BOOTPKG.BIN, FXBPKG02)"]
  W --> U["Nikon 原厂菜单 / i 菜单 / 拍摄与录制链"]
```

| 层级 | 所属仓库 | 产物 | 核心职责 | 严禁承担的内容 |
|---|---|---|---|---|
| Card Loader | `M6GA-Loader` | `.zplugin`（NOR 安装） | 上电早期等卡挂载、按 FNB3+FPI1 加载 Core 到 DDR、`FxCardPayloadBoot`（ABI 3）交接 | 任何插件业务逻辑、写内部 NVM/Flash |
| 共享 Core | `M6GA-Fenestra` | `FENESTRA/BOOT.BIN`（或与 Port 合包为 FPB1） | 机型无关的模块格式校验、状态机、资源记账、IPC 交换区、调度与导出符号表（跨 EXPEED 7 保持冻结） | 机型专有地址、插件功能逻辑 |
| Platform Port | `M6GA-Fenestra` | `FENESTRA/PORTS/P_236BBD.BIN`（或内嵌进 FPB1 `BOOT.BIN`） | **薄能力层**：固件字节前像校验、MMU 与代码页批量切换、路由与关机回滚、受控卡 I/O、安全格式化、Virtual NVM 防护、`z63.menu` v2/v3 原生投影、静态开关目录与原子服务原语 | 策略编排、UI 业务工作流、预设/长列表、`.cube`/模型解析、单实验重型状态机 |
| Portable 插件 | `M6GA-Plugins` | `FENESTRA/PLUGINS/<stem>.wlm` / `BOOTPKG.BIN` | **全部业务逻辑**：功能策略、状态机、配置编解码、文件与资源解析、菜单声明与交互、停机恢复 | 写机身 Flash/NOR/NAND/NVM、硬编码固件地址、直接内存注入、跨插件源码依赖 |

---

## 2. 开发环境准备与双仓本地联动

### 2.1 必备工具与环境变量

- **Python**：3.11+（宿主机单测、清单校验、构建与打包）
- **LLVM 工具链**：`clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm`（需在 `PATH` 中，或按 `M6GA-Fenestra` 约定通过 `FENESTRA_LLVM_BIN` 提供）
- **可选依赖**：FFmpeg（含 10-bit `libx265`，用于 `video_color_lut` 编码往返单测）
- **常用环境变量**（严禁将本机绝对路径写入仓库或提交记录）：

| 环境变量 | 作用 | 使用场景 |
|---|---|---|
| `FENESTRA_SDK_DIR` | 指向配套 `M6GA-Fenestra` 源码根目录 | 编译 `.wlm`、运行插件契约单测与 `make plugins` |
| `Z63_STOCK_EG_201` | 指向本地未加密 Z6III C2.01 原厂应用镜像 | 仅 `M6GA-Fenestra` `card-port` 前像校验与 `z63_ai_layout.py` 使用 |
| `FENESTRA_AI_MODELS_DIR` | 指向本地 AI 模型目录（V10 五文件或旧八文件） | 编译包含有效布局表的 `ai_model_switch` |
| `CPATH` | 指向临时生成 `ai_models_layout.h` 的目录 | 联合构建 `BOOTPKG.BIN` 时供 `ai_model_switch` 包含本地生成表 |

### 2.2 推荐目录布局与拉取

```sh
# 推荐并排放置两个仓库（示例）
git clone -b dev https://github.com/Make-Z63-Great-Again/M6GA-Plugins.git
git clone -b 0.5.1 https://github.com/Make-Z63-Great-Again/M6GA-Fenestra.git

# 常用开发校验（第三轮内测统一使用 --channel beta）
cd M6GA-Plugins
python3 -B scripts/build_plugin.py --channel beta
make test
make check
```

> 配套基线提醒：编译最新 `theme`、`debug_bridge` 等插件须使用匹配的 `M6GA-Fenestra` `0.5.1`（当前第三轮内测基线 `v0.5.2-beta.3`，Core ABI 3）作为 `FENESTRA_SDK_DIR`，不要混用旧版 SDK。

---

## 3. 从零开发一个 Portable EL0 插件

### 3.1 目录结构与 `plugin.json`（`m6ga.plugin/v2`）

每个插件必须完全自包含于 `plugins/<id>/`（模板见 [PLUGIN_TEMPLATE.md](PLUGIN_TEMPLATE.md)，完整规则见 [CONTRIBUTING.md](../CONTRIBUTING.md)）：

```text
plugins/<id>/
├── plugin.json    # 清单、能力掩码、栈与周期、菜单定位与兼容记录（必填）
├── README.md      # 唯一文档：维护者/依赖/使用/测试记录/更新日志（必填）
├── Makefile       # 单插件独立校验、测试与构建入口（推荐）
├── src/           # C 源码与入口 fenestra_module_entry()（必填）
├── include/       # 私有头文件与自包含 Port 服务 ABI 契约头（可选）
├── assets/        # 附带资源（如示例 WAV；须在 assets[] 声明）
└── tests/         # 宿主机单元测试（强烈推荐）
```

关键构建字段说明：

- **`id` / `card_stem`**：`id` 匹配 `^[a-z0-9][a-z0-9_-]{0,14}$`；超过 8 位时必填唯一 8.3 短名 `card_stem`。
- **`required` / `optional`**：32 位能力位掩码十六进制字符串。Portable EL0 常用位：
  - `FX_SDK_QUERY`（`0x10000`）：能力/元数据查询
  - `FX_SDK_MENU`（`0x100000`）：UI/菜单接口
  - `FX_SDK_BINDING`（`0x200000`）：打开命名 Port 服务（几乎所有业务插件必需）
  - `FX_SDK_SIMD`（`0x40000`）：仅在需要完整 SIMD 上下文保存时声明
  - 典型组合：`0x310000`（QUERY + BINDING）、`0x350000`（QUERY + SIMD + BINDING）、`0x370000`（QUERY + MENU + BINDING）。
- **`native_stack_bytes` / `user_stack_bytes`**：4 KiB 对齐，按实际峰值申请（如 `32768` / `4096..24576`），避免浪费 RAM。
- **`period_ms` / `budget_ms`**：周期 `8..5000 ms`（普通插件常用 `33` 或 `100`，高吞吐 USB 传输如 `debug_bridge` 用 `8`），预算 `10..2000 ms`。
- **`min_port_version`**：在 `v2` 清单中须与 `compat.min_port_version` 完全一致。
- **`switch.default`**：**必须保持 `false`**（新功能默认关闭）。

### 3.2 入口契约与非阻塞异步状态机范式

入口签名固定为：

```c
int fenestra_module_entry(const FxModuleServices *base);
```

该入口会被 worker 反复调度调用，**严禁在入口内阻塞等待或自旋**。所有跨边界服务调用均通过 `FxSdkClient` 在固定 `FX_SERVICE_BYTES`（**768 字节**）交换区内完成两段式提交：

1. **检查参数与能力**：校验 `base`、`base->abi == FX_ABI`、`base->bytes == sizeof(FxServiceModule)`、`api->service_abi == FX_SERVICE_ABI`、`api->exchange != NULL` 以及 `required` 能力位。
2. **先收割在途回复**：若 `client.pending != 0`，先调 `fx_sdk_take(&client, api, &reply)`：
   - 返回 `FX_BUSY`：本轮直接返回 `0`，等待下次调度；
   - 返回 `FX_OK`：消费 `reply.result` 与 `reply.data[0..reply.bytes]` 后推进状态机。
3. **每次最多提交一个请求**：`fx_sdk_open` / `fx_sdk_platform` / `fx_sdk_ui` / `fx_sdk_events` 返回 `FX_OK` 仅代表请求已写入交换区；真正的业务结果要等下一次入口 `fx_sdk_take` 读取 `reply.result`。
4. **状态持久位置**：使用 `static` BSS/Data 全局结构体保存状态与待发送缓冲，**严禁把栈上局部变量的指针保留到下次调用**。
5. **处理空与忙**：`FX_EMPTY` 表示当前无新事件（休眠/退避后下次再轮询）；`FX_BUSY` 保持当前阶段重试，**不要重复发起非幂等写入**。

### 3.3 生命周期与停机契约（防热启 `FX_STALE`）

当用户关闭总开关、相机休眠/关机或触发分级卸载时，worker 会以 `api->event == FX_EVENT_STOP` 调用入口。**必须在 `fenestra_module_entry` 最顶部优先拦截 `FX_EVENT_STOP`**：

1. 若仍有 `client.pending`，先 `fx_sdk_take` 收割在途结果（避免漏掉刚生效的切换动作）。
2. 若持有硬件/业务状态（包括正在切换中的在途状态），立即提交恢复原厂操作（如 `restore_all`、清缓存、关文件句柄、取消扫描）。
3. 解除回调或事件订阅（如 `fx_sdk_z63_callback_detach`），失败不阻塞停机收尾。
4. 发送 `fx_sdk_lifecycle(&client, api, FX_LIFE_FINISH, 0u)`，等待确认后进入停机完成态并直接返回 `0`。

> **实践参考**：`ai_model_switch` 的 `stop_step()` 在收到 `FX_EVENT_STOP` 时先恢复已激活或切换中的自定义模型、解绑回调，再发送 `FX_LIFE_FINISH` 并置完成态，彻底避免了因停机超时（`stop_timeout`）导致热启返回 `FX_STALE`。

### 3.4 内存、栈与启动包预算治理

- **静态优先池与预载释放**：Z6III C2.01 Port 设有 `1088 KiB` 会话优先池，并通过 `FXBPKG02` 在冷启时做一次性预载。自 `v0.5.2-beta.3` 起，非回收常驻静态插件优先复用会话预留池；若遇到 `FX_BUDGET` 且启动包仍持有预载主体，加载器会等待已启动 worker 就绪后调用 `fx_port_bootpkg_drop_preload()` 释放预载主体并切为稀疏读重试当前插件。
- **插件侧控制开销**：
  - 尽量复用单一大型静态解析缓冲（例如 `video_color_lut` 共用一个最高 33³ 的缓冲），不要为每个子模式各放一份大数组。
  - 若需临时数 MiB 内存，查询/使用 `module.memory` 服务约定（注意当前版本 `BORROW` 未开放时需降级为分块流式处理）。
  - 严禁把模型权重、大型 LUT 或音效文件编进 `.wlm` 段，应作为独立卡文件按需读取。
  - 尽量支持 [PLUGIN_LIFECYCLE.md](PLUGIN_LIFECYCLE.md) 的按需加载/分级卸载（如 `pixel_shift`、`debug_bridge`）。

### 3.5 `APP_READY` 时序、卡 I/O 与持久化边界

- **`APP_READY` 之前严禁卡 I/O**：初始化阶段只做能力打开、菜单声明和状态机准备；读卡配置、目录枚举与加载资源必须等到 Port 报告 `APP_READY`。
- **不依赖内部 NVM**：Fenestra 在首个启用插件加载前会锁存 Virtual NVM 保护，阻止向内部 Flash 写入；插件自有设置必须保存到存储卡（使用 `camera.card.config` 或 `card.files` / `z63.file` 原子写临时文件 + 校验 + 重命名）。
- **双卡槽与路径校验**：读取外部资源（如模型、LUT、音效）时，优先读 `A:`，遇到 `FX_IO` 可按契约回退 `B:`；必须拒绝非法盘符、`..` 穿越与超长路径。
- **读卡失败显式反馈**：加载失败不得静默吞掉。例如 `ai_model_switch` 在无增强模型生效且最近一次加载失败时，原生列表第 0 项会显示 `原厂模型(加载失败)`。

### 3.6 菜单职责边界、原厂交互与中文字库纪律

必须零妥协遵守 [AGENTS.md](../AGENTS.md) §0 与 [MENU_V3_GUIDE.md](MENU_V3_GUIDE.md)：

1. **开关与选择项严格分离**：「扩展功能」分类页（`FX_Z63_MENU_PLACE_CAT_*` / `FXH_PLACE_*`）**仅放 ON/OFF 总开关或只读状态**；所有模式、档位、列表、文件选择必须融入对应 Nikon 原厂菜单路径与 `i` 菜单。
2. **复用 `fxhost` 模板的边界**：即使插件使用 `fxhost`，也禁止把业务选择行通过 `fxh_row(...)` 注册到扩展功能分类页。
3. **近期实测确立的关键协作规则**：
   - **`POLL_EVENT` 先于 `SET_VALUE`**：在 `z63.menu` v3 注册完成后或收到 `FX_OK` 事件后，必须先持续 `POLL_EVENT` 排空队列至 `FX_EMPTY`，再发 `SET_VALUE` 同步状态，防止覆盖待消费的原生选择（参考 `video_color_lut` 的 `m3_events_drained`）。
   - **子页与根目录隔离**：向 `OWN_PAGE` 注入行时使用 `PARENT_ROW_EQ` 条件；Port 侧会在 splice 前过滤全部正向 `PARENT_ROW_EQ` 命中本页行的 `INSERT_ROW`/`VALUE_SLIDER`，并同步父行状态，避免泄露回 `0x117` 等上级根目录。
   - **提交后主动脏刷新**：若业务服务改写了原厂页徽章或显示值（如 `log_display` `COMMIT`/`CLEAR`），Port 侧须调用菜单脏刷新通知，避免返回原厂页后仍停留在旧值。
   - **列表标题自动回显**：`FX_Z63_MENU2_CONTROL_LIST` 由 Port 侧 `resolve_m2_label()` 自动拼接当前选中项（剥离前导 `'*'`，越界退化为纯标题）。
   - **未就绪的原生槽位不得伪装完成**：若 Port 暂未提供某条件谓词或原生挂点，先在 Port 侧补齐，或在插件 `README.md` 明确标记「阻塞待验收」。
4. **`?` 帮助文案与 `ZH_CN.HIF` 字形自检**：
   - `plugin.json` 的 `menu.help_zh`/`help_en` 以及每一条注册菜单行都必须提供简短直白的尼康风格 `?` 说明，长度 **≤ 30 UTF-16 字符**。
   - 新增/修改中文菜单文案后，用配套 `M6GA-Fenestra` 的 `tools/verify_hif_metrics.py` 对照当前 `ZH_CN.HIF` 检查字形覆盖（避免缺字方块，例如简体帮助文案曾将「探测」改为「查看」实现简体 0 缺字）。

---

## 4. 现行 Port 服务全景与自包含 ABI 契约

### 4.1 服务分类总览（对齐 `M6GA-Fenestra v0.5.2-beta.3` / ABI 3）

| 类别 | 命名服务（示例） | 用途与注意点 |
|---|---|---|
| 核心与基础扩展 | `core.time`、`core.self`、`core.schedule`、`core.providers`、`core.streams`、`module.memory` | 时间、自身元数据、睡眠/唤醒、运行时 provider、SPSC 共享流、内存池查询（`BORROW` 当前未开放时返回 `FX_CAPABILITY`） |
| 门控、菜单与配置 | `z63.gate`、`z63.menu`（v2/v3）、`camera.plugin.callback`、`camera.card.config`、`card.files` / `z63.file`、`camera.assets.font` | 总开关查询、声明式菜单注册、Port 生命周期回调、受控卡配置与只读目录/文件枚举、字体应用与回滚 |
| 跨模块只读事件 | `camera.events` v1 | 最多 16 个独立读者、64 槽环形缓冲；覆盖录制/照片/设置变更（`SETTING_FILTER` 按 DSID 过滤）/取景输出/OSD/手势/镜头等 24 类事件 |
| 调试与诊断（Thin-Port 样板） | `camera.debug.control` v2（ABI 2） | Port 仅提供 PTP 邮箱、零拷贝 FD、受控读寄存器/内存、遥控按键/截图（op 38）与沙箱卡 I/O；全部 FDBG v2 协议、路径校验、原子写、自动逐级 `FS_MKDIR`、备份与审计全驻 `debug_bridge` WLM |
| 业务原子原语服务 | `camera.system.language`、`camera.display.grid`、`camera.display.scene`、`camera.ui.theme`、`camera.photo.wav_shutter` v2、`camera.photo.finish`、`camera.photo.log`、`camera.photo.enhance`、`camera.photo.pixel_shift` v2、`camera.photo.tools`、`camera.sensor.black_level`、`camera.exposure.highlight`、`camera.af.subjects`、`camera.af.prefer`、`camera.af.subject_overlay`、`camera.ai.model`、`camera.controls.fn3`、`camera.motion.gyro`、`camera.audio.record`、`camera.audio.capture_filter`、`camera.stabilizer.guide`、`camera.power.status`、`camera.video.orientation`、`camera.video.quality` v2、`camera.video.prores`、`camera.video.codec_nraw`、`camera.video.r3d_ne`、`camera.video.color`、`camera.video.tone`、`camera.video.photo_log`、`camera.video.log_display` | 均遵循「Port 仅保留贴固件最小原子原语 + 无租约直跳原厂 + 故障/停机自动回滚」；兼容历史命名空间：`z63.log_curve`、`z63.nlog_nr`、`z63.opengate`、`z63.raw.precapture`、`z63.tone` |

> 若要在既有 31 个已审身份之外新增最多 10 个普通便携插件，请查阅 `M6GA-Fenestra` `docs/porting.md` 的 *Adding a portable WLM on Z6III C2.01* 章节，确认目标服务位于 Port `plugin_catalog.portable_bindings`（当前 25 项白名单）内。

### 4.2 自包含头文件对齐原则

由于禁止跨插件依赖且需独立编译，每个插件须在 `plugins/<id>/include/` 内维护与 `M6GA-Fenestra` 权威头文件字节布局一致的最小子集（如 `fenestra_z63_sdk.h`、`fenestra_z63_menu3.h`、`port_*.h`）：

1. **保留 `_Static_assert`**：对所有跨 ABI 结构体逐一断言 `sizeof(...)`，编译期阻断错位。
2. **显式版本号与 `reserved` 归零**：提交结构体前整块清零，显式填入 `size`、`version`，保证旧/新端兼容校验可靠。
3. **警惕 SDK include 遮蔽**：当插件头与 `<sdk>/include/` 同名时（如 `debug_bridge` 的 `fenestra_debug_control.h`），在 `src/module.c` 中使用显式相对路径 `#include "../include/<header>.h"`。
4. **优雅降级**：调用新操作码或打开高版本服务时，若 Port 返回 `FX_CAPABILITY` 或 `FX_ARGUMENT`，应停用该可选增强并停止无限重试，不影响其余基础功能。

---

## 5. 与 `M6GA-Fenestra`（Port）跨仓协同开发 7 步 SOP

当需求无法仅靠现有服务完成、需要 Port 新增原子原语或菜单挂点时，严格按以下 7 步协同推进：

### 第 1 步：接口查重与最小原语界定
先排查现有命名服务、`camera.events` v1 和 `z63.menu` v3 是否已覆盖需求。仅当 EL0 确实无法直接完成时（例如拦截固件热路径、访问受保护内核状态、新增原生菜单投影挂点），才立项修改 Port。Port 侧职责必须收敛到**最小可复用原子原语**，策略与 UI 状态机留在插件。

### 第 2 步：固件解析与前像证据链
查阅组织私有解析仓文档名（见 `M6GA-Fenestra/AGENTS.md` 中的索引，严禁把私有文档原文、固件镜像、哈希或密钥复制进公开仓）。确定每处挂点的原指令字节与调用约定，所有固件裸地址仅允许集中在 `addrs.h`（满足 `R-ARCH-11`）。

### 第 3 步：在 `M6GA-Fenestra` 落地 Port 服务
按 `M6GA-Fenestra/docs/dev/MODULE-SERVICES.md` 标准在 `src/platform/z63_c201/services/<name>/` 新增：
- `service.json`（声明唯一 `binding`、`version` 与路由）；
- `service.c`（实现业务无关原语并调用 `FX_Z63_REGISTER_SERVICE`；独占服务或共享服务均须提供幂等 `.stop`）；
- `addrs.h` 与 `gates.S`（含前像校验，未启用/无租约时零开销直跳原厂，禁止 `APP_READY` 前卡 I/O）。

改动后必须通过 `host/verify_architecture_boundaries.py`（`R-ARCH-01..12`：0 循环依赖、SDK 闭包纯净、SLOC ≤ 500、单函数 ≤ 100 行、圈复杂度 CC ≤ 40、无裸地址泄漏、冻结 8 KiB Loader 未改动）。

### 第 4 步：原生菜单挂点与 ABI 头文件同步
若涉及 `z63.menu` v3 新条件谓词、原生容器或页刷新逻辑，先在 `M6GA-Fenestra` 补齐实现与 `tests/z63_menu3_proj_fixture.c` 夹具测试；再把对应的结构体/枚举/命令字同步至 `M6GA-Plugins` 目标插件的 `include/`，保留全部 `_Static_assert`。若 Port 端尚未就绪，插件 `README.md` 必须明确写明「阻塞待验收」。

### 第 5 步：双仓联合构建与打包联调
使用并排的 `M6GA-Fenestra` 与 `M6GA-Plugins` 在临时目录联调出包（**不要向仓库提交任何构建产物**）：

```sh
# 1. 构建 M6GA-Fenestra Core + Port，并封装为 FPB1 单文件 BOOT.BIN
python3 -B "$FENESTRA_SDK_DIR/tools/make_card_file.py" \
  --version v0.5.2-beta.3 --target z63-c201 \
  --firmware "$Z63_STOCK_EG_201" \
  --build-dir build/fen --card-dir build/card-std \
  --no-bootpkg --skip-plugins
python3 -B "$FENESTRA_SDK_DIR/host/pack_boot_port.py" \
  --core build/fen/core \
  --port build/card-std/FENESTRA/PORTS/P_236BBD.BIN \
  --output build/out/BOOT.BIN

# 2. 若包含 ai_model_switch，先生成本地 ai_models_layout.h（切勿提交）
python3 -B "$FENESTRA_SDK_DIR/host/z63_ai_layout.py" \
  --firmware "$Z63_STOCK_EG_201" \
  --models-dir "$FENESTRA_AI_MODELS_DIR" \
  build/ai-inc/ai_models_layout.h

# 3. 编译并 stage 全部启用插件（第三轮内测用 --channel beta --static-gates）
CPATH=build/ai-inc python3 -B scripts/build_plugin.py \
  --channel beta --compile --stage build/stage --static-gates

# 4. 生成 FXBPKG02 分级按需启动包 BOOTPKG.BIN（可选内嵌 ZH_CN.HIF）
python3 -B "$FENESTRA_SDK_DIR/tools/make-boot-package.py" \
  --dir build/stage/PLUGINS \
  --port build/card-std/FENESTRA/PORTS/P_236BBD.BIN \
  --static-gates --on-demand --tiered \
  --font /path/to/ZH_CN.HIF \
  --out build/out/BOOTPKG.BIN
```

> **重要提醒**：在 `FXBPKG02`（静态分级启动包）模式下，Port 仅从 `BOOTPKG.BIN` 加载模块映射，**不会**自动用 `FENESTRA/PLUGINS/*.wlm` 散装文件覆盖包内同名模块。单插件改完联调时，务必重新打包 `BOOTPKG.BIN`。

### 第 6 步：三层验证与 USB 真机联调闭环
严格区分三个验证层级，**严禁把宿主机/QEMU 通过写成真机已验收**：

1. **宿主机与静态门禁**：双仓单测 + `verify_architecture_boundaries.py` + `tools/check_public_export.py`（双仓均须 0 违规）+ `tools/verify_hif_metrics.py` 字形覆盖检查。
2. **AArch64 交叉编译与 QEMU 冷启**：改过启动链路/加载器/核心服务时必须通过 AArch64 freestanding 编译与 QEMU 冷启验证（禁止使用 gdbstub）。
3. **真机 USB 调试桥联调（`z63_debug_cli.py`）**：
   - 先用 `status` 确认相机在线且 `write_enabled: true`（写操作需在相机端手动开启开发者模式）；
   - 通过 `card-put`（新版 `debug_bridge` 已支持写嵌套子目录时自动逐级 `FS_MKDIR`）按「先 `BOOTPKG.BIN` 后 `BOOT.BIN`」顺序写入，并用 `card-stat` 校验 `size`、`crc32` 与 `sha256` 100% 一致；
   - 重启相机后读取 `BOOTDIAG.TXT` 与 `LOADTIME.TXT` 核验 `phase=2`、`loader_rc=0/ok`、各模块加载状态与字体就绪结果；可配合 `ui-state`、`menu` 与 op 38 截图排查界面；
   - 至少完成 6 项真机回归：**冷启动、关机与快速热重启、原厂菜单与 `i` 菜单一致性、总开关关闭回滚、异常/缺文件降级、A/B 卡槽兼容**。

### 第 7 步：跨仓提交流程、合入顺序与发版联动
1. **先底座后插件**：先在 `M6GA-Fenestra`（`0.5.1`）提交并发布预发布 Tag/Prerelease（如 `v0.5.2-beta.3`），严禁修改或删除已发布历史 Tag/Release。
2. **同步插件 `dev`**：更新 `M6GA-Plugins` `dev` 上的插件源码、测试、`min_port_version`、`README.md` 与 [handoff.md](handoff.md)（第 2.2 节底座基线、第 5 节状态行、第 7 节交接日志），提交前过 `--channel beta`、`make test`、`make check`。
3. **稳定验收升 `main`**：仅在真机验收完成后，从 `main` 切单目录分支 `plugin/<id>` 或 `plugin/<id>/<topic>` 提交 PR（只改 `plugins/<id>/` 内部文件，不带 `docs/handoff.md`），由工作流发布 `<id>@vX.Y.Z` 并更新 `catalog/release.json`（完整流程见 [RELEASE_GUIDE.md](RELEASE_GUIDE.md)）。

---

## 6. 宿主机单元测试编写规范

建议为每个插件在 `plugins/<id>/tests/` 中覆盖三层宿主机测试（可参考仓库现有样板）：

1. **纯策略单测**：独立编译策略 C 文件（无 SDK 依赖），验证边界条件、编解码、路径过滤与状态计算（参考 `ai_model_switch/tests/` 与 `video_color_lut` 的 `lut3d` 策略测试）。
2. **SDK 交换区状态机契约单测**：直接在宿主机用真实 `FxServiceExchange` 驱动 `fenestra_module_entry()`（参考 `ai_model_switch/tests/ai_module_test.c`、`video_color_lut/tests/video_color_lut_module_contract_test.c`、`debug_bridge/tests/runtime.c`），重点断言：
   - 延迟回复下的 `FX_BUSY` 与空闲 `FX_EMPTY` 处理；
   - Port 返回 `FX_CAPABILITY` / `FX_ARGUMENT` 时的优雅降级与无死循环重试；
   - 失败/异常回复后的状态回滚与明确错误文案；
   - `FX_EVENT_STOP` 下完整恢复业务状态、解绑回调并发送 `FX_LIFE_FINISH`；
   - `z63.menu` v3：`POLL_EVENT` 排空优先于 `SET_VALUE`、4 字节 `UNREGISTER`、带 `KEEP_GATE` 时 `EV_STOCK_SELECT` 保留开关；
   - 所有请求负载严格 `<= FX_SERVICE_BYTES`（768 B）。
3. **清单与文档规范测试**：通过 `scripts/build_plugin.py` 验证 `plugin.json`、`README.md` 五大必填章节、`## 更新日志` 倒序格式与菜单边界。

---

## 7. 提交前全量自检与常见排障速查

### 7.1 提交前自检命令

```sh
# dev 分支（第三轮内测）
python3 -B scripts/build_plugin.py --channel beta
make test
make check

# 单独验证某个插件（含编译）
make -C plugins/<id> validate test build FENESTRA_SDK_DIR=/path/to/M6GA-Fenestra

# 面向 main 的 PR 额外检查
make validate
python3 -B scripts/build_plugin.py --check-pr origin/main
```

### 7.2 常见错误与排障速查表

| 现象 / 错误码 | 常见根因 | 排查与修复方案 |
|---|---|---|
| `FX_BUSY` | 上一条 IPC 尚未取回，或目标服务正处录制/切换忙态 | 先调 `fx_sdk_take`；保持原状态退避重试，勿重复提交非幂等写入 |
| `FX_EMPTY` | 事件队列暂空 | 属正常状态；更新轮询节拍并返回，视为队列已排空 |
| `FX_STALE` | 绑定句柄失效、服务重启，或热启前插件停机超时（`stop_timeout`） | 重开绑定/重置会话；检查 `FX_EVENT_STOP` 是否及时恢复并发送 `FX_LIFE_FINISH` |
| `FX_BUDGET`（`load=4/budget`） | 多插件并发启动占满普通堆或优先级池 | 确认配套 Port ≥ `v0.5.2-beta.3`（已支持预载释放重试），同时精简插件 `.bss` 与栈申请 |
| `FX_CAPABILITY` | 配套 Port 版本过旧、未导出该服务或未在 `portable_bindings` 白名单内 | 核对 `FENESTRA_SDK_DIR` 版本与 `plugin_catalog`；在插件侧优雅降级并停止重试 |
| `debug_bridge` 写子目录报 `not_found` | 相机内存仍运行旧版 `debug_bridge`（未自动建父目录） | 刷入含新版 `debug_bridge` 的 `BOOTPKG.BIN` 并重启相机生效 |
| USB `card-put` 报 `0x2019` | 相机 PTP 瞬时忙态 | 等待约 2 秒后重试，完成后务必 `card-stat` 校验 `crc32`/`sha256` |
| 改了插件但真机现象没变 | 卡上使用 `FXBPKG02` `BOOTPKG.BIN`，散装 `.wlm` 不会覆盖包内模块 | 必须重编译并重新打包 `BOOTPKG.BIN` 刷入，然后重启相机 |
| `R-ARCH-06` / `R-ARCH-11`（Port 侧） | 单文件 SLOC > 500、单函数 > 100 行、CC > 40 或 C 文件出现裸固件地址 | 拆出 `.h` 辅助模块；固件地址收敛到 `addrs.h` |
| `check_public_export.py` 失败 | 混入本机绝对路径、固件引用、密钥或 `build/` 二进制产物 | 清理临时产物与隐私信息，确保 0 违规后再提交 |

---

## 8. 双仓文档导航地图

| 文档 | 适用对象与用途 |
|---|---|
| [AGENTS.md](../AGENTS.md) | 最高优先级硬约束（菜单职责边界、发布铁律、协作纪律） |
| [handoff.md](handoff.md) | 第三轮内测与多人/多 Agent 实时交接账本（每次更新必同步） |
| **本文（`docs/DEVELOPMENT_GUIDE.md`）** | 插件从零开发、编码规范与 Port 跨仓协同全流程手册 |
| [CONTRIBUTING.md](../CONTRIBUTING.md) | 仓库准入规范、`plugin.json` v2 字段与 `README.md` 五章节格式 |
| [PLUGIN_TEMPLATE.md](PLUGIN_TEMPLATE.md) | 可直接复制的新插件骨架模板 |
| [MENU_V3_GUIDE.md](MENU_V3_GUIDE.md) | `z63.menu` v3 原生菜单声明式原语接入指南 |
| [PLUGIN_LIFECYCLE.md](PLUGIN_LIFECYCLE.md) | 阶段 A–D 插件分级与按需加载设计规范 |
| [RELEASE_GUIDE.md](RELEASE_GUIDE.md) | 单插件与合集包双通道发版 SOP 与紧急撤回 |
| [DOWNLOADER_API.md](DOWNLOADER_API.md) | 官网/本地安装器 `m6ga.release/v2` 与 `m6ga.changelog/v1` 契约 |
| `M6GA-Fenestra/docs/PLUGIN-PORT-COLLABORATION.md` | **Port 维护者视角**与 `M6GA-Plugins` 的双向协同手册 |
| `M6GA-Fenestra/docs/porting.md` | 新机型/固件移植、薄能力层红线与 31+10 便携槽位准入 |
| `M6GA-Fenestra/docs/dev/MODULE-SERVICES.md` | C2.01 新增 `services/<name>/` 服务规范与现有服务详解 |
| `M6GA-Fenestra/docs/dev/MENU-V3-NATIVE-PRIMITIVES.md` | `z63.menu` v3 底层 ABI、条件求值与运行时契约权威参考 |
