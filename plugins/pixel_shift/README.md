# 像素变化合成（pixel_shift）

Nikon Z6III C2.01 像素变化合成 portable WLM 插件（默认关闭），拥有帧组档位、选择掩码、校验策略、菜单状态、扫描排序与 `FNX1` 临时文件合并事务元数据。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 配套底座注册了像素变化合成 v2 服务。实际生成 NEF 仍需要可用的合成执行器。
- 依赖服务：`service:camera.photo.pixel_shift` v2、`service:z63.gate` v1、`service:z63.menu` v2
- 冲突插件：无
- 闪存 / NVM：不直接写入；目录扫描与有界合并步进全部经 `camera.photo.pixel_shift` v2 服务由 Port 代理。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/pixshift.wlm`。独立构建仍生成 `pixel_shift.wlm`。
- 菜单位置：设定 -> 扩展功能 -> 照片功能 -> **像素位移合成**（`cat_photo`，`order: 40`）
- 职责与流程：
  - 门控默认关闭时仅轮询 `z63.gate`，不打开 `camera.photo.pixel_shift`、不访问目录或存储卡。
  - 开启后经 `SCAN_BEGIN` / `SCAN_NEXT` 分页扫描（每批最多 16 项），由插件排序并维护排序名次到原始 `scan_index` 的映射。
  - 帧组支持 `4 / 8 / 16 / 32` 循环切换，勾选/清空变更经 `SELECT` 同步给 Port。
  - 合并预检要求已选数量等于帧组、非 busy 且 `runner_present=1`；满足后调用 `RUN` 并按每周期一次 `STEP` 分片推进。若 Port 暂无原生 NEF 解码 runner，则如实报告能力缺口（bit 30 / `FX_CAPABILITY`），不伪称已完成合并。
- Port R4 说明：`camera.photo.pixel_shift` v2 已注册，但目前仅支持只读扫描与选帧（`runner_present=0`），**合成功能必须保持关闭**；C2.01 静态核对拍摄页 `2/0x0C9`、旧润饰 `2/0x33B`、回放 i 润饰 `3/0x60E` 均无原厂合成入口。
- 停用与回滚：收到 `FX_EVENT_STOP` 时取消/清空 Port 侧选择并关闭绑定，不会在停止时把开关保存为关闭。
- 格式说明：`FNX1` 为本项目内部流式容器格式，不宣称与 Nikon / NX Studio `.NEFX` 格式兼容。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py pixel_shift` / `--compile`（见本次适配验证结果）
- 宿主机测试：`python -B -m unittest discover -s plugins/pixel_shift/tests -v`（覆盖清单/README 校验、`pixel_shift_policy_test.c`、`pixel_shift_module_test.c`）
- 真机状态：待配合含 `camera.photo.pixel_shift` v2 服务的扩展 Port（以及原生 NEF 解码 runner）在 Nikon Z6III C2.01 上完成真机验收。

## 更新日志

### 未发布

- [changed] 配套 Port 通过目录式服务注册 camera.photo.pixel_shift v2，开关获准且 APP_READY 后只读扫描启动盘 DCIM 及下两层目录，最多返回 32 个非空 NEF 候选。文件名和大小无法确认同组关系、位移量或曝光一致性。
- [fixed] 拒绝重复路径、错误分页计数和没有执行器却报告运行中的状态。宿主用内存采样验证 4、8、16、32 帧合成、取消和暂存回滚。
- [compat] 仍缺真实 NEF 解码、位移元数据和机内输出执行器，runner_present 保持 0，RUN 拒绝执行。FNX1 宿主结果不代表相机或 NX Studio 可读。

### v0.1.0 (2026-12-26)

- 合成输出核心在创建临时文件前先验证文件头并检查临时路径。路径已存在或无法确认时拒绝写入，宿主机用内存回调验证中止时不会删除已有文件。
- 扫描和合成期间定期复查开关，关闭时释放绑定。限制路径读取长度，拒绝超出已扫描帧范围的选择掩码，并补充持续扫描、合成中关闭和 32 帧边界测试。
- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.pixel_shift` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
