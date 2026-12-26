# 调试桥（debug_bridge）

Plan A **精简 Port + 全业务驻 WLM** 的 FDBG v2 调试桥插件，默认关闭。

- **Port 侧（`camera.debug.control` v2 / ABI 2）**只提供 EL0 无法直接完成的最小特权接口：PTP `op 10` 异步邮箱与零拷贝批量 FD 桥、只读 EL1 寄存器与 DDR 探测、经 20 指令字前像校验的遥控按键/UI 跳转、硬拒 `feature_id >= 24` 的门控执行、以及限定 `<drive>:\FENESTRA\` 的原始卡 I/O 系统调用（写/删/改名均需开发者模式、已挂卡与电量正常；硬保护 `GATE.CFG`、`GATE.NEW`、`S_236BBD.*`）。
- **本插件（EL0 WLM）**拥有业务逻辑：FDBG v2/FDBR 编解码与请求 ID 幂等缓存、16 槽日志环、触发器状态、`config[8]`、`probe[256]`、路径白名单（禁穿越、`BACKUP/`、`AUDIT.LOG` 写）、8.3 临时文件、`CRC32`/`SHA-256` 校验、校验后改名、`BACKUP/` 分页与过滤、`AUDIT.LOG` 追加、`DIAG_READ`、`FLAG_CLEAR` 与 32 KiB 批量传输调度。覆盖、删除与回滚由 WLM 管理备份，Port 在改名前重新核对目标和来源。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（构建预检通过全部 5 个目标）
- 依赖服务：`service:camera.debug.control` v2（ABI 2，`M6GA-Fenestra` v0.4.0-alpha.4，需包含模块分页、排队协商修复与 FS_INSTALL 扩展）
- 冲突插件：无
- 闪存 / NVM：不写入，不访问 NOR/NAND/NVM；默认关闭

## 功能与使用

- 插件放置时将构建输出 `debug_bridge.wlm` 重命名为 `FENESTRA/PLUGINS/dbgbrdg.wlm`。BOOTPKG 索引必须使用同一短名。若使用目录缓存，将 `BOOTPKG.BIN` 与插件放在同一目录。
- 菜单项：`Debug bridge` 页面（状态查询、启用/停用 USB 调试、模式说明）

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/debug_bridge/tests -v`（设置 FENESTRA_SDK_DIR 指向 Port 源码后通过 3/3，覆盖实际 WLM 请求处理、清单/README/无越界/`period_ms=8`/`optimize=2` 校验、`camera.debug.control` v2 ABI 静态断言）
- 构建校验：`python -B scripts/build_plugin.py debug_bridge --compile`（v0.3.3，通过，`-O2 --period-ms 8 -Wall -Wextra -Wconversion -Wshadow -Werror`，`debug_bridge.wlm` 32,568 B，SHA-256 `16d93afc400e150e5444f9738da7e10b9cff675315a445c4080e4806674db47a`，portable EL0，5 目标预检通过）
- 配套 Port 完成离线链接。内存文件系统联测覆盖删除、回滚、拒绝损坏的备份、改名失败恢复与诊断导出。QEMU 使用 v0.16 Loader 和 alpha.4 Port 自然冷启，未注入 APP_READY。短名包达到 phase=4、stage=8、result=0，单个 dbgbrdg 工作线程运行，服务已挂接。长名包的同一 WLM 在模拟器里未被加载。未验证 USB/IP 联调和真机行为。

## 更新日志

### v0.3.3 (2026-12-26)

- 模块与启动结果分页读取，健康检查每页至多 24 个模块。启动状态来自运行时快照，未采集的字段保留未知。运行时切换限已绑定的 `af_overlay`。触控缺少已验证注入入口时拒绝。
- 上传必须带 SHA-256。原文件改名前先写入并校验 `BACKUP/XXXXXXXX.TXT`（目标名、换行和摘要）。删除将原件移为同序号 `.BAK`。回滚使用最新同名备份，现有版本另存为新备份。旧版缺少摘要的记录只供查看。目录接近扫描上限时拒绝新增备份。
- 替换失败时尝试恢复原件。断电可能留下临时文件或备份说明文件，不能保证跨多次改名的断电原子性。审计追加失败记录到内存日志。`DIAG_DUMP` 仅在显式请求且写入门控通过时生成当前状态快照。
- 自检核对 Port 前像状态和 CRC32 测试向量，刷新请求以菜单更新结果为准。关闭 USB 调试时释放读写句柄。

### v0.3.2 (2026-12-26)

- 关闭时仅允许 STATUS。菜单和闲置句柄回收优先于到期轮询，防止 8 ms 周期下持续饿死。
- 换会话时丢弃旧缓存、关闭旧句柄。校验上传会话、分块偏移、长度与短写，拒绝未指定校验方式的上传。
- FLAG_CLEAR 请求备份时，已有备份则拒绝，否则将原标记改名为备份。改名失败时不再删除原件。
- DIAG_DUMP 暂未提供真实诊断内容，拒绝覆盖 DIAG.TXT。模块仅有总数，远程测试、切换和启动结果不可用。

- 对齐 `M6GA-Fenestra` `v0.4.0-alpha.4` 精简 Port：修复批量写请求被当成空帧，以及 `LOGS`、`CONFIG_*`、`REMOTE_KEY`、`UI_TAP/GOTO/STATE`、`MENU` 的 FDBG 线协议封装。
- 修复 `DIAG_READ` 偏移取错字段，并将 `BACKUP/` 文件名解析/侧车路径统一为 8 位十六进制 `.BAK`/`.TXT`。
- 在 WLM 写前备份/回滚迁移完成前，`FS_DELETE` 改为显式返回 unsupported，避免无备份永久删除。

### v0.3.1 (2026-12-26)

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
