# 调试桥（debug_bridge）

Plan A **精简 Port + 全业务驻 WLM** 的 FDBG v2 调试桥插件，默认关闭。

- **Port 侧（`camera.debug.control` v2 / ABI 2）**只提供 EL0 无法直接完成的最小特权接口：PTP `op 10` 异步邮箱与零拷贝批量 FD 桥、只读 EL1 寄存器与 DDR 探测、经 20 指令字前像校验的遥控按键/UI 跳转、硬拒 `feature_id >= 24` 的门控执行、以及限定 `<drive>:\FENESTRA\` 的原始卡 I/O 系统调用（写/删/改名均需开发者模式、已挂卡与电量正常；硬保护 `GATE.CFG`、`GATE.NEW`、`S_236BBD.*`）。
- **本插件（EL0 WLM）**拥有全部业务逻辑：FDBG v2/FDBR 编解码与请求 ID 幂等缓存、16 槽日志环、触发器状态、`config[8]`、`probe[256]`、路径白名单（禁穿越、`BACKUP/`、`AUDIT.LOG` 写）、8.3 临时文件、`CRC32`/`SHA-256` 校验、原子替换、`BACKUP/` 分页与过滤、`AUDIT.LOG` 追加、`DIAG_READ/DUMP`、`FLAG_CLEAR` 与 32 KiB 批量传输调度。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01（构建预检通过全部 5 个目标）
- 依赖服务：`service:camera.debug.control` v2（ABI 2，`M6GA-Fenestra` 分支 `feat/z63-debug-control-20261226`）
- 冲突插件：无
- 闪存 / NVM：不写入，不访问 NOR/NAND/NVM；默认关闭

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/debug_bridge.wlm`
- 菜单项：`Debug bridge` 页面（状态查询、启用/停用 USB 调试、模式说明）

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/debug_bridge/tests -v`（通过，2/2：清单/README/无越界校验、`camera.debug.control` v2 ABI 静态断言）
- 构建校验：`python -B scripts/build_plugin.py debug_bridge --compile`（通过，`-Wall -Wextra -Wconversion -Wshadow -Werror` 0 警告，`debug_bridge.wlm` `24,128 B`，SHA-256 `ebff0b4b9de7d4a38d69176126ca036d211ebd4c3139c62a910fcf0010ef6972`，portable EL0，5 目标预检通过）
- 待扩展 Port / 真机验证：完整 `card-port` 链接出包、QEMU 冷启与 USB/IP 联调、真机 PTP 写卡与菜单控制。

## 更新日志

### v0.3.0 (2026-12-26)

- 升级为 **Port 仅提供精简接口（`camera.debug.control` v2 / ABI 2）+ 业务逻辑全下沉 EL0 WLM** 架构。
- 将日志环、触发器、`config[8]`、`probe[256]`、路径策略、SHA-256/CRC32、临时文件、备份/审计、`DIAG_DUMP/READ`、`FLAG_CLEAR` 与批量 FD 调度全部迁入本插件（新增 `src/dbg_sha256.c`）。
- 配套 Port 侧移除 `z63_debug_card_fs.c` 与 `z63_debug_state.c`，调试代码体积从 `29.3 KiB + 4 B BSS` 降至 `11.2 KiB + 0 B BSS`。

### v0.2.0 (2026-12-26)

- 从 `origin/dev-debug-bridge-offload-20261223` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
