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
  - 扩展功能菜单（仅开关）：`设定 › 扩展功能 › 视频功能 › N-RAW 档位`（`cat_video`，`nrawtier.gate`，ON/OFF 总开关）。
  - 原厂菜单选择内容：通过 `z63.menu` v3 `MUTEX_OPTION` 直接挂入原厂 **`视频拍摄菜单 › 视频品质（N-RAW）`（`2:0x0119`）**，通过锚点插入保持 **`高品质 → 精细 → 标准 → 基本`**（英文界面 `High → Fine → Normal → Basic`）原厂顺序；克隆原厂单选行样式与返回事件表，点击即选并立即返回上级菜单，同时以原厂黄框标注当前选中项（无 `[已选]` 文字后缀），切回原厂项保留总开关（`KEEP_GATE`）。并通过联动 `BADGE_BIND` 在父页 **`视频拍摄菜单 › 视频品质（N-RAW）`（`2:0x010a` 行 `0x31b5`）** 右侧实时显示 `Fine` / `Basic`（选回原厂时自动恢复 `HIGH` / `NORM`）。
  - 先选择原厂「视频文件类型 › N-RAW 12 位（NEV）」。[尼康 Z6III 视频模式 g1 可分配项目](https://onlinemanual.nikonimglib.com/z6III/zh-cn/csmg_customize_i_menu_281.html)不含「视频品质（N-RAW）」，插件不占用其他 i 菜单位置。
- 运行时行为：
  - 打开 `camera.video.codec_nraw` v2，先读 72 B STATUS，再以 `expected_revision` 发送 396 B `FxZ63NrawPolicySet`（完整参数由插件持有，Port 不保存第二份策略表）。
  - 先注册扩展开关，再读取配置或接收开启事件。精细、基本和父页标记全部就绪后才保存新开启状态。选择 Fine / Basic 后发送 v2 SET，回读确认后保存。重启或编码服务重新绑定时，等待编码器可写再恢复已确认的档位。配置损坏时不自动应用档位。
  - 停录后首次选档若上次状态仍显示忙，会立即复查一次。菜单空间不足时先撤回本次注册的选项，稍后重试一次。仍失败时开关回到关闭，保留原有配置，可在资源释放后手动重新开启。
  - 忙时新选的 Fine / Basic 需在空闲后重新选择。切回原厂 High / Normal 或关闭扩展开关会清除保存值，编码器忙时等可写后再发送 CLEAR。
- 策略与数据（`include/nraw_tier_policy.h` / `src/nraw_tier_policy.c`，纯 C11）：
  - factor 表 `10,20,30,40,50,60,70,15,25`，按 `factor * width * height / 80` 向上对齐 512 B。
  - 低于原厂「标准」请选择「基本」。同一画面尺寸下，基本、标准、精细、高品质的目标帧预算比例约为 2∶3∶4∶6。实际文件码率还取决于画面和编码器。
  - v2 发布的 Basic / Fine / Normal / High 分别映射到索引 0 / 1 / 7 / 2。支持 Open Gate 专用映射的 Port 可使用 High 索引 8 和 6,753,792 B 上限。仅消费普通映射的 Port 不执行该上限，不能据此认定 6K Open Gate 录制安全。
  - 剩余时长 46 行按 High/Normal 行对插值 `norm + (high - norm) * (factor - 15) / 15`；仅 MovieFileType 6 生效。
- 停用与回滚：选择原厂 High / Normal 或禁用插件即可恢复原厂 N-RAW 直通。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/nraw_tier/tests -v`（通过 3/3，含 21 个模块场景，覆盖首次热开、菜单资源不足、失效重绑、忙时关开与原厂档位恢复）
- 构建校验：`python -B scripts/build_plugin.py nraw_tier --channel beta --compile`（通过，portable EL0，`required=0x310000`）
- QEMU 专项执行 v0.3.2 WLM、Port 的 v3 注册表与编码服务，以及 C2.01 原厂画质选择回调、帧预算函数和时长表。模拟按键、配置、设置服务与帧请求，核对精细、基本、回选原厂、46 行时长表和忙时勾选回滚。
- QEMU 模拟 H.265 停录后切到 N-RAW。相同时序下，v0.3.1 在菜单同步前写入开启状态，停录后首次选择精细未生效。v0.3.2 首次选择生效，另通过菜单容量不足、忙时关闭再开启、失去绑定后恢复基本档的检查。
- 本版仍待实机验证冷启动、关机唤醒、热开与关闭回滚、双卡槽、屏幕与按键、真实录制码率、Open Gate 录速和回放。

## 更新日志

### v0.3.3 (2026-12-29)

- 配套底座 `v0.5.2-beta.18` 时，在菜单显示前提交四档映射。选择后立即录制，主副码流与时长表采用同一档。旧版底座保持原有流程。
- 修复忙时停止重试、热重启重复开启覆盖 Basic、旧配置覆盖手动选择。QEMU 覆盖四档、46 行时长和两种重启顺序。真实成片仍待验证。

### v0.3.2 (2026-12-29)

- [fixed] 热开时等两个档位和父页标记同步完成再保存开启状态。菜单位置不足时先回收已注册的部分，限一次重试。开关或菜单绑定失效后重新注册。
- [fixed] 首次点击遇到缓存的忙状态时立即复查一次。编码器仍忙时撤回勾选，之后不补执行被拒绝的点击。
- [fixed] 编码服务重新绑定后恢复已确认的档位。忙时关掉再开启，仍会在空闲后撤销旧档位。
- [compat] 清单升级到 `m6ga.plugin/v2`，最低 Port 仍为 `v0.4.0-alpha.4`。原厂菜单顺序、四档预算和 NRT1 配置格式保持不变。实机偶发问题缺少重启前的日志，宿主机与 QEMU 复现的路径仍待实机复测。

### v0.3.1 (2026-12-29)

- [fixed] 停机时回收在途操作、撤销编码预算并关闭绑定，等待 `FINISH` 确认。扩展模块收到 `FX_STATE` 时排空通知至 `FX_EMPTY`。
- [fixed] 重新开启时先接收加载器的开关事件，避免旧关闭记录遮住精细和基本两档。
- [fixed] 菜单忙时重试勾选与注销。注册不完整时撤销已注册选项，保持原厂编码预算。

- [fixed] SET 回读遇忙期间切回原厂档位时，迟到的确认不再覆盖用户最新选择。宿主测试连续回放 32 轮普通及延迟确认切换。真机画质页偶发重启的原因仍待验证。

- [fixed] 先注册菜单，再恢复已确认的 Fine / Basic 档位。切回原厂或关闭扩展时，编码器忙则等空闲后再撤销预算。
- [fixed] `2:0x0119` 子页中文选项改为 `高品质 → 精细 → 标准 → 基本`（英文界面保持 `High → Fine → Normal → Basic`），父页 `2:0x010a` 行 `0x31b5` 右侧徽章保持 ASCII 短标 `Fine` / `Basic`。
- [fixed] `2:0x0119` 档位顺序调整为 `High → Fine → Normal → Basic`，继承原厂单选样式、黄框选中态与点击即返回行为（移除 `[已选]` 文字后缀），并在 `2:0x010a` 行 `0x31b5` 右侧联动实时显示 `Fine` / `Basic`（选回原厂恢复 `HIGH` / `NORM`）。
- [fixed] 核对服务绑定的持有者、代次和阶段，SET 或 CLEAR 后须回读递增的版本和匹配的档位。收到有效帧报告时复算映射、限幅标志和对齐字节数。
- [compat] 6060×4040 的 High 超出 6,753,792 字节上限，按 Fine 索引 1 估算 6,120,960 字节，剩余时长行也使用索引 1。宿主结果不代表真机录速或剩余时长精度。

### v0.3.0 (2026-12-26)

- 校验档位与生效标志，拦截只读选择。总开关重置后重新绑定，SET 已应答而状态尚未回读时停用也会发送 CLEAR。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_nraw_service.h` 与 `include/fenestra_z63_sdk.h`，移除外部头路径依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
