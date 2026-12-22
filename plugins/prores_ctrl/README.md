# prores_ctrl

ProRes 422 档位、writer 策略与 H.265 3:2 录制会话策略的 portable ABI-1 WLM
（0.3.0）。纯业务决策在 `prc_policy.c` / `prc_record_policy.c`，异步状态机与 UI
在 `module.c`；固件地址、原厂 getter/setter、NCTG 指针与回滚原语留在
M6GA-Fenestra Port。

- 插件 ID：`prores_ctrl`（`required=0x370000`，默认关闭 `switch.default=false`）。
- fid：`feature_id=org.m6ga.prores_ctrl`，`switch.id=prores_ctrl`，分组 `video`。
- 服务：依赖 `z63.prores` v2（STATUS / POLICY / APPLY / RESTORE）、
  `camera.video.record_session` v2（STATUS / POLICY）与 `z63.menu` v2（自声明菜单行）；
  不依赖 `z63.gate`。
- 不含固件地址、`*_routes.S`、cave 写入或直接卡 I/O；不强制开启功能开关。

## 菜单落位（2026-12-22）

插件只在相机**原厂「视频拍摄菜单 › 文件类型」页**（`0x116`）出现，不再在「扩展功能」里
放 ProRes 页。做法是用 z63.menu v2 的 `FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE` 声明一行
`prorctl.grade`（CHOICE，4 个选项 = 4 个档位）。这一行是"声明 + 状态镜像"：Port 据此把
`ProRes 422 10位 (MOV)`、`ProRes 422 LT 10位 (MOV)`、`ProRes 422 Proxy 10位 (MOV)` 三行
列在原厂 `ProRes 422 HQ` 行之后，文案取 Port 的原厂文案库；行本身不会被投影到任何分类页。

- 点哪项就固定在哪项：Port 在原厂页的 OK 键回调里同步执行 apply（`fx_z63_prores_menu_apply`，
  规则与本插件 `prc_plan_apply` 一致），再进入原厂色调页；插件随后的 500 ms 状态轮询用
  UPDATE 把 `value` 确认成同一档位。
- 行文案不含"原厂 / 未选 / 已生效"等提示；选项标签只是档位名（`422 HQ` / `422` / `422 LT` /
  `422 Proxy`，Port 限制 ≤12 个 UTF-16 单元，超长会被拒绝注册、原厂页随即不显示追加行）。
- 插件缺失、功能开关关闭、writer 前像不符时，Port 不投影该行，原厂页原样返回。

## 行为与状态机

启用插件依次执行 ProRes OPEN → STATUS → POLICY、record_session OPEN → STATUS →
POLICY，再进入 UI_QUERY → PAGE → CHOICE；绝不自动 APPLY，也不调用录制会话的
BEGIN/STOP，也不改变当前格式或档位。只有用户在插件页面选档后才提交 APPLY，
并立即再取 STATUS 回读 `file_type=4`、`tone<=2` 与目标档位；回读一致才确认并
刷新 UI，不一致则提交 RESTORE 回到进入前的文件类型与 Tone。

- 档位：`422 HQ=0`、`422=1`、`422 LT=2`、`422 Proxy=3`；未知档位拒绝。
- 默认显示：未进入 ProRes 或未捕获快照时读回 HQ；读取始终可用，写权限由
  master、录制状态、快照与 writer 槽位决定。
- 录制中或 writer 路由不可用时选择为只读；重复选择当前档位只刷新 UI，不重复
  APPLY。
- APPLY 返回 BUSY 或 STATUS 暂时 BUSY 时保持状态机可重试，不丢弃捕获状态。
- 停止时先提交 RESTORE（恢复文件类型/Tone、撤销捕获、复位档位并恢复原厂
  writer），收到成功回复后依次 CLOSE 两个绑定；CLOSE 返回 BUSY 时不会假装已停，
  下一 tick 重试，PORT 在 DETACH/PANIC/master-off/录制结束 drain 仍保留原始快照
  回滚兜底。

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

## H.265 3:2 录制会话策略（camera.video.record_session/v2）

插件用 `prc_record_policy_config()` 生成 288 B 配置（含 `expected_revision`
共 292 B 的 `FxZ63RecordPolicySet`）并发布到 `camera.video.record_session` v2；
状态机只查询 STATUS 获取 revision 和回读，不主动 BEGIN/STOP。

- 合法选择：文件类型 2/3、UHD size 2、rate 6..8、movie mode 2；Open Gate
  kind 必须为固定的 H.265 3:2 值；auto 模式允许 stock 预约门按此策略自动进入
  四槽会话。
- 预约形状：stock 5 × `0x9f3400`（可接受 `0x20000` 池头）与 open 4 ×
  `0xbb5600`（必须精确匹配），句柄 tag `0x50`、index < 10。
- writer/几何/码率重写表：
  - pair 表 `{0x0f00, 0x0a00}`；
  - registration 两条描述符重写（`0x7e9000/0xf00/0x870 -> 0x960000/0x500000/0xa00`，
    `0xa8c000/0x1400/0x870 -> 0xc80000/0x640000/0xa00`）；
  - builder 行/尺寸/半尺寸表及 `0x400440 -> 0x400500` 低行分支；
  - stop 参数 `3 -> 2`；6064×3432 -> 6064×4040（选择索引 14、默认索引 3）；
  - rate 行 `0x870 -> 0xa00`（key `1,<=1,2,6..8`）与 NCTG
    `0x08700f00 -> 0x0a000f00`（mode 2、proxy 0）。
- Port 只做策略校验、seqlock 发布、原厂预约/描述符/几何/码率调用与共享
  `FxZ63RecordSession` 字段/lease 维护；插件被关闭、DETACH 或 PANIC 时，空闲
  状态立即丢弃策略，录制中的策略保留到原厂 release hook 结束再丢弃，之后所有
  路由 fail-closed 回 stock 预约（H.265 3:2 需启用本插件）。

## 目录与测试

- `include/prc_policy.h` / `src/prc_policy.c`：纯 C11 策略与 wire 配置生成。
- `include/prc_record_policy.h` / `src/prc_record_policy.c`：录制会话策略与纯
  决策函数（选择、writer/几何/stop/rate/NCTG 重写）。
- `src/module.c`：`fx_sdk_*` 异步服务与 z63.menu v2 状态机。
- `include/prc_menu.h` / `src/menu.c`：原生文件类型页行的纯描述符构造（无服务调用）。
- `plugin.json` / `release.json`：0.3.0、`required=0x370000`、依赖
  `z63.prores`、`camera.video.record_session` 与 `z63.menu`、默认关闭，两处一致。
- `tests/run_tests.py`：验证清单/发布版本与服务一致、无裸地址、无路由汇编，
  编译运行 `prc_policy_test.c`、`prc_record_policy_test.c`、`prores_ctrl_menu_v2_test.c`。
  `tests/prores_ctrl_module_test.c` 仍针对迁移到 z63.menu v2 之前的 Core UI 页面状态机，
  已与 `module.c` 脱节，暂不运行，待按 menu v2 重写。
- 已通过：ProRes policy 251 项、record policy 66 项、menu v2 契约 21 项（原生页位置、
  不在任何分类页、四个档位名、无提示词、卸载即清）；`check_public_export.py` 0 违规。
- Port 侧 `tests/z63_prores_fixture.c::test_menu_apply` 覆盖原厂页点选的四档生效、
  快照为用户原格式、录像中拒绝、写失败回滚、总开关关还原。
- 已用 native-menu 分支的 Fenestra SDK 头编译 `prores_ctrl.wlm`（portable ABI-1，13494 B，
  required 0x370000）；整卡打包、QEMU 冷启与真机验收见该分支报告，本插件单测不代替
  真机成片 FourCC/Tone 回读。

## 停用

保持 `switch.default=false` 或关闭该功能开关；关闭时 Port 丢弃已发布的 ProRes
与记录会话策略并恢复原始快照/原厂 getter，当前格式与已录文件不受影响。
