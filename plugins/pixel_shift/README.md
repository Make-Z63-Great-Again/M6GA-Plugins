# pixel_shift

Nikon Z6III C2.01 像素变化合成 WLM 插件（默认关闭）。插件拥有帧组、选择掩码、
策略、菜单值、扫描排序和合并事务元数据；Port 只保留特权侧薄服务与原厂调用桩。

## 来源与现状

文档批次 A2/A5 由 M6GA-Fenestra `5f7fa5b` 线迁出：

- `nefx_merge_core.c/.h` → `src/nefx_merge_core.c`、`include/nefx_merge_core.h`。
- `pixel_shift.c/.h` 的组/选择/状态机 → `src/module.c` 与
  `src/pixel_shift_policy.c`；Port 不再保存组档、选择掩码或菜单文案。
- `pixel_shift_file.c/.h` 的 `FNX1` 临时文件事务 → `src/pixel_shift_file.c`，
  只通过回调操作，不含任何卡地址或 Port 符号。
- `pixel_shift_menu.c/.h` 的菜单行值/动作规则 → `src/pixel_shift_menu.c`，
  通过 `z63.menu` 发布，不含原生页面指针。

Port 仅保留 `camera.photo.pixel_shift/v2` 薄服务：分页目录扫描游标、插件提交的
scan index 列表、每次最多一个 `FX_Z63_PIXEL_SHIFT_STEP_PIXELS` 的 runner 钩子、
单调完成序号，以及 aarch64 下 `0x301` 打开/写/关闭/重命名/删除的文件调用桩。
这些块需要 EL1 地址、目录句柄或原厂卡调用，不能交给 EL0。

## 运行时接线

1. 打开 `z63.gate/v1`，`GET(25)` 成功后才视为 APP_READY；再打开
   `z63.menu/v1` 并注册/显示 feature 25。门控默认关闭时只轮询 gate，不打开
   `camera.photo.pixel_shift`、不碰目录或卡。
2. 门控开启后打开 `camera.photo.pixel_shift/v2`，先 `SCAN_BEGIN`，再按每次
   最多 16 个目录项的节拍调用 `SCAN_NEXT`，长扫描会跨多次调用完成。
   `SCAN_BEGIN.preferred_raw` 由插件通过 `pxs_preferred_group` 映射为
   4/8/16/32 初始档位；扫描结果由插件排序后保存排序名次到原始 scan index 的
   映射。
3. 每次选择变化都调用 `SELECT`，请求里携带排序后的原始 scan index 列表；
   `count=0` 清空 Port 侧临时选择。组循环、勾选、清空、合并预检均由
   `pixel_shift_policy.c` 决定，Port 不解释事件值。
4. 合并预检要求 `selected==group_size`、非 busy 且 `runner_present=1`；
   满足后调用 `RUN`，随后每个模块周期只调用一次 `STEP`。Port 的 runner 每次
   最多处理 `FX_Z63_PIXEL_SHIFT_STEP_PIXELS` 像素并以 `FX_BUSY`/`FX_OK` 返回；
   长任务不会占住一个服务调用。
5. 完成通知由 `STATUS/STEP` 回复中的 `completion_sequence` 递增表示；插件在
   序号变化时通过 `pxs_merge_state` 归并 DONE/CANCELLED/FAILED，并刷新菜单。
   没有 runner 时插件只报 bit 30 能力缺口，不伪称已执行合并。
6. `SCAN_END` 关闭未完成的目录游标。`FX_EVENT_STOP` 依次取消/清空 Port 选择、
   清除并持久化 gate、恢复 stock 菜单、隐藏/注销菜单并关闭三个绑定；未启用时
   卸载不写 gate、不写卡。

### 动作编码（`FX_EVENT_ACTION.event_value`）

| 值 | 动作 |
| ---: | --- |
| 1 | 帧组循环 4→8→16→32→4（同时清空勾选） |
| 2 | 清空勾选 |
| 3 | 合并预检；有 runner 时 `RUN`/分片 `STEP`，无 runner 时报告能力缺口 |
| 4 | 重扫 `A:\DCIM`（`SCAN_BEGIN` 重新开始分页扫描） |
| 16..47 | 勾选/取消排序后第 0..31 帧；Port 收到对应的原始 scan index |

菜单值布局仍为：低字节帧组，随后已选数、帧数、合并状态、allowed、busy、
bit 30 缺少 runner。原厂菜单值 = 4。

## 验证

- `tests/nefx_merge_core_test.c`：4/8/16/32 张、14/16-bit、RGB、提交回滚、
  取消与参数拒绝。
- `tests/pixel_shift_module_contract_test.c`：默认关闭、APP_READY 顺序、分页扫描、
  排序/原始索引映射、每次至多一个 STEP、完成序号、能力缺口、重扫、门禁关闭、
  卸载恢复和关闭态卸载不写卡。
- `tests/pixel_shift_flow_test.c`：插件侧选择策略 + `FNX1` 临时文件 sink +
  `nefx_merge_run` 的宿主合并输出、覆盖拒绝与重命名失败回滚。
- `FENESTRA_SDK_DIR=<exported-sdk> python -B tests/run_tests.py`：清单/默认关闭/
  无裸地址/无路由汇编/全部宿主测试与 `check_public_export.py`。

宿主和契约测试不等于 QEMU 或真机验收。真机版当前若无原生 NEF 解码 runner，
合并预检会保持 `FX_CAPABILITY`；真机应看 `DIAG.TXT` 的 `port_attach`、
`app_ready`、feature 25 `z63.gate`、`z63.menu` 注册/派发和 `STATUS` 的
`runner_present`/`merge_state`/`completion_sequence`。`FNX1` 是本项目流式容器，
不宣称与 Nikon/NX Studio `.NEFX` 兼容。
