# 人脸登记（facereg）

登记最多 4 个人的脸部特征；当画面中同时出现多个人且由相机自动选择主体时，优先跟随已登记人员（试验功能）。用于 Nikon Z6III（C2.01）。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 必需依赖：`service:card.files`（写入）、`service:camera.af.subjects` v1、`service:camera.af.prefer` v1、`service:z63.menu`
- 可选依赖：`service:camera.display.scene` v1（需含 `FX_SCENE_CAP_VIEW`，缺失时自动降级，不影响优先对焦与菜单）
- 冲突插件：无
- 闪存 / NVM：不写入，不联网；数据仅保存在存储卡 `A:\FENESTRA\`

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_focus`）仅放置总开关。已通过 `z63.menu` v3 `INSERT_ROW` 将「人脸登记」子页入口挂载至照片 AF 主体侦测页 `2/0x092` 与视频 AF 主体侦测页 `2/0x16A`；待配合新 Port 真机回归验收。

- 插件放置：`FENESTRA/PLUGINS/facereg.wlm`
- 菜单位置（`z63.menu` v3）：
  - `设定 › 扩展功能 › 对焦与识别 › 人脸登记`：仅 ON/OFF 总开关
  - `照片拍摄菜单 › AF 主体侦测 (2/0x092) › 人脸登记` 与 `视频拍摄菜单 › AF 主体侦测 (2/0x16A) › 人脸登记`：子页入口（注：`2/0x266` 仅静态证实为“调用拍摄功能”主体侦测页，尚未证实为实时 `i` 菜单页）
  - **优先对焦**：开启 / 关闭（未登记任何人物时不可开启，默认关闭）
  - **登记人脸**：按下后 5 秒内回到拍摄画面，让单人正视镜头并略微转头直至完成（最多 4 人，重复登记会更新原特征）
  - **对象**：全部，或指定已登记人物
  - **删除**：删除选中对象或全部资料与样张（需按两次确认）
  - **采集样张**：按一次，停 3 秒开始采集，最多再拍 8 张，满 24 张后停止。只删除样张时，连按两次采集，再在 3 秒内按“删除”确认。超时取消删除。
  - **调试显示**：关闭 / 分数 / 角标 / 分数+角标（`分数` 在状态行追加当前匹配分；`角标` 通过可选 `camera.display.scene` 在识别目标四周绘制轻量 4 角 L 型角标，1 清屏 + 最多 8 矩形 = 9 条命令）
  - **状态**：显示当前工作/识别状态、可选分数或服务不可用提示
- 稳定性强化：
  - **多帧置信度滞回防抖**：已锁定目标保持使用较低阈值（`HOLD_SCORE_MIN=750`），切换至新目标需新目标连续命中 `SWITCH_STREAK_NEEDED=3` 帧且平均分超出当前目标至少 `SWITCH_MARGIN=50`（并达到 `FACE_SAME`），避免多人分数接近时跳框。
  - **短时遮挡重连**：在 `RECONNECT_MS=3500ms` 窗口内保留短暂丢失/转身目标的身份；若相机将原 `id` 复用给新的 `birth`，立即清除旧记录避免串号；若同一已登记人物以新 `birth` 回归且经特征确认，可直接重连。
  - **配置校验**：`FACEREG.CFG` 新写入带 CRC-16/CCITT-FALSE 校验的 12 字节 ASCII 记录（向后兼容旧版 4～6 字节格式，读取旧版后在下次保存或加载时自动升级）；校验失败时拒绝脏数据并重置为安全默认值。
- 行为与隐私说明：
  - 仅在相机自动选主体且主体检测为人物时生效；手动选择/3D 跟踪/正在对焦他人时不抢占。
  - 比对算法位于 `src/face_model.c`，未使用照片训练，仅适合辅助决定「先对焦谁」，**不能用于身份确认**。
  - 存储文件：`FACES.DAT`（特征向量，格式保持不变）、`FACEREG.CFG`（带校验设置）、`FACE00.PGM` 等（仅采集样张后生成）。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/facereg/tests -v`（覆盖清单/README 校验、`port_subjects.h`/`port_subject_prefer.h`/`port_scene_view.h` ABI 一致性、`FACES.DAT` 序列化、多帧滞回防抖、遮挡重连与 ID 复用保护、`FACEREG.CFG` CRC-16 校验与旧版兼容、角标几何与像素预算）。
- 内存优化分支通过独立 WLM 编译及宿主机连续换帧、眼距不足、低对比度和越界裁切回归。BSS 从 133,516 降至 110,972 字节。
- 待真机验证：Nikon Z6III C2.01 真人人脸登记、多人接近场景防抖表现、短暂遮挡重连、`camera.display.scene` 角标叠加与模式切换。

## 更新日志

### 未发布

- [fixed] 满额采集不会清空样张。删除只处理已记录的样张及概览，逐个检查清空结果。中途失败保留原计数供重试，已清空的文件无法恢复。

- 归一化与边缘计算共用暂存区，每帧重置两张积分图的零边界。配置、登记数据和样张依次使用一个文件句柄槽。

### v0.4.0 (2026-12-26)

- 修复只读文件服务返回字节数的读取，服务忙时重试，禁止对只读绑定发出写请求。
- 新增多帧置信度滞回防抖（`TargetLock`：`SWITCH_STREAK_NEEDED=3`、`SWITCH_MARGIN=50`、`HOLD_SCORE_MIN=750`）。
- 强化短时遮挡重连（`RECONNECT_MS=3500ms`），明确区分短暂丢失与相机复用 `id`（`track_clear_reused` + `id_reused`）。
- `FACEREG.CFG` 增加 CRC-16 校验（12 字节新格式，向后兼容旧版 4～6 字节格式，坏卡脏数据自动拒绝）。
- 新增 **调试显示** 菜单项：可选状态行分数显示，以及可选 `camera.display.scene` 轻量四角角标叠加（缺失时优雅降级，不加入必需 `requires`）。
- 保持 `FACES.DAT` 格式与主开关默认关闭不变；内联同步 `include/port_scene_view.h`。

### v0.3.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 同步最新 `fxhost` 公共文件与 `include/port_subjects.h`、`include/port_subject_prefer.h`。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
