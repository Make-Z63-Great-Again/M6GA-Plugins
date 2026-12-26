# 像素变化合成（pixel_shift）

Nikon Z6III C2.01 的 portable WLM 插件，默认关闭。已接入只读扫描和选帧后的 NEF 输入预检。机内合成仍阻塞，不会生成文件。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 扫描和选帧沿用 v2 服务。读取所选 NEF 还需配套 Port 的可选 `READ` 操作、文件权限 `FX_SDK_FILES` 和可用的 64 位定位接口。旧版服务或未授权时保留扫描能力，预检返回能力不足。
- 依赖服务：`service:camera.photo.pixel_shift` v2、`service:z63.gate` v1、`service:z63.menu` v2
- 冲突插件：无
- 存储访问限于 Port 代理的只读目录和文件窗口。插件不写卡或机身存储。
- 离线 HE 解码器改编自 Aurora Studio 的 `c1_raw_he.rs`、`nikon_he_bitstream.rs` 和 `c1_nikon_he.rs`。原代码采用 MIT 许可，Copyright (c) 2026 J-X-C-Z，完整声明保留在 `src/pixel_shift_he.c`。编译插件无需 Rust 或外部解码库。
- `pxs_he_start` 接收预检通过的 `pxs_nef_frame`。返回 `PXS_HE_MORE` 时按绝对偏移 `offset` 向 `pxs_he_feed` 提供恰好 `bytes` 字节（最多 768）。返回 `PXS_HE_ROW` 时读取第 `row` 行的 `samples`，再调用 `pxs_he_advance`。仅 `PXS_HE_DONE` 表示整帧成功，出错须丢弃此前各行。
- 每路调用方提供一个栈外 `pxs_he_workspace`（252,180 字节），含复用的 16 KiB 输入与行缓冲。仅支持实测的 VCGH 头、权重和编码方式，单个编码块体连同末尾标记须能放入缓冲。解码器本身不分配堆内存，不访问设备。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/pixshift.wlm`。独立构建仍生成 `pixel_shift.wlm`。
- 菜单位置：设定 -> 扩展功能 -> 照片功能 -> **像素位移合成**（`cat_photo`，`order: 40`）
- 职责与流程：
  - 门控默认关闭时仅轮询 `z63.gate`，不打开 `camera.photo.pixel_shift`、不访问目录或存储卡。
  - 开启后经 `SCAN_BEGIN` / `SCAN_NEXT` 分页扫描（每批最多 16 项），由插件排序并维护排序名次到原始 `scan_index` 的映射。
  - 每次扫描从相机当前设置读取每组张数（4 / 8 / 16 / 32），无法读取时沿用插件的组大小。此项只用于检查选帧数量。勾选和清空经 `SELECT` 同步给 Port。原厂菜单及 i 菜单的选帧和合成入口尚未接通。仅开启扩展开关不会触发原片内容读取。
  - 选满一组且空闲时，`FX_EVENT_ACTION` 值 3 触发预检。每次只读本轮扫描的一个已选索引，最多 768 字节，每张最多 15 次。Port 每次核对文件大小和实际定位，短读、关停或介质异常时拒绝返回数据。
  - 当前只识别已验证的 C2.01 小端 NEF 结构，检查 6064 × 4040、14 位 RGGB 单条带和 JPEG XS 头尾。插件与解码器共用同一份 HE 编码参数校验，预检无需分配解码缓冲。对照机身、连拍编号、帧序号、快门计数、曝光、焦距、方向、黑电平和裁剪等信息，排除重复帧与不一致输入。另核对 MakerNote `0x005E` 的组码与帧码。无位移标记的普通连拍、张数不符和帧码错位都会被拒绝。帧码只表示拍摄序号，不能证明实际位移方向或像素流完整。
  - 预检完成仍缺可靠的逐帧位移、保持原始精度的机内流式解码和可安全创建新文件的输出执行器。`runner_present=0`，插件不发 `RUN`，Port 拒绝执行。收到停用事件后清空预检状态和选帧，关闭绑定，保留原开关设置。
- 合成核心只接受调用方提供的已解码样本和明确位移。整像素 RGB 校验 2 × 2 相位，16 / 32 帧半像素 RGB 校验 4 × 4 相位，每个相位须等次数覆盖。共同有效区域按每块至多 4096 个输出像素处理，工作区固定 72 KiB，无插值。当前仅经宿主验证，未接入机内执行。
- 内部事务测试只允许 `_MERGED.FNX1` 后缀。禁止用该内部格式输出 `.NEF` 或 `.NEFX`。

## 测试记录

- 构建校验：`python -B scripts/build_plugin.py pixel_shift` / `--compile`（见本次适配验证结果）
- 设置 `FENESTRA_SDK_DIR` 指向配套 Port 仓库，在插件仓库运行 `python -B -m unittest discover -s plugins/pixel_shift/tests -v`。可将 `PXS_NEF_SAMPLE` 指向本地备份的上述规格原片，以只读方式额外验证实际文件。配套 Port 仓库运行 `python -B -m unittest tests.test_z63_pixel_shift -v`。
- 宿主验证覆盖真实普通连拍的结构读取、异常目录和偏移、混组、权限、关闭与中止，以及内存样本的相位、跨块逐像素比对和事务回滚。尚无可靠的像素位移正样本和兼容输出，未通过机内合成或真机验收。

## 更新日志

### 未发布

- [fixed] 在读取整张原片前拒绝不支持的 HE 编码配置，包括分量设置和权重表不符。

- [added] 离线分段解码 6064 × 4040 Nikon HE 条带，逐行输出右对齐 14 位 RGGB，不裁剪、不扣黑电平。宿主对照 3 张真实 NEF 与 Aurora 全帧结果，73,495,680 个样本逐个一致。宿主测试可同时指定 `PXS_NEF_SAMPLE` 与 `PXS_HE_REFERENCE`（无头、未裁剪的小端 16 位参考帧）复核。
- [fixed] 预检合并读取同一张原片的连拍与像素位移记录，校验 4、8、16、32 张组。8 张组后半段的原厂帧码为 17 至 20。普通连拍首帧即可排除，不再继续读完整组。
- [changed] 选帧时把目录索引与文件一起排序，只保留一份最多 32 张的候选表。
- [fixed] 重新扫描会采用原厂像素位移拍摄的当前张数。仍须独立核对每帧的位移。
- [fixed] 选帧和预检需等待操作后发起的状态查询，忙碌时取消该次操作。
- [added] 选帧后可按索引分段预检 NEF，核对连拍一致性。缺少实测位移时仍拒绝启动合成。
- [fixed] 拒绝覆盖次数不均的 RGB 相位组，增加 16 / 32 帧半像素采样核心，内部 FNX1 事务拒绝使用原片和 NEFX 后缀。
- [changed] 配套 Port 通过目录式服务注册 camera.photo.pixel_shift v2，开关获准且 APP_READY 后只读扫描启动盘 DCIM 及下两层目录，最多返回 32 个非空 NEF 候选。文件名和大小无法确认同组关系、位移量或曝光一致性。
- [fixed] 拒绝重复路径、错误分页计数和没有执行器却报告运行中的状态。宿主用内存采样验证 4、8、16、32 帧合成、取消和暂存回滚。
- [compat] HE 解码尚未接入机内流程，仍缺可靠位移和机内输出执行器，runner_present 保持 0，RUN 拒绝执行。FNX1 宿主结果不代表相机或 NX Studio 可读。

### v0.1.0 (2026-12-26)

- 合成输出核心在创建临时文件前先验证文件头并检查临时路径。路径已存在或无法确认时拒绝写入，宿主机用内存回调验证中止时不会删除已有文件。
- 扫描和合成期间定期复查开关，关闭时释放绑定。限制路径读取长度，拒绝超出已扫描帧范围的选择掩码，并补充持续扫描、合成中关闭和 32 帧边界测试。
- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含目录结构。
- 内联 `include/fenestra_z63_sdk.h`（对齐 `M6GA-Fenestra` v0.4.0-alpha.3 `z63_ext_abi.h` 与 `camera.photo.pixel_shift` v2）和 `include/m6ga_menu2_toggle.h`，移除外部 `../../include` 路径。
- `plugin.json` 补齐维护者 `@Ran-ying`，所有 `requires` 统一增加 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
