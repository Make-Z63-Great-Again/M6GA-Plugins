# prores_ctrl

ProRes 422 档位与 writer 策略的 portable ABI-1 WLM（0.2.0）。纯业务决策在
`prc_policy.c`，异步状态机与 UI 在 `module.c`；固件地址、原厂 getter/setter、
NCTG 指针与回滚原语留在 M6GA-Fenestra Port。

- 插件 ID：`prores_ctrl`（`required=0x370000`，默认关闭 `switch.default=false`）。
- fid：`feature_id=org.m6ga.prores_ctrl`，`switch.id=prores_ctrl`，分组 `video`。
- 服务：仅依赖 `z63.prores` v2（STATUS / POLICY / APPLY / RESTORE）与 Core UI
  服务；不再依赖 `z63.menu` 或 `z63.gate`。
- 不含固件地址、`*_routes.S`、cave 写入或直接卡 I/O；不强制开启功能开关。

## 行为与状态机

启用插件只执行 OPEN → STATUS → POLICY → UI_QUERY → PAGE → CHOICE，绝不自动
APPLY，也不改变当前格式或档位。只有用户在插件页面选档后才提交 APPLY，并立即
再取 STATUS 回读 `file_type=4`、`tone<=2` 与目标档位；回读一致才确认并刷新
UI，不一致则提交 RESTORE 回到进入前的文件类型与 Tone。

- 档位：`422 HQ=0`、`422=1`、`422 LT=2`、`422 Proxy=3`；未知档位拒绝。
- 默认显示：未进入 ProRes 或未捕获快照时读回 HQ；读取始终可用，写权限由
  master、录制状态、快照与 writer 槽位决定。
- 录制中或 writer 路由不可用时选择为只读；重复选择当前档位
  只刷新 UI，不重复 APPLY。
- APPLY 返回 BUSY 或 STATUS 暂时 BUSY 时保持状态机可重试，不丢弃捕获状态。
- 停止时先提交 RESTORE（恢复文件类型/Tone、撤销捕获、复位档位并恢复原厂
  writer），收到成功回复后再 CLOSE；CLOSE 返回 BUSY 时不会假装已停，下一 tick
  重试，PORT 在 DETACH/PANIC/master-off/录制结束 drain 仍保留原始快照回滚兜底。

## 发布给 Port 的策略（z63.prores/v2）

插件用 `prc_policy_config()` 生成无指针的 `FxZ63ProResPolicySet`（含
`expected_revision` 共 288 B）并一次发布；之后只发标量指令，Port 不再保存档位
表、名称表、FourCC 表或码率表。

- 文件类型：ProRes 422 = 4，`file_type_max=15`，`tone_max=2`。
- writer 模板：总长 86 B，`name_len` 偏移 50，名称偏移 51，容量 31 B；四个档位
  的 FourCC 尾字节与名称：
  `apch` / `Apple ProRes 422 HQ`（19 B）、`apcn` / `Apple ProRes 422`（16 B）、
  `apcs` / `Apple ProRes 422 LT`（19 B）、`apco` / `Apple ProRes 422 Proxy`（22 B）。
- FourCC 折叠：`apcn/apcs/apco` 读回统一折到 `apch`；type 门只把 stock 0 改写为
  档位值 1..3；NCTG 门只在 HQ + 文件类型 4 + class 0 + guard 0 时把 class 写 1。
- 剩余时长行：沿用 stock 12 行 × 3 字码率表，匹配后按分子 220/147/102/45、
  分母 220 缩放并圆整到 `1<<20` 单位；HQ、非 ProRes、未知行与 inactive writer
  一律原样返回。Open Gate 行倍数仍由 Port `opengate.c` 原逻辑叠加，本插件与
  本次拆分均未改 `opengate.c`，ProRes 422/RAW 的 Open Gate 行为保持不变。

## 目录与测试

- `include/prc_policy.h` / `src/prc_policy.c`：纯 C11 策略与 wire 配置生成。
- `src/module.c`：`fx_sdk_*` 异步服务与 `FxUiControl` 页面状态机。
- `plugin.json` / `release.json`：0.2.0、`required=0x370000`、唯一依赖
  `z63.prores`、默认关闭，两处一致。
- `tests/run_tests.py`：验证清单/发布版本与服务一致、无裸地址、无路由汇编，
  编译运行 `prc_policy_test.c` 与（设置 `FENESTRA_SDK_DIR` 时）
  `prores_ctrl_module_test.c`。
- 已通过：policy 304 项检查；module 816 项检查（启动不自动 APPLY、422/Proxy
  切换与回读、回读不一致 RESTORE、录制/外部 writer 只读、STOP 先恢复后关闭、
  CLOSE BUSY 重试、已停后不再发请求）；`check_public_export.py` 0 违规。
- 已用当前 Fenestra SDK 头编译 `prores_ctrl.wlm`（portable ABI-1，11187 B，
  required 0x370000）；整卡打包、QEMU 冷启与真机验收由 split-integration
  合批验证，本插件单测不代替真机成片 FourCC/Tone 回读与 Open Gate 实拍。

## 停用

保持 `switch.default=false` 或关闭该功能开关；关闭时 Port 丢弃发布的策略并
恢复原始快照/原厂 NCTG getter，当前格式与已录文件不受影响。
