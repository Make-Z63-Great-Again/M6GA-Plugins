# N-Log 高 ISO 降噪（nlog_nr）

Nikon Z6III C2.01 N-Log 高 ISO 降噪档位、Log 互锁、帧写入判定与退出恢复的 portable WLM 插件，默认关闭。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.tone` v1、`service:z63.log_curve` v1、`service:z63.menu` v1/v2、`service:z63.gate` v1、`service:z63.nlog_nr` v2
- 冲突插件：无
- 闪存 / NVM：不写入；不含固件地址、帧偏移写入、TDNR 表数据或卡 I/O。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/nlog_nr.wlm`
- 默认状态：关闭（`switch.default=false`），关闭时保持原厂降噪路径。
- 菜单位置：
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频 › N-Log 降噪`（`cat_video`，`nlog_nr.gate`，ON/OFF 总开关，对接功能码 `40`/`bit39`，写 `FXGT5`）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `INSERT_ROW` + `COND_PARENT_ROW_EQ(0x30FC | 0x30FF)` 挂载在 **`视频拍摄菜单 › 色调模式 (0x117) › N-Log › N-Log 降噪档位`**（4 档：`关闭` / `低` / `标准` / `高`），按右键进入 `N-Log` 子页后与 `LUT 设置` 共存，不再在 `0x117` 根目录另起漂浮行。
- 核心策略（`include/nlog_nr_policy.h` + `src/nlog_nr_policy.c`）：
  - 档位：关(0) / 低(1) / 标准(2) / 高(3)，越界档位一律拒绝。
  - Log 互锁：仅在曲线、H.265 10-bit 或 ProRes 格式及对应色调均确认为 N-Log 时激活；读取失败、非 N-Log（如 S-Log3 / Log3G10）或不支持的视频格式均不激活，保持原厂路径。
  - reason-115 重定向与帧判定：仅针对 H.265 / ProRes 共享 tone 槽生效，不影响 N-RAW / R3D。
  - 原厂点击路径与事务：原厂 `nlog_nr.level` 档位点击经 Port 请求队列再由插件取回执行；写前读取原厂档位，写入后回读校验，回读失败时尝试恢复备份值，且后续原厂手动选择优先。
- 停用与回滚：退出时尝试恢复首次改动前的原厂降噪档位并注销菜单；也可保持开关关闭或重命名为 `nlog_nr.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py nlog_nr`（通过）
- 编译产物：`python -B scripts/build_plugin.py nlog_nr --compile`（通过，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/nlog_nr/tests -v`（设置 `FENESTRA_SDK_DIR` 后通过 3/3，含模拟 Port 交换及恢复回读）
- 真机验证：未验证（需配合含 `z63.nlog_nr` v2、`z63.tone`、`z63.log_curve` 服务的 Port）。

## 更新日志

### 未发布

- [compat] 仅接受 `item51.nlog_nr` 对应的功能码 40。旧编号、超出范围或格式错误的回复不触发开关读写和业务操作，稍后重新查询。
- [fixed] 收紧上述 Log 互锁条件。仅在曲线、H.265 10-bit 或 ProRes 格式与相应色调均确认是 N-Log 时启用。读取失败、切换色调或离开 Log 时停用，已改档位按备份恢复并回读。独立四档入口和真机效果仍待验收。

### v0.1.0 (2026-12-26)

- 菜单和降噪共用请求序号及开关查询结果，不再依赖固定功能码。停用时等待在途回复，恢复后实际回读，关闭开关后释放业务绑定。缺少 `item51.nlog_nr` 或不支持档位读取的 Port 保持原厂行为。
- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`（对齐 `z63_ext_abi.h` 与 `origin/thin-all-20261223` ABI），移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
