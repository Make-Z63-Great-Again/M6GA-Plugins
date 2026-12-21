# photo_enhance

Z6III C2.01 照片增强 portable ABI-1 WLM。插件默认关闭
（`switch.default=false`），`src/module.c` 通过 Port 的
`camera.photo.enhance` v1 接入曝光平滑与长曝暗电流门限，门控和菜单分别
走 `z63.gate` v1、`z63.menu` v1。插件不含固件地址、路由汇编或直接卡 I/O。

## 运行时接线

- 首先打开 `z63.gate` v1；只有 `FX_OK` 且绑定回复匹配
  `FX_BIND_DEVICE/FX_CALL_DEVICE` 才继续。APP_READY 前的
  `FX_INTERRUPTED` 或能力门控返回的 `FX_CAPABILITY` 都限频重试，不报故障。
- `z63.gate GET(26)` 返回 0 时保持停用：不打开 `camera.photo.enhance`，
  不注册菜单，不调用选择或持久化。模块只读取 gate，不调用
  `z63.gate SET/PERSIST` 强制改写开关。
- gate 返回 1 后，异步打开 `z63.menu` v1 与
  `camera.photo.enhance` v1，并读取 16 B `FxZ63PhotoEnhanceStatus`。
  只接受 `menu_allowed/flicker/dark_current/reserved` 为
  `0..1/0..2/0..1/0` 的回复；异常状态触发 RESTORE 并关闭、重新打开服务，
  期间拒绝应用选择。
- `menu_allowed=1` 时注册 catalog feature 26、显示菜单，并把状态打包为
  `flicker | (dark_current << 16)` 以 `FX_INPUT_CHANGE` 派发。菜单注册
  重复、显示陈旧或派发失败时，不进入可写状态。
- `FX_EVENT_ACTION` 的 `event_value` 映射为：0=平滑关闭、1=柔和、
  2=强、3=暗电流标准、4=暗电流扩展。只有 gate 开、状态有效、菜单已显示
  且 `menu_allowed=1` 时才转发为 8 B 的 `SELECT_FLICKER` 或
  `SELECT_DARK_CURRENT`。
- 选择成功后重新读取 STATUS，不凭本地假设更新界面；选择返回
  `FX_STATE/FX_BUSY/FX_IO/FX_INTEGRITY` 等错误时保持 Port 的当前/原厂状态，
  下一轮只以 STATUS 回读为准。Port 负责前像校验、录像忙检查、普通照片
  模式检查、写入回读、失败回滚、`PHOTOENH.CFG` CRC32 持久化与快照恢复。
- 收到 `FX_EVENT_STOP` 时：若 photo 绑定已打开，先 RESTORE（BUSY 有界重试），
  再关闭 photo 绑定、隐藏并注销菜单，最后关闭 menu/gate 绑定并进入静默。
- 观察到 gate 从 1 变为 0 时，隐藏/注销菜单并尝试 RESTORE；之后不再接受
  选择，等待 gate 重新打开。

## 旧版（Fenestra 9085628）与插件接线对照

| 旧版行为 | 当前插件接线 | 结果 |
| --- | --- | --- |
| master + `photo_enhance` 双门控，新功能默认关闭 | `z63.gate GET(26)`；只在返回 1 后打开能力服务 | 保留，默认关闭 |
| 延时曝光平滑 Off/Low/High | action 0/1/2 转 `SELECT_FLICKER(level)`，由 Port 调旧实现 | 实际策略仍是 `9085628` 代码 |
| 长曝暗电流门限 Stock/Extended | action 3/4 转 `SELECT_DARK_CURRENT(level)`，由 Port 调旧实现 | 实际策略仍是 `9085628` 代码 |
| 选择前检查门控、前像、录制忙、普通照片模式 | 全部留在 `camera.photo.enhance` 的 Port 服务内 | 未绕过、未复制写路径 |
| 写后回读、失败恢复、RESTORE 回滚快照 | Port `z63_photo_enhance.c` 调旧 `fx_z63_photo_enhance_*` | 保留，插件不直接写设置 |
| 16 B `PHOTOENH.CFG`（`FXPH1` + levels + zero + CRC32） | Port 旧代码读写；插件不声明 `card.files` | 保留，插件无卡 I/O |
| 照片页两行：文本 3508/3509、行 ID `0x7f48/0x7f49` | `z63.menu` v1 `REGISTER(26)/SHOW/DISPATCH` | **Port 侧缺口，见下** |
| 曝光设置过滤与 LENR 触发 Hook | 仍在 Port 的 `photo_enhance_routes.S` / 旧 C 实现中按 gate 和状态执行 | 保留 |
| 照片色彩/裁切/RAW/ROI/NEF 纯策略 | 策略仍在 `photo_enhance_policy.c`，由自检实际调用并链接进 WLM | 代码入包，本任务不另接菜单 |
| 关闭/卸载回滚 | STOP 时先 RESTORE；gate 变为 0 时也尝试 RESTORE | STOP 可验证；gate-off 受 Port 门控限制 |

## 纯策略与入包检查

`include/photo_enhance_policy.h` 与 `src/photo_enhance_policy.c` 仅依赖
`<stddef.h>`、`<stdint.h>`、`<string.h>`（独立构建为 `fenestra_memory.h`）。
策略包含色彩规范化、裁切/视图映射、RAW/XMP 准入、ROI 范围与复制、
平滑梯度、暗电流门限、配置 CRC32、曝光过滤和 NEF 矩形/CRC 编码。

`module.c` 的 `policy_self_check()` 在首次提交服务请求前调用各策略类别并核对
已知结果，因此链接器 `--gc-sections` 不会把策略代码裁掉。构建产物
`module.elf` 可用 `llvm-nm -S --size-sort` 核对符号；`.wlm` 内各 PT_LOAD
段与 `module.elf` 同地址字节一致后，才能认定这些符号确实在包内。

## Port 接口缺口

`z63.menu` v1 当前只有 `REGISTER(id)/SHOW/UNREGISTER/DISPATCH`，
`c4619d6` 的 Port 菜单渲染器还把 feature 26 排除在 category 行之外，且
`sync_layouts()` 没有调用旧的 `fx_z63_photo_enhance_layout()`。因此插件能
注册并派发 feature 26，但无法只靠 v1 参数给出旧版两行菜单的文本/行描述符，
真机两行菜单仍需要 Port 补回布局或提供菜单 v2 行描述符接口。

另外，`c4619d6` 中：

- `camera.photo.enhance` 在 `gate_allows("photo_enhance")` 为假时直接返回
  `FX_CAPABILITY`；
- gate 关闭路径的 `host_feature_reset` 调 `fx_z63_photo_enhance_reset()`
  而不是 `fx_z63_photo_enhance_rollback()`，会清掉旧快照；
- Z63 C2.01 worker 当前不投递 `FX_EVENT_STOP`，绑定关闭走资源 DETACH，
  而 DETACH 也没有调 rollback。

所以插件侧已实现“观察到关闭/收到 STOP 时先 RESTORE”，但要在 gate 翻转后
或热卸载时保证原厂设置恢复，Port 还必须：在 gate 关闭回滚中调用旧
rollback，或在 photo 绑定 DETACH 前恢复快照；否则插件无法在门控拒绝后
越过服务写原厂设置。未修改 Port，也未用绕过方式补洞。

## 构建与测试

Host 全检：

```powershell
$env:FENESTRA_SDK_DIR = '<c4619d6 exported SDK>'
python -B tests/run_tests.py
```

这会编译运行 `photo_enhance_policy_test.c` 与
`photo_enhance_module_test.c`，并检查清单、默认关闭、无裸地址、无路由汇编、
服务约束及公开导出。模块契约覆盖：APP_READY 前无操作、默认关闭不打开
能力服务、门控后注册/显示/派发、两类选择、服务失败保持当前状态、坏 STATUS
触发 RESTORE/关闭重开、派发陈旧后重建、gate 关闭注销，以及 STOP 的
RESTORE→CLOSE→隐藏/注销→CLOSE 顺序。

portable WLM 由 SDK `build_module.py` 配 LLVM clang/ld.lld 编译，入口 ABI 1，
required `0x310000`，requires `camera.photo.enhance`、`z63.gate`、`z63.menu`。
本次已验证的 `.wlm` 为 18,706 B、4 个段、0 个 relocation，SHA-256
`f3441f54a76570987ae0bc4d30c119aa06c52ad30f1a88d3e077140c6717600f`；
入包字节核对覆盖 48 个策略/数据符号、共 6,647 B（其中
`pe_enhance_cfg_decode` 356 B、`pe_enhance_cfg_encode` 312 B、
`pe_exposure_filter` 292 B、`pe_roi_plane_span` 452 B、
`pe_nef_write_info0b` 356 B）。

## 验收边界

已通过：策略 host 测试、模块异步服务契约、清单/脱敏检查、指定 SDK 下的
AArch64 portable WLM 编译与入包符号核对。
未做：QEMU 冷启、真机菜单/写卡/持久化/RAW/XMP/NEF 验证、关闭后真实原厂
设置恢复与两行菜单显示。失能恢复和两行菜单的剩余前提分别在“Port 接口缺口”
中列明；host 测试不能替代真机验收。
