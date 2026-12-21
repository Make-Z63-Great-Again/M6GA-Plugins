# nraw_tier

N-RAW 档位、码率预算与剩余时长行策略插件（阶段 3 迁移；WLM 入口仍为占位）。

## 来源与边界

- 提取自 M6GA-Fenestra 提交 `9085628` 的 `src/platform/z63_c201/nraw.c`、`nraw.h` 与 `wlm-src/nraw_tier.c`，依据 `M6GA-SPLIT-DESIGN-20261221` §1.2、§2。
- 只迁移纯业务决策：档位到 stock factor 索引的映射（lease 相对映射与原生菜单绝对映射）、6K Open Gate 可用区上限、512 字节对齐的码率预算计算、主/副缓冲几何选择、预算门控决策（直通 / 调用方副本 / 状态记录 / 封顶）、剩余时长 46 行高低码率对缩放、菜单事件与配置恢复、16 次 busy 重试上限及状态解析。
- 固件地址、stock 表与状态的原生读取、请求复制与结果写回、站点 hook/cave、快照回滚原语和全部 `*_routes.S` 留在 Port 服务侧；本插件不含任何固件地址或汇编。

## 目标与依赖

- 机型/固件：Nikon Z6III C2.01。SDK 提交对应 M6GA-Fenestra `9085628`（ABI 1）。
- 容器：沿用阶段 1 脚手架，`kind=portable`、`required=0x310000`（QUERY | FILES | MENU | BINDING）；最低 BOOT/Port 组合待 Port 服务冻结。
- 默认状态：**关闭**（`switch.default=false`）。
- 服务：`z63.nraw.tier` v1（STATUS/SET/CLEAR），`camera.video.codec_nraw`（档位状态与设置），`camera.sensor.window`（传感器窗口状态），`card.files`（配置读写）。
- 配置：`A:/DCIM/100NCZ63/b_nraw.cfg`，20 字节记录，magic `0x4e523236`，`value0` 为档位（仅接受 0..3）。
- 冲突：未声明服务冲突；实际站点占用与 cave 冲突由 Port 服务拒绝。
- 开关：`switch.id=nraw_tier`，`feature_id=org.m6ga.nraw_tier`，分组 `video`。

## 策略模块

`include/nraw_tier_policy.h` + `src/nraw_tier_policy.c`，纯 C11，无 SDK 头、无 I/O、无全局状态：

- 码率预算：stock factor 表 `10,20,30,40,50,60,70,15,25`（十分之一 bit/px，索引 0..8）；预算为 `factor * width * height / 80` 向上按 512 字节对齐；6K Open Gate 可用区为 `6,753,792` 字节（6060x4040 下索引 8 得 7,650,816 字节，索引 1 得 6,120,960 字节）。
- 6K Open Gate 识别：行数等于 4040 且宽度在 4000..6064；任何超过可用区的计划索引封顶为索引 1（Fine / 2.0 bit/px），并由调用方记录 `capped`。
- Lease 映射：Fine 把 stock High（2）降到 1；Basic 把 stock Normal（7）降到 0；High 在 6K Open Gate 把 2 升到 8 后受上限封顶；非 NRAW 类型或越界档位原样直通。
- 原生菜单绝对映射：Basic→0、Fine→1、Normal→7、High→2（6K Open Gate 上 High→8 后封顶）；非 NRAW、零尺寸或无效档位返回 `NRAW_TIER_NONE` 并直通。
- 预算门控：主开关关闭、非 NRAW 类型、档位未激活且未启用 Open Gate、或菜单模式下无主/副缓冲时直通；Open Gate 激活时即使未选档位，6K 尺寸仍执行安全上限；仅当索引被降低时要求 Port 给 stock 传每次调用独立的请求副本；档位激活或索引变化时更新状态记录。
- 剩余时长行：46 行，0..22 与 23..45 组成 stock High/Normal 对；前 23 行以基础索引 2、后 23 行以基础索引 7 计算档位；仅 MovieFileType 6 参与，按 `norm + (high - norm) * (factor - 15) / 15` 线性缩放；其他文件类型、越界/畸形行与关闭状态一律原样返回。
- 菜单与配置：档位标签为基础/精细/标准/高画质；显示档位越界钳到 0；录制只读时拒绝改档；配置仅在已加载、已存档位有效、与当前档位不同且可写时恢复。原 `wlm-src/nraw_tier.c` 的 `submit_tier()` 每次重提交都会清零 `retries`，导致 busy 重试上限失效；本策略的 `nraw_tier_retry_busy()` 要求调用方跨重提交保存计数，最多重试 16 次。
- 状态解析：`camera.video.codec_nraw` 状态至少 72 字节（revision/readable/writable/observed_tier），`camera.sensor.window` 状态至少 28 字节（revision/writable/x/y/w/h/applied），按小端读取。

## 验收与停用

- 主机测试：`python3 -B tests/run_tests.py`（编译并运行 `tests/nraw_tier_policy_test.c`）与 `python3 -B tools/check_public_export.py`。
- 已通过：主机侧 33 项检查全部通过，其中 `nraw_tier` 策略用例 176/176；`plugin.json` 默认关闭、无裸地址、无 `*_routes.S`；`check_public_export.py` 0 违规。
- 未做：WLM 编译与真实模块接线（`src/module.c` 为占位）、QEMU、真机菜单/N-RAW 录制与回放验收；本仓库不写卡、不写 Flash/NVM。
- 停用：保持开关关闭，或将 `nraw_tier.wlm` 按框架约定重命名为 `.wlm.disabled`。
