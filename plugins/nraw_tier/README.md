# N-RAW 档位（nraw_tier）

Nikon Z6III C2.01 的 N-RAW 档位映射、码率预算、6K Open Gate 安全上限与剩余时长行策略插件；默认关闭（`switch.default=false`）。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.video.codec_nraw` v2、`service:z63.menu`、`service:camera.card.config` v1
- 冲突插件：无
- 闪存 / NVM：不写入。Port 在 APP_READY 后读写本插件的卡内配置。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/nrawtier.wlm`。独立构建仍生成 `nraw_tier.wlm`。
- 菜单位置：
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频 › N-RAW 画质`（`cat_video`，`nrawtier.gate`，ON/OFF 总开关）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `MUTEX_OPTION` 直接挂入原厂 **`视频拍摄菜单 › 视频品质（N-RAW）`（`2:0x0119`）**，通过锚点插入保持 **`高品质 → 精细 → 标准 → 基本`**（英文界面 `High → Fine → Normal → Basic`）原厂顺序；克隆原厂单选行样式与返回事件表，点击即选并立即返回上级菜单，同时以原厂黄框标注当前选中项（无 `[已选]` 文字后缀），切回原厂项保留总开关（`KEEP_GATE`）。并通过联动 `BADGE_BIND` 在父页 **`视频拍摄菜单 › 视频品质（N-RAW）`（`2:0x010a` 行 `0x31b5`）** 右侧实时显示 `Fine` / `Basic`（选回原厂时自动恢复 `HIGH` / `NORM`）。
- 运行时行为：
  - 打开 `camera.video.codec_nraw` v2，先读 72 B STATUS，再以 `expected_revision` 发送 396 B `FxZ63NrawPolicySet`（完整参数由插件持有，Port 不保存第二份策略表）。
  - 选择档位后发送 v2 SET，选「默认」发送 CLEAR。只读或忙时不自动重放选择，空闲后需重新选择。停用时清除策略并关闭绑定。
- 策略与数据（`include/nraw_tier_policy.h` / `src/nraw_tier_policy.c`，纯 C11）：
  - factor 表 `10,20,30,40,50,60,70,15,25`，按 `factor * width * height / 80` 向上对齐 512 B。
  - v2 发布的 Basic / Fine / Normal / High 分别映射到索引 0 / 1 / 7 / 2。支持 Open Gate 专用映射的 Port 可使用 High 索引 8 和 6,753,792 B 上限。仅消费普通映射的 Port 不执行该上限，不能据此认定 6K Open Gate 录制安全。
  - 剩余时长 46 行按 High/Normal 行对插值 `norm + (high - norm) * (factor - 15) / 15`；仅 MovieFileType 6 生效。
- 停用与回滚：在菜单选「默认」或禁用插件即可恢复原厂 N-RAW 直通。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/nraw_tier/tests -v`（通过 3/3，模块测试含选择、拒绝、状态、停用、重新绑定）
- 构建校验：`python -B scripts/build_plugin.py nraw_tier --compile`（通过，portable EL0，`required=0x310000`）
- 待 Port / 真机验证：需在含 `camera.video.codec_nraw` v2 服务的扩展 Port 与 Nikon Z6III C2.01 真机上验证真实 N-RAW 录制、Open Gate 录速与回放。

## 更新日志

### 未发布

- [fixed] 保存已确认的 Fine / Basic 档位。重启后等待编码器可写再恢复预算，选回原厂画质或关闭扩展开关会清除已存档位。

- [fixed] `2:0x0119` 子页中文选项改为 `高品质 → 精细 → 标准 → 基本`（英文界面保持 `High → Fine → Normal → Basic`），父页 `2:0x010a` 行 `0x31b5` 右侧徽章保持 ASCII 短标 `Fine` / `Basic`。
- [fixed] `2:0x0119` 档位顺序调整为 `High → Fine → Normal → Basic`，继承原厂单选样式、黄框选中态与点击即返回行为（移除 `[已选]` 文字后缀），并在 `2:0x010a` 行 `0x31b5` 右侧联动实时显示 `Fine` / `Basic`（选回原厂恢复 `HIGH` / `NORM`）。
- [fixed] 核对服务绑定的持有者、代次和阶段，SET 或 CLEAR 后须回读递增的版本和匹配的档位。收到有效帧报告时复算映射、限幅标志和对齐字节数。
- [compat] 档位表示当前会话的策略。6060×4040 的 High 超出 6,753,792 字节上限，按 Fine 索引 1 估算 6,120,960 字节，剩余时长行也使用索引 1。宿主结果不代表真机录速或剩余时长精度。

### v0.3.0 (2026-12-26)

- 校验档位与生效标志，拦截只读选择。总开关重置后重新绑定，SET 已应答而状态尚未回读时停用也会发送 CLEAR。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_nraw_service.h` 与 `include/fenestra_z63_sdk.h`，移除外部头路径依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
