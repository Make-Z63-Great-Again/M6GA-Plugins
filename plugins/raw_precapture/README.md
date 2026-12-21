# raw_precapture

Nikon Z6III C2.01 C15/C30/C60/C120 HE/HE★ RAW 预拍 portable WLM 模块
（默认关闭；策略留驻 `.wlm`，运行时经 `z63.gate` / `z63.raw.precapture` 接线）。

## 来源与边界

- 提取自 M6GA-Fenestra 提交 `9085628` 的
  `src/platform/z63_c201/raw_precapture.c`、`raw_precapture.h` 与
  `precapture_ring.h`，依据 `M6GA-SPLIT-DESIGN-20261221` §1.2、§2。
- 只迁移可在主机独立验证的纯业务决策：释放档/压缩/画质选择、原厂 HSFC
  谓词与强制组合门、退出高速连拍后的组合恢复判定、UI 有效画质 `0x2403`
  镜像、RAW 帧元数据与 HE strip 几何/长度/负载校验、mark 临时改写决策、
  keep/restore/fill 准入与回填描述符、JPEG 预览复制校验，以及 8 槽
  HE strip 保活账本。
- 固件地址、原厂对象/设置读取、请求与帧对象指针校验、内存屏障、临时模式
  写回/CAS、strip 释放调用、站点 hook/cave 和全部 `*_routes.S` 留在 Port
  钩子侧；业务选择、HSFC/组合/有效画质判定和策略参数在本模块中计算，经
  `z63.raw.precapture CONFIGURE` 发布。本插件不含任何固件地址、汇编、卡 I/O、
  Flash/NVM 写入或锁等待。

## 目标与依赖

- 机型/固件：Nikon Z6III C2.01。SDK 提交对应 M6GA-Fenestra `9085628`
  （ABI 1）。
- 容器：沿用阶段 1 脚手架，`kind=portable`、`required=0x310000`
  （QUERY | FILES | MENU | BINDING）；最低 BOOT/Port 组合待 Port 服务冻结。
- 默认状态：**关闭**（`switch.default=false`）。原功能不新增 Fenestra 菜单行，
  只读取原生释放模式、画质、RAW 记录压缩、JPEG 档位与星标设置。
- 依赖服务：
  - `z63.raw.precapture`：`SNAPSHOT` 读取标量输入，插件计算后
    `CONFIGURE` 发布钩子计划，`STATUS` 核验 Port 实际值与账本计数；Port 侧
    只保留原厂调用、帧/strip 安全校验和同步钩子。
  - `z63.gate`：Fenestra 总开关、主开关与 `raw_precapture` feature gate 查询。
- 配置：本模块不写配置、菜单或卡文件；停用方式为保持开关关闭或按框架约定
  将 WLM 重命名为 `.wlm.disabled`。

## 策略模块

`include/raw_pc_ring.h` + `src/raw_pc_ring.c` 与
`include/raw_pc_policy.h` + `src/raw_pc_policy.c`，纯 C11，无 SDK 头、
无裸地址、无 I/O、无全局状态：

- 账本：8 槽 `raw_pc_ring_t`，记录 `used/rejected/admitted/kept/published/
  refused/last_refused`。`pin` 对空句柄或空账本返回 INVALID、重复返回
  DUPLICATE（不改 tag/计数）、满槽返回 FULL 并累加 `rejected`（调用方必须
  回落到原厂释放，不泄漏）；`unpin` 恰好一次并返回 strip；诊断计数饱和到
  `UINT32_MAX`。`admitted/kept/published/refused` 由显式 note 函数更新。
- 选择与 HSFC：释放档只接受 3..6（C30=3、C120=4、C60=5、C15=6），压缩只
  接受 HE★=3 与 HE=4；画质 RAW+JPEG=0 / RAW=1 映射为同值 frame mode，
  JPEG=3、无损与其他档位直通。原厂 HSFC 谓词为
  `hdr(0x2100)==1 && raw_lossless(0x208c)==0 && release∈3..6`；Port 在
  总开关与 feature gate 同时允许且命中 HE/HE★ 时返回 0 以放开 RAW 选择。
  强制组合门 `raw_pc_combo(hsfc, candidate)` 在 HSFC 有效时强制 3；
  `raw_pc_exit_restore_needed(release, effective)` 仅当释放档离开 3..6 且
  当前组合非 3 时需要恢复原厂 JPEG-only。
- RAW+JPEG 档位与星标：`raw_pc_combo_enabled()` 仅在总开关+feature gate
  允许、释放档 3..6、shadow 画质类型 0（RAW+JPEG）、压缩 3/4、JPEG 档位
  ≤2、星标 ≤1 时返回 1，使原厂档位/星标回调保留栈上输入。
- UI 有效画质：`raw_pc_display_quality()` 镜像原厂非 HSFC 生产者：
  RAW→3、RAW+JPEG→档位 0..2、JPEG→5+档位；无效类型、档位 >2、关闭或
  不在准入窗口返回 `RAW_PC_DISPLAY_NONE`。`raw_pc_quality_read()` 替换
  `0x2403`；`raw_pc_quality_batch()` 仅在原厂批量读取成功、返回有效显示值
  时扫描前 8 个键并替换首个 `0x2403`。
- 帧与 strip 校验：帧元数据要求 kind=3、mode=JPEG(3)、write=0，请求/元
  数据序列号非零且相等，id 表 1..4 组、每组 ≤2 项且低 4 位为 2 才算含
  RAW 成员；标记帧要求上述元数据且含 RAW。HE strip 要求格式对 `3/5`、
  尺寸非零且 `width≤6064`、`height≤4040`、编码长度非零且
  `bytes≤min(w*h*3/8, 6064*4040*3/8=9186960)`、payload 非零且 512 字节
  对齐并在 Port 窗口内。失败时返回 0 与拒绝码 1..6（帧对象、strip 地址、
  格式、尺寸、长度、payload）；Port 在头不可达时填 2。
- 准入与生命周期：`raw_pc_admit_plan()` 关闭或未选中 RAW 时直通且不计拒绝；
  选中但帧/strip 校验失败时设置 `refuse_reason` 供账本记录。被准入帧仅在
  观测 mode 为 JPEG(3) 时临时改为 0/1，由 Port 调用原厂 mark 后恢复 3；
  原厂产出含 RAW id 后计 `admitted`。`raw_pc_keep_plan()` 仅在 strip/slot
  非零、帧已标记且帧 strip 匹配时 pin，OK/DUPLICATE 才跳过原厂释放并计
  `kept`；满账本或 Port 状态缺失回落原厂释放。restore 只把 slot 写回空的
  `R+0x6c0`，pin 保持给 fill。fill 仅在 entry 工作模式/描述符指针、Y 指针、
  帧标记、描述符为空、strip 仍有效且账本仍持有该 strip 时发布 RAW 描述符
  （格式对、dims、payload、实际长度），随后校验三个 JPEG 预览描述符并复制。
  发布完成后 `raw_pc_fill_complete()` 累加 `published` 并注销 pin，所有权
  交还原厂作业收尾。
- 源实现修正：原 `pc_fill()` 在 RAW 描述符已发布后，若 entry 的三个预览
  指针不匹配会提前返回而不注销 pin；本策略把发布完成后的注销独立为
  `raw_pc_fill_complete()`，Port 在发布后统一调用，避免遗留 pin。
- 开关中途关闭：已标记帧的 keep/restore/fill 决策不依赖 `control_on`，只有
  新帧准入与 HSFC/画质显示依赖；与源实现一致。

## 入口与构建

- 入口：`src/module.c` 导出 `fenestra_module_entry`，经 `FxModuleServices`
  读取快照、计算策略、发布计划并按现任策略核验状态；默认关闭，卸载时清 gate
  并在就绪后持久化。
- 构建：使用 `FENESTRA_SDK_DIR/host/build_sdk_module.py` 的 `--portable` 模式，
  传入本插件两个策略源文件，并由 LLVM bin 提供 `clang` / `ld.lld`。
- Host 测试：`python -B tests/run_tests.py`，自动编译并运行
  `tests/raw_pc_policy_test.c`（临时目录产物，不写入仓库）；同时校验清单、
  默认关闭、无裸地址、无 `*_routes.S`，并执行
  `tools/check_public_export.py`；设置 `FENESTRA_SDK_DIR` 后另跑模块服务契约测试。

## 验收边界

- 主机侧通过：`tests/run_tests.py` 全部通过，其中 `raw_precapture`
  纯策略 host 用例 385/385、模块服务契约 53/53；`tools/check_public_export.py` 0 违规。
- 未做：QEMU、真机
  C15/C30/C60/C120 预拍、HE★ 实际码流、写卡兼容性、热/带宽与原厂性能验收。
  本仓库只读源码与主机策略验证，不写卡、不写 Flash/NVM、不刷机。
