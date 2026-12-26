# N-Log 高 ISO 降噪（nlog_nr）

Nikon Z6III C2.01 N-Log 高 ISO 降噪档位、Log 互锁、帧写入判定与退出恢复的 portable WLM 插件，默认关闭。

> [!IMPORTANT]
> 本插件在首次发布前已从主线 Port（`M6GA-Fenestra` v0.4.0-alpha.3 `99d60bb3`）移除，需配合 `thin-all-20261223` 或后续重新合入 `z63.nlog_nr`、`z63.tone`、`z63.log_curve` 服务的 Port 使用。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 编译底座：`M6GA-Fenestra` v0.4.0-alpha.3（ABI 3，`99d60bb3`）
- 运行时依赖：`thin-all-20261223` 或后续重新合入相应服务的 Port
- 依赖服务：`service:z63.tone` v1、`service:z63.log_curve` v1、`service:z63.menu` v1/v2、`service:z63.gate` v1、`service:z63.nlog_nr` v2
- 冲突插件：无
- 闪存 / NVM：不写入；不含固件地址、帧偏移写入、TDNR 表数据或卡 I/O。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/nlog_nr.wlm`
- 默认状态：关闭（`switch.default=false`），关闭时保持原厂降噪路径。
- 菜单位置：设定 -> 扩展功能 -> 视频功能 -> **N-Log 降噪**（`cat_video`，`order: 20`，通过 `z63.menu` v2 开关行与 `z63.gate` 联动）。
- 核心策略（`include/nlog_nr_policy.h` + `src/nlog_nr_policy.c`）：
  - 档位：关(0) / 低(1) / 标准(2) / 高(3)，越界档位一律拒绝。
  - Log 互锁：仅在 N-Log（或 Log 类型未选/不可读）时激活；S-Log3 / Log3G10 保持原厂路径。
  - reason-115 重定向与帧判定：仅针对 H.265 / ProRes 共享 tone 槽生效，不影响 N-RAW / R3D。
  - 应用事务与回滚：写前读取原厂档位，写入后回读校验，失败必回滚；首次应用记录备份，退出时按备份恢复并校验。
- 停用与回滚：退出时尝试恢复首次改动前的原厂降噪档位并注销菜单；也可保持开关关闭或重命名为 `nlog_nr.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py nlog_nr`（通过）
- 编译产物：`python -B scripts/build_plugin.py nlog_nr --compile`（通过，`nlog_nr.wlm` 19,710 B，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/nlog_nr/tests -v`（通过，2/2）
- 真机验证：未验证（需配合含 `z63.nlog_nr` v2、`z63.tone`、`z63.log_curve` 服务的 Port）。

## 更新日志

### v0.1.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` ABI），移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
