# pixel_shift

Nikon Z6III C2.01 像素变化合成 WLM 插件（默认关闭）。`src/module.c` 通过
Port 的 `camera.photo.pixel_shift/v1`、`z63.gate/v1`、`z63.menu/v1` 驱动提取出的
选择与元数据策略；目录枚举、NEF 解码、合并算术、卡写入、快照与回滚留在 Port。

## 来源与边界

策略提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/pixel_shift.c`、`pixel_shift.h`、
`pixel_shift_file.c` 与 `pixel_shift_menu.c`，依据
`M6GA-SPLIT-DESIGN-20261221` §1.2、§2。接口核对自 M6GA-Fenestra `c4619d6`
的 `include/fenestra_z63_sdk.h` 与 `docs/z63-sdk-services.md`。

本目录不含裸固件地址、`*_routes.S`、直接卡接口、Flash/NOR/NVM 写入或
原生页面指针；所有运行时读写都经 SDK 服务句柄。

## 运行时接线

- 会话按 owner/generation 重置。异步顺序为 `z63.gate OPEN` → `GET(25)` →
  `z63.menu OPEN` → `REGISTER(25)` → `SHOW(handle, 1)`；第一次
  `GET(25)` 成功才视为 APP_READY，之前不碰 `camera.photo.pixel_shift`、
  不注册菜单、不做卡 I/O。打开或查询失败按调用节拍重试，不报故障。
- 默认关闭：`gate GET(25)==0` 时只轮询门控，不打开 Pixel-shift 绑定、不读写
  选择状态、不派发策略值。`camera.photo.pixel_shift` 在 Port 侧也受
  `pixel_shift_merge` 门控，关闭时开放绑定会返回 `FX_CAPABILITY`。
- 每次 `gate GET(25)==1` 且绑定未打开时异步打开
  `camera.photo.pixel_shift/v1`，随后读 36 字节 `FxZ63PixelShiftStatus`。
  状态按 `pixel_shift_policy.c` 校验：`allowed/busy` 为 0/1、帧组为
  4/8/16/32、帧数 ≤ 32、勾选数 ≤ 帧数、合并状态 ∈ 0..4；任何字段非法、
  回复长度不是 36 B 或服务返回错误时，清空本地策略状态、回到原厂菜单值
  并仅保留门控轮询，不写选择状态。
- 用户动作用 `FX_EVENT_ACTION` 的 `event_value` 传入，先刷新 STATUS，再由
  策略判断可编辑性后调用对应服务；每个事务用回复后的 STATUS 核对结果，
  不一致即 fail-closed 回原厂值。
- 观察到门控从开变关：关闭 Pixel-shift 绑定、丢弃本地掩码并派发原厂菜单值。
  Port 在门控关闭/恢复默认时会执行自身的 `pixel_shift` rollback。
- 收到 `FX_EVENT_STOP`：若曾启用，按策略把帧组循环回 4、`CLEAR` 清空勾选，
  再 `gate SET(25, 0)`；门控确实被清除且已有成功 `GET` 时才
  `gate PERSIST`（唯一的卡持久化路径，APP_READY 前绝不调用），随后派发原厂
  菜单值、隐藏并注销菜单，最后依次关闭 Pixel-shift / gate / menu 绑定并静止。
  从未启用时卸载不写 gate、不写卡。
- 菜单行显示值用 `z63.menu DISPATCH(FX_INPUT_CHANGE, value)` 下发：
  bit 0..7 帧组（4/8/16/32）、bit 8..15 已选帧数、bit 16..23 帧总数、
  bit 24..27 合并状态、bit 28 allowed、bit 29 busy、bit 30
  “合并需要未暴露的 RUN 能力”。原厂菜单值 = `4`。

### 动作编码（`FX_EVENT_ACTION.event_value`）

| 值 | 动作 | 调用的服务 |
| ---: | --- | --- |
| 1 | 帧组循环 4→8→16→32→4（同时清空勾选） | `CYCLE_SIZE` → `STATUS` 核对 |
| 2 | 清空勾选 | `CLEAR` → `STATUS` 核对 |
| 3 | 合并预检（只报告能力缺口） | 不调用服务；`pxs_run_preflight(..., runner_present=0)` |
| 16..47 | 勾选/取消第 0..31 帧 | `TOGGLE(index)` → `STATUS` 核对 |
| 其它 | 忽略 | 不调用服务 |

## 与卡上旧版（9085628）逐项对照

| 旧版行为 | 新版接线 | 说明 / 未搬原因 |
| --- | --- | --- |
| `pixel_shift_merge` 功能门控 + item51 总开关；默认关闭；关闭回调 `fx_z63_pixel_shift_reset` 把帧组复位到 4、掩码清 0、取消在途合并 | `gate GET(25)` 建立 APP_READY；关闭时只用 `pxs_allowed`/`pxs_editable` 判定，不碰选择状态；卸载时若启用则 `CYCLE_SIZE` 回到 4、`CLEAR`、`gate SET 0`、`PERSIST` | 服务表没有 CANCEL/清空帧列表操作；在途合并的取消与帧列表清空仍由 Port 的 gate rollback 负责 |
| 帧组循环 4→8→16→32→4，同时清空勾选；`allowed && !busy` 才可编辑 | 动作 1：先 STATUS，`pxs_cycle_group` 通过后调 `CYCLE_SIZE`，再以 STATUS 核对新帧组与勾选 0 | 一致；校验失败或服务返回 `FX_BUSY`/错误时不提交 |
| 勾选/取消帧：`index < frame_count && index < 32`，掩码 XOR 对应位 | 动作 16..47：先 STATUS，`pxs_toggle_frame` 通过后调 `TOGGLE(index)`，再以 STATUS 核对已选数变化 | `STATUS` 只暴露已选数量、不暴露掩码；本地掩码与计数一致时做精确预测，外部菜单改动导致不一致时标记未知，只校验可编辑性与帧号，权威状态仍在 Port |
| `CLEAR` 只清掩码；旧菜单没有单独“清空”行 | 动作 2 提供显式清空；卸载恢复也调用 `CLEAR` | 保留 API 语义并用于恢复原状 |
| `A:\DCIM` 两层扫描最多 32 个 `.NEF`、按路径排序、读 `0x02000601` 偏好映射 0..3→4/8/16/32 后设初始帧组 | 帧列表、帧总数、当前帧组全部取自 `STATUS`；偏好映射保留在 `pxs_preferred_group` 并做自检 | 服务表没有目录枚举、原厂设置读取或扫描操作；不伪装成已迁移。`RESCAN` 需要 Port 服务后才能接 |
| 合并前校验 `selected == group_size`、空闲且有 runner；成功/取消/失败写 `last_result`/`merge_state`/进度；无 runner 时 `last_result=FX_CAPABILITY`、`merge_state=FAILED` | 动作 3 只做 `pxs_run_preflight(allowed, group, mask, frames, busy, runner_present=0)`；结果为 CAPABILITY 时在菜单值置 bit 30；合并状态/进度从 STATUS 读取并校验 | Port 的 `camera.photo.pixel_shift/v1` 明确未导出 `RUN`、选择掩码与 runner 状态，插件不能执行合并或改写 `last_result`。需 Port 增加 `RUN`/掩码查询后才可能完全一致；见“已知缺口” |
| `.NEF` 筛选、`_MERGED.NEFX` 命名、NEFX v1 64 B 头、CRC32、`.TMP` 重命名/失败清理、拒绝覆盖成品、原片只读 | 路径/排序/头字段/sink 约束全部留在 `pixel_shift_policy.c`，模块启动时 `policy_self_check()` 实际调用并核对，保证链接进 .wlm | 文件读取、解码、合并与写卡原语留在 Port；当前服务表未冻结目录/文件/合并接口，WLM 不做任何卡 I/O |
| 原生润饰页插入行、组页/32 帧页、动态 UTF-16 文案、关闭时恢复原厂页 | `z63.menu REGISTER(25)` 注册 catalog 行、`SHOW` 显示、`DISPATCH` 下发打包状态、关闭时隐藏并 `UNREGISTER` | 原生页面/指针/文案由 Port 的菜单服务渲染；插件只持有不透明行句柄。旧版原生两页的行交互映射为上述 `event_value` |
| `0x040E0009` 完成事件只读核对、未安装自动合并 hook | 不搬 | 属于 Port 的固件事件原语；服务表无完成事件操作，插件只校验 STATUS 中的 `merge_state`/`last_result` |
| 重启后旧版状态槽清空、合并中 busy 保护 | 通过 `STATUS.busy` 拒绝编辑与合并预检；`pxs_on_complete_state`/`pxs_reset_state` 保留在自检中 | Port 原子状态槽与合并 worker 仍留 Port |

### 已知缺口

1. `camera.photo.pixel_shift/v1` 不含 `RUN`：WLM 能在真实 Port 上完成帧组切换、
   逐帧勾选、清空与状态校验，但不能触发 `_MERGED.NEFX` 合并，也不能写回
   `last_result`/`merge_state`。需要 Port 增加无地址的 `RUN`（或 owner 化合并）
   与帧选择掩码只读字段。
2. 目录扫描/重扫与原厂帧组偏好应用没有对应服务操作；当前初始帧组沿用 Port
   的 `STATUS.group_size`。
3. 合并完成事件（旧版 `0x040E0009` 只读核对）未作为服务导出，插件不自行挂钩。

## 清单与入口

- 插件 ID：`pixel_shift`；版本：`0.1.0`；入口：`src/module.c`。
- 所需服务：`camera.photo.pixel_shift`、`z63.gate`、`z63.menu`（均 v1）。
- 门控 catalog id：25（`pixel_shift_merge`，默认关闭）；菜单注册 id 同为 25。
- 目标：Nikon Z6III C2.01；策略来源固定在 M6GA-Fenestra `9085628`。
- 停用方式：保持 `switch.default=false`，不安装或将 `pixel_shift.wlm`
  重命名为 `.wlm.disabled`。

## 构建与符号核对

使用导出 SDK（含 `build_module.py`、`include`、`src/memory.c`）与 LLVM：

```powershell
$env:PYTHONUTF8 = '1'
$env:FENESTRA_SDK_DIR = '<exported-sdk>'
$py = '<python>'
& $py -B "$env:FENESTRA_SDK_DIR/build_module.py" plugins/pixel_shift/src/module.c `
  --id pixel_shift --version 0.1.0 --portable `
  --required 0x310000 --optional 0x0 `
  --feature-id org.m6ga.pixel_shift `
  --requires service:camera.photo.pixel_shift --requires service:z63.gate `
  --requires service:z63.menu `
  --include-dir plugins/pixel_shift/include `
  --source plugins/pixel_shift/src/pixel_shift_policy.c `
  --clang '<llvm>/clang.exe' --lld '<llvm>/ld.lld.exe' `
  --emit-manifest --output-dir build/pixel_shift
```

`.wlm` 是去掉节头的加载段容器（`FENESTRA` 头部之后是段表与段原始字节），本身
不保留 ELF 符号表；同一次链接同时产出 `module.elf` 与 `.wlm`。先对
`module.elf` 查策略符号与大小：

```powershell
& '<llvm>/llvm-nm.exe' -S --size-sort build/pixel_shift/module.elf |
  Select-String ' pxs_'
```

再把 `module.elf` 的 PT_LOAD 段与 `.wlm` 头部的段表逐段比对：`.wlm` 的
`header_bytes` 起 `segment_count × 24` 字节为 `(address, position, filesz,
memsz, permissions, alignment)`；每个 `pxs_*` 符号 `(address, size)` 落在某个
段内时，`ELF[段offset + address - 段vaddr .. +size]` 必须与
`wlm[position + address - 段vaddr .. +size]` 逐字节相等。本次构建
（`module.elf` 20448 B、`pixel_shift.wlm` 15365 B）核对到 29 个 `pxs_*`
符号、合计 3264 字节机器码，均与 `.wlm` 段内字节一致。

`module.c` 的 `policy_self_check()` 在首次进入模块时按策略实际调用这些函数；
任一路径/NEFX/sink 约束与 Port 契约不一致会返回 `FX_INTEGRITY` 并停止工作。
符号存在只证明策略被链接，不等于 QEMU 或真机验收。

## 验证

- `FENESTRA_SDK_DIR=<exported-sdk> python -B tests/run_tests.py`：清单/默认关闭/
  无裸地址/无路由汇编、`tests/pixel_shift_policy_test.c`（207 项策略断言）、
  `tests/pixel_shift_module_contract_test.c`（172 项服务契约检查）与
  `check_public_export.py`（0 违规）。
- 主机服务契约覆盖：APP_READY 前不触卡、默认关闭不调 Pixel 服务/不派发、
  异步重试、菜单注册/显示/注销、帧组循环/勾选/清空/忙碌拒绝、错误与截断状态
  fail-closed、合并能力缺口报告、卸载恢复原厂帧组/勾选/门控并持久化、关闭态
  卸载不写卡。
- 未做：QEMU 冷启动、真机菜单/合并/写卡与热卸载验收；真机验收时应查看
  `DIAG.TXT` 中 `z63.gate`（feature 25）、`z63.menu`（注册/派发）、
  `camera.photo.pixel_shift` STATUS 及合并 `last_result/merge_state` 字段。
