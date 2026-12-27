# N-RAW/H.265 开放式画幅（opengate）

Nikon Z6III C2.01 N-RAW 4K/6K、ProRes 与 H.265 3:2 Open Gate 格式/档位策略与运行时发布器 portable WLM 插件，默认关闭。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.opengate` v2、`service:z63.menu` v1/v2、`service:z63.gate` v1
- 冲突插件：无（独占 `z63.opengate` 策略绑定）
- 闪存 / NVM：不写入；不含固件地址、指针、卡 I/O 或原生几何/AF/HDR 表。

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/opengate.wlm`
- 默认状态：关闭（`switch.default=false`）。
- 菜单位置：
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频 › Open Gate 3:2`（`cat_video`，`opengate.gate`，ON/OFF 总开关）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `IMENU_BIND` + `PAGE_HOOK(ENTER/EXIT)` 接入 **`视频拍摄菜单 › 画面尺寸/帧频 (0x118)`** 及 **`视频 i 菜单` 画面尺寸条**（与 Port `imenu_strip.c` 对齐），不再在 `0x116` 视频文件类型页另起独立开关行；`0x118` 孪生行徽章待行 ID 核实后补充。
- 模块结构：
  - `include/opengate_policy.h` + `src/opengate_policy.c`：纯策略状态机（plan 选择、几何表同步与回退、N-RAW 头与 dims/sensor 规则、分类器、帧适配与 AF 映射）。
  - `include/opengate_config.h` + `src/opengate_config.c`：紧凑策略表，与 `fenestra_opengate_service.h` 中 `FxZ63OpenGatePolicy` 尺寸严格一致。
  - `src/module.c`：运行时打开 `z63.opengate` v2，读取 `STATUS.revision` 后发布一次 `POLICY`；遇 `FX_STALE` / `FX_BUSY` 重读重试；退出时关闭绑定由 Port 还原 stock 几何。
- 停用与回滚：退出时关闭绑定，空闲态立即还原、录制中延迟到空闲；也可保持开关关闭或重命名为 `opengate.wlm.disabled`。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py opengate`（通过）
- 编译产物：`python -B scripts/build_plugin.py opengate --compile`（通过，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/opengate/tests -v`（设置 `FENESTRA_SDK_DIR` 后通过 3/3，含模拟 Port 启停）
- 真机验证：未验证（需配合含 `z63.opengate` v2 服务的 Port）。

## 更新日志

### 未发布

- [fixed] 发布前检查状态应答，确认策略版本递增后才接受。忙或版本过期时保留绑定并延迟重试。
- [compat] 仅发布 N-RAW 和 ProRes RAW 的候选帧率。6K ProRes RAW 限 25/24p，N-RAW 还需有效的压缩预算。H.265 和 ProRes 422 保持禁用，未完成真机录像验收。

### v0.2.0 (2026-12-26)

- 菜单和策略请求连续编号，停用时等待在途菜单回复。仅在 Port 确认 `nraw_opengate` 开启后发布策略，关闭时释放绑定。缺少该开关的 Port 保持原厂行为，未接入原厂页时菜单由 Port 回退至扩展功能 › 视频。
- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_opengate_service.h`、`include/fenestra_z63_sdk.h` 与 `include/m6ga_menu2_toggle.h`，移除 `../../include` 外部依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
