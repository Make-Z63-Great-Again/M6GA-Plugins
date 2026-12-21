# opengate

N-RAW 4K/6K 与 H.265 3:2 Open Gate 的纯业务策略切片。插件默认关闭
（`switch.default=false`），只迁移主机可独立验证的几何、plan 与 AF 决策；
不做任何运行时写入，不持有固件地址或路由汇编。

## 纯策略

`include/opengate_policy.h` 与 `src/opengate_policy.c` 提供：

- **plan 规则**：镜像/录制就绪（`movie_word`）、运行中电影 live view 的管线分类
  6..11、N-RAW 槽位校验（文件类型 6、尺寸槽等于 kind、速率 30/25/24p）、
  plan 路径表（类型 5/6/9/10/12 → 6K，11/13 → 4K，仅 area 4）与菜单 plan 分支
  选择表，以及 size 函数 tail 的 stock/open 取值规则。
- **几何表同步**：10 个几何表字的 stock/open/kind 描述表（不含地址），
  逐字交换规则与“任一 FOREIGN 字则全部 OPEN 回退 STOCK”的回滚规则。
- **plan 记录改写**：6K 记录在校验宽度 6064、三个行字段（3432/4040）与 8 字
  block 已知后才写 4040 并换入 open block；4K 记录只换 block。
- **N-RAW 头改写**：完整校验 `NRAW/NRFM/NRFH/NRMT` 容器与 IFD 条目后，
  6K 改写行数 3410→4040、IFD 行数 3402→4032；4K 改写行数 2276→2692、
  比例 4→6、IFD area 4→6、IFD 行数 2268→2688。任意外来值一律拒绝且不改写。
- **消费者与 leaf 适配**：dims 查询、传感器双拷贝修正，以及
  `eb40/ebc0/ec38/ee00` 四个 leaf 的 4K/6K/H.265 行数规则和分类器 10→8。
- **replan / 逐帧 plan 策略**：录制作业与 H.265 会话守卫、N-RAW 降低/提升/
  保持规则、sync 失败回退 stock 并把 latch 降为 0、H.265 只补 6K 几何不落
  latch 的规则。
- **帧适配与 AF map**：帧行状态 1→0、H.265 菜单行 +7；N-RAW plan 生效时的
  AF family/area/grid/zoom/bounds/disp/lit 七条规则（AF grid 的 76 项 kind
  表由调用方提供数据，不携带地址）。

## 留在 Port 的部分

Port 继续独占：固定固件地址读写原语（封装为 `z63.opengate` 的
`FIX_PLAN` / `FIX_NRAW_HEADER` / `SYNC` / `KIND`）、`opengate_routes.S`、
单写者锁与原子顺序、录制窗口/菜单/槽位读取、快照与回滚。
`z63.menu` 提供菜单行允许与 frame id 映射，`z63.gate` 提供功能与主开关状态；
本插件目录不包含任何裸地址或 `*_routes.S`。

## 清单与入口

- 插件 ID：`opengate`；发布版本：`0.1.0`。
- 所需服务：`z63.opengate`、`z63.menu`、`z63.gate`；开关默认关闭。
- 入口：`src/module.c`，当前为无写入骨架；策略源码已列入 `sources`。
- 目标范围：Nikon Z6III C2.01，策略来源固定在 M6GA-Fenestra `d75d925`（PR #31）。
- 最低 BOOT/Port：本切片未定义或验证；运行时接入必须由支持 `z63.opengate`
  的 Port 提供，菜单行与功能开关由 `z63.menu` / `z63.gate` 提供。
- 预期菜单位置（后续接线由 Port 与 `z63.menu` 决定）：N-RAW 4K/6K Open Gate
  与 H.265 Open Gate 行；功能开关走 `z63.gate`（如 `nraw_opengate`）。
- 资源与配置：本切片无资源文件、无配置读写；不读取或写入卡、Flash 或 NVM。
- 冲突：自行声明唯一绑定拥有者，不与 Port 或其他插件重复接管该绑定；
  停用方式为保持开关关闭或不安装 WLM。

## 迁移来源

策略来自 M6GA-Fenestra `origin/main`（`d75d925`）的
`src/platform/z63_c201/opengate.c`、`opengate.h` 与 `opengate_af.c`
（PR #31：H.265/N-RAW Open Gate 几何与 AF map 策略），依据
`M6GA-SPLIT-DESIGN-20261221.md` §1.2 与 §2。原始实现随 M6GA-Fenestra
按 CC BY-NC-SA 4.0 提供，摄影例外见上游 `EXCEPTIONS.md`。

## 验证

`python -B tests/run_tests.py` 编译并执行 `tests/opengate_policy_test.c`
（`-std=c11 -Wall -Wextra -Werror -Wconversion -Wshadow`），同时检查清单、
默认关闭、发布/清单一致性、无裸地址、无路由汇编，并运行
`tools/check_public_export.py`。本切片只完成主机策略验证：未接入 SDK 编译、
未生成 WLM、未跑 QEMU，也未上真机。
