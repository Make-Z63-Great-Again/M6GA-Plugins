# 调试桥（debug_bridge）

Plan A **精简 Port + 全业务驻 WLM** 的 FDBG v2 调试桥插件，默认关闭。

- **Port 侧（`camera.debug.control` v2 / ABI 2）**只提供 EL0 无法直接完成的最小特权接口：PTP `op 10` 异步邮箱与零拷贝批量 FD 桥、只读 EL1 寄存器与 DDR 探测、经 20 指令字前像校验的遥控按键/UI 跳转、硬拒 `feature_id >= 24` 的门控执行、以及限定 `<drive>:\FENESTRA\` 的原始卡 I/O 系统调用（写/删/改名均需开发者模式、已挂卡与电量正常；硬保护 `GATE.CFG`、`GATE.NEW`、`S_236BBD.*`）。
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
- **能力分层**：`USB 调试` 默认开启并负责 `A:\FENESTRA\` 沙箱文件读写与只读诊断（不依赖开发者模式）；`开发者模式` 保持重启默认关闭，专门门控远程按键、UI 跳转、触控、远程改开关与寄存器/内存探测。
- **直接 USB 菜单截图（无落盘路径，内存直通）**：
  - 前提：先在机身打开「开发者模式」（默认关，仅会话有效）并建立 USB 调试会话，停留在受支持的菜单页（page `690` 或 `0x7000..0x7019`）。
  - 捕获请求：FDBG v2 op `38`（`FX_Z63_DEBUG_SCREENSHOT = 38`），`arg0=0, arg1=0, address=0`、空 body、`reserved=0`。WLM 调用 `FX_Z63_DBG_IO_SCREEN_CAPTURE (64)` 并把 Port 返回的 `<6I token, width, height, total, page_id, selected_row>`（24 B）原样封装为 `FDBR` 成功负载。
  - 分片读取：FDBG v2 op `38`，`arg0=offset`、`arg1=length`（`1..32768`）、`address=token`（高 32 位为 0）、空 body、`reserved=0`。WLM 用 `FxZ63DebugBulkFd` 调用 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT (65)`。
  - 提交安全：Port 返回 `value[0]=0` 且 `value[1]=DBG_PTP_OK` 时绝不再发第二次 `PTP_COMMIT`，直接恢复 `PTP_NEXT`；commit 前拒绝或服务调用失败走普通 `FDBR` 错误回复；PTP commit 本身失败（`value[1] != DBG_PTP_OK`）时发 `PTP_DROP` 安全取消请求。
  - `UI_STATE`（op `30`）：Port 返回 40 B 时原样透传完整 40 B（保留 `+28` 处 `enabled_mask` 高 32 位与 `+32` 处当前页指针）；旧 Port 返回 32 B 时仍原样透传 32 B。

按需包中，开机已启用调试桥后，还需本次开启开发模式、USB 调试端点可用，并由主机完成 FXP2 HELLO。仅插线不会加载。开关不授予写权限。断线后旧会话失效，任务暂停，重连必须重新握手。分级包在无外部引用、服务已停止且句柄已关闭时可释放镜像和用户栈。若原生界面已发布，保留原实例。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/debug_bridge/tests -v`（通过，3/3：清单/README/无越界/`period_ms=8`/`optimize=2` 校验、`camera.debug.control` v2 ABI 静态断言，以及 `tests/runtime.c` 覆盖 op `38` 截图状态机与 `UI_STATE` 40 B/32 B 透传）。
- 编译命令为 `python -B scripts/build_plugin.py debug_bridge --compile`，沿用 SDK 默认的两组 64 KiB 栈。
- 兼容性测试覆盖底座拒绝 v2 绑定，当前加载周期只显示需要 v2 的状态，不发出调试或文件请求。
- 待扩展 Port / 真机验证：完整 `card-port` 链接出包、QEMU 冷启与 USB/IP 联调、真机 PTP 写卡吞吐实测与菜单控制。

## 更新日志

### v0.3.2 (2026-12-28)

- 从 `fcb836a` 移植 FDBG v2 `SCREENSHOT`（op `38`）代理：捕获请求路由 `FX_Z63_DBG_IO_SCREEN_CAPTURE`（ABI `64`）并原样返回 `<6I>`；分片读取用 `FxZ63DebugBulkFd` 调用 `FX_Z63_DBG_IO_SCREEN_READ_COMMIT`（ABI `65`），严格区分已提交成功、commit 前错误与 PTP commit 失败（`PTP_DROP`），绝不二次 commit。保留当前能力分层设计（开发者模式与会话门禁由 Port 强制）。
- `UI_STATE` 在 Port 返回 40 B 时原样透传完整 40 B，不再截断为 32 B。
- `src/module.c` 显式 `#include "../include/fenestra_debug_control.h"`，防止被 SDK `<sdk>/include` 同名头文件遮蔽。
- 在 `tests/runtime.c` 与 `tests/test_debug_bridge_host.py` 补齐 op `38`、`UI_STATE` 与 ABI 宏断言测试。

### 未发布

- [changed] 对齐底座最新能力分层：`USB 调试` 默认开启时默认置位 `enabled` 并在 `status.write_enabled` 中真实反映 `attached && master_on && ptp_enabled && card_mounted && power_ok`（不再依赖 `dev_mode`）；菜单开关随底座并入「设定 › 扩展功能 › 系统设置」并采用 ON/OFF 滑块。
- [added] 声明按需启动条件（本次已授权开发模式且 USB 数据会话建立）。仅配套底座以 `--static-gates --on-demand` 打包时启用。追加 `--tiered` 时，安全空闲 5 秒后尝试归还独占会话，保留等待任务和原生栈，待真机验证。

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
