# 调试桥（debug_bridge）

Plan A **精简 Port + 全业务驻 WLM** 的 FDBG v2 调试桥插件，默认关闭。

- **Port 侧（`camera.debug.control` v2 / ABI 2）**只提供 EL0 无法直接完成的最小特权接口：PTP `op 10` 异步邮箱与零拷贝批量 FD 桥、只读 EL1 寄存器与 DDR 探测、经前像校验与原厂按键入队原语的遥控按键/UI 跳转、白名单门控执行（硬拒远程开启开发者模式与写卡权限、禁止变更格卡保护）、以及原始卡 I/O 系统调用。修改操作只允许在 `<drive>:\FENESTRA\` 内进行（写/删/改名均需开发者模式、已挂卡与电量正常；硬保护 `GATE.CFG`、`GATE.NEW`、`S_236BBD.*`）。
- **本插件（EL0 WLM）**拥有全部业务逻辑：FDBG v2/FDBR 编解码与请求 ID 幂等缓存、16 槽日志环、触发器状态、`config[8]`、`probe[256]`、路径白名单（禁穿越、`BACKUP/`、`AUDIT.LOG` 写）、8.3 临时文件、`CRC32`/`SHA-256` 校验、原子替换、`BACKUP/` 分页与过滤、`AUDIT.LOG` 追加、`DIAG_READ/DUMP`、`FLAG_CLEAR` 与 32 KiB 批量传输调度。
- **直接 USB 菜单截图与完整菜单状态（v0.3.2）**：支持 FDBG v2 `SCREENSHOT`（op `38`）直通 Port 截图原语（ABI `FX_Z63_DBG_IO_SCREEN_CAPTURE = 64`、分片读取 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT = 65`），截图全程驻留内存，不打开、不读写任何卡文件。截图门禁（开发者模式、USB 调试会话、20 指令字前像与稳定菜单平面）全部由 Port 强制，WLM 不改门控也不放宽开关。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（构建预检通过全部 5 个目标）
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.debug.control` v2（ABI 2）。相同 `v0.4.0-alpha.4` 版本号的 Port 可能提供不同服务。仅提供 v1 或拒绝 v2 绑定时，插件保持离线，不发送 PTP 或文件请求，也不影响其他插件。
- 截图依赖：Port 必须实现 `FX_Z63_DBG_IO_SCREEN_CAPTURE = 64` 与 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT = 65`（显式值 `64u`/`65u`）。旧 Port 不支持 op `38` 时返回 `FX_Z63_DEBUG_UNSUPPORTED`，不会伪造成功。
- 冲突插件：无
- 闪存 / NVM：不写入，不访问 NOR/NAND/NVM；默认关闭

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/dbgbrdg.wlm`。独立构建仍生成 `debug_bridge.wlm`。
- 菜单项：扩展菜单开关已并入「设定 › 扩展功能 › 系统设置」（采用原厂 ON/OFF 滑块样式）；`Debug bridge` 页面仍保留状态查询、启用/停用与模式说明。
- 在机身开启「开发者模式」后建立 USB 调试会话。用完请关闭，避免连接的电脑继续读取卡上的照片和视频。
- H2 配套 Port 和 DevTools 可只读浏览当前活动卡。使用卡根相对路径，如 `DCIM/153_JXCZ/DSC_3847.GRAW`。目录和文件名沿用调试桥 ASCII 规则，最多 8 段、每段 31 字节、全路径 47 字节。拒绝盘符、绝对路径及点段。
- `MEDIA_LIST`（op 39）接受空路径表示卡根目录。游标从 0 开始，按返回值继续，到 `0xffffffff` 结束。每页至多 8 项。条目中的大小为 64 位。`MEDIA_READ_CHUNK`（op 40）沿用逐块 CRC32 和可选批量传输。回复中的总长为 32 位，文件大于 4,294,967,295 字节时拒绝下载。旧版 Port 不支持这两个操作，绝不回退到 FENESTRA 内的同名文件。
- **直接 USB 菜单截图（无落盘路径，内存直通）**：
  - 前提：先在机身打开「开发者模式」（默认关，仅会话有效）并建立 USB 调试会话，停留在已安装的菜单页（扩展页 `690`/`0x7000..0x7019` 或远程按键进入的原厂菜单页）。
  - 捕获请求：FDBG v2 op `38`（`FX_Z63_DEBUG_SCREENSHOT = 38`），`arg0=0, arg1=0, address=0`、空 body、`reserved=0`。WLM 调用 `FX_Z63_DBG_IO_SCREEN_CAPTURE (64)` 并把 Port 返回的 `<6I token, width, height, total, page_id, selected_row>`（24 B）原样封装为 `FDBR` 成功负载。
  - 分片读取：FDBG v2 op `38`，`arg0=offset`、`arg1=length`（`1..32768`）、`address=token`（高 32 位为 0）、空 body、`reserved=0`。WLM 用 `FxZ63DebugBulkFd` 调用 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT (65)`。
  - 提交安全：Port 返回 `value[0]=0` 且 `value[1]=DBG_PTP_OK` 时绝不再发第二次 `PTP_COMMIT`，直接恢复 `PTP_NEXT`；commit 前拒绝或服务调用失败走普通 `FDBR` 错误回复；PTP commit 本身失败（`value[1] != DBG_PTP_OK`）时发 `PTP_DROP` 安全取消请求。
  - `UI_STATE`（op `30`）：Port 返回 40 B 时原样透传完整 40 B（保留 `+28` 处 `enabled_mask` 高 32 位与 `+32` 处当前页指针）；旧 Port 返回 32 B 时仍原样透传 32 B。

按需包中，开机已启用调试桥后，还需本次开启开发模式、USB 调试端点可用，并由主机完成 FXP2 HELLO。仅插线不会加载。开关不授予写权限。断线后旧会话失效，任务暂停，重连必须重新握手。分级包在无外部引用、服务已停止且句柄已关闭时可释放镜像和用户栈。若原生界面已发布，保留原实例。

## 测试记录

- H2 宿主机测试覆盖卡根目录、跨页游标、同名文件缓存隔离、路径拒绝、读块 CRC32、32 KiB 批量读取请求及原有写入范围。配套 Port 的真机读取待验收。

- 宿主机测试：`python -B -m unittest discover -s plugins/debug_bridge/tests -v`（通过，3/3：清单/README/无越界/`period_ms=8`/`optimize=2` 校验、`camera.debug.control` v2 ABI 静态断言，以及 `tests/runtime.c` 覆盖 op `38` 截图状态机、`UI_STATE` 40 B/32 B 透传、`FS_LIST` 子目录列表与目录 `FS_STAT` 识别）。
- 编译命令为 `python -B scripts/build_plugin.py debug_bridge --compile`，沿用 SDK 默认的两组 64 KiB 栈。
- 兼容性测试覆盖底座拒绝 v2 绑定，当前加载周期只显示需要 v2 的状态，不发出调试或文件请求。
- 待扩展 Port / 真机验证：完整 `card-port` 链接出包、QEMU 冷启与 USB/IP 联调、真机 PTP 写卡吞吐实测与菜单控制。

## 更新日志

### 未发布

- [added] `FS_WRITE_BEGIN` 写入嵌套子目录路径（如 `MODELS/BIRDFIND.BIN`）前自动逐级调用 `FS_MKDIR` 创建缺失的父目录，无需提前手动建目录即可通过 USB 写入子目录资源。

### v0.3.5 (2026-12-30)

- [added] H2 支持分页查看卡根和子目录、按路径读取卡上的文件。新增命令只读，保留原有 FENESTRA 读写命令。
- [fixed] 文件读取遇到错误时报告失败，避免把失败当作文件末尾。

### v0.3.4 (2026-12-29)

- [fixed] 会话切换时清理旧传输状态。重连后重新读取底座状态，保留手动关闭的选择。已在宿主机回放新旧插件，尚未完成真机验收。

### v0.3.3 (2026-12-28)

- [fixed] 修复 `FS_LIST` 子目录缓冲 `el0_list_dir` 仅 16 B 但校验已放宽导致的越界写入，扩至 `FX_Z63_DEBUG_FS_PATH_MAX`（128 B）并严格走 `valid_path` 校验；拒绝拼接后超过 47 B 的相对路径，杜绝截断成错误文件名或缓冲溢出。
- [fixed] `FS_STAT` 先走 Port 原生 `FS_STAT` 快速判定文件存在性与大小（零文件内容读取）；对目录等无法打开为普通文件的路径，自动扫描父目录识别目录项并返回 `exists=1, flags=1, size=0`，不再把已存在的子目录误报为 `exists=0`。
- [changed] 明确 Thin Port 下 `status.modules.total` 为已加载模块数、`status.modules.active` 在 Thin Port 上只是同一计数而非独立活跃统计（真实逐模块活跃状态以 `MODULES` 明细或 `plugin-results` 为准）。
- [fixed] `UI_TAP` 转发时透传 FDBG 请求头 `address` 字段作为 `action`（0..2），配合 Host `arg0=norm_x`、`arg1=norm_y` 与 Port 20 B 回复对齐。

### v0.3.2 (2026-12-28)

- 从 `fcb836a` 移植 FDBG v2 `SCREENSHOT`（op `38`）代理：捕获请求路由 `FX_Z63_DBG_IO_SCREEN_CAPTURE`（ABI `64`）并原样返回 `<6I>`；分片读取用 `FxZ63DebugBulkFd` 调用 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT`（ABI `65`），严格区分已提交成功、commit 前错误与 PTP commit 失败（`PTP_DROP`），绝不二次 commit。保留当前能力分层设计（开发者模式与会话门禁由 Port 强制）。
- `UI_STATE` 在 Port 返回 40 B 时原样透传完整 40 B，不再截断为 32 B。
- `src/module.c` 显式 `#include "../include/fenestra_debug_control.h"`，防止被 SDK `<sdk>/include` 同名头文件遮蔽。
- 在 `tests/runtime.c` 与 `tests/test_debug_bridge_host.py` 补齐 op `38`、`UI_STATE` 与 ABI 宏断言测试。

### v0.3.1 (2026-12-26)

- 底座拒绝 v2 时显示需要新版服务，本次加载保持离线。修复异常回复、控制索引和停止处理。
- **性能优化与传输缺陷修复**：
  - 调度配置 `period_ms: 8`（默认 33 ms → 8 ms）、`optimize: "2"`（`-Os` → `-O2`）；在 `PENDING_COMMIT` / `PENDING_BULK_COMMIT` 后直接链式发起 `PTP_NEXT`，热态 `hot_until = 5000 ms` 期间跳过 UI 事件轮询，避免传输抢占。
  - 修复 `FS_READ_CHUNK` / `FS_AUDIT` / `DIAG_READ` 请求帧 `<= 544 B` 时未带 `FLAG_BULK` 导致静默回退 512 B 的瓶颈，并同步缓存 `FS_CAPS` 返回的 `negotiated_chunk` 与 `bulk_payload_cap`。
  - 修复 `BULK_OPEN` 句柄泄漏，新增只读句柄缓存（`rd_cache_h`），顺序 32 KiB 读复用已打开句柄与文件长度（每块仅 1 次 `BULK_READ_FD_COMMIT` + 链式 `PTP_NEXT`），闲置 2 s 或切换/写入前自动关闭。
  - 配合精简 Port 新增 `fx_port_card_read_aligned`（512 B 对齐 32 KiB 单次 DMA 读，零 `memcpy`、跳过 2 KiB bounce 循环）与无状态 `FX_Z63_DBG_IO_FS_DIGEST_FD`（复用 core `fx_sha256_*`），使 `FS_STAT` 从 512 B/tick（1 MiB 需 2,048 轮）降至 3 次 IPC 往返，并打通批量写 `FS_WRITE_COMMIT` 完整 CRC32/SHA-256 校验。
  - 修复 `FS_READ_CHUNK` 16 B 头布局为 `<4I`（`off32, len32, total32, crc32`）、`FS_WRITE_BEGIN` 返回 `active_max_chunk()` 而非 `wr_total`、以及 `FS_WRITE_COMMIT` 支持空负载校验。
  - EL0 与 Port 双方 CRC32 均升级为 16 项半字节查表（64 B `.rodata`，0 BSS）。

### v0.3.0 (2026-12-26)

- 升级为 **Port 仅提供精简接口（`camera.debug.control` v2 / ABI 2）+ 业务逻辑全下沉 EL0 WLM** 架构。
- 将日志环、触发器、`config[8]`、`probe[256]`、路径策略、SHA-256/CRC32、临时文件、备份/审计、`DIAG_DUMP/READ`、`FLAG_CLEAR` 与批量 FD 调度全部迁入本插件（新增 `src/dbg_sha256.c`）。
- 配套 Port 侧移除 `z63_debug_card_fs.c` 与 `z63_debug_state.c`，调试代码体积从 `29.3 KiB + 4 B BSS` 降至 `11.2 KiB + 0 B BSS`。

### v0.2.0 (2026-12-26)

- 从 `origin/dev-debug-bridge-offload-20261223` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
