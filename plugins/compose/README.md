# 构图辅助（compose）

在实时显示上叠加画幅框线和中心准星的 portable WLM 插件，默认关闭。仅通过命名服务工作，不含固件地址，不写相机闪存。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.menu`、`service:z63.gate`、`service:camera.card.config`、`service:camera.display.scene` v1（需含 `FX_SCENE_CAP_VIEW`）
- 可选服务：`camera.video.orientation` v1（只读查询 `ORIENTATION_STATUS` 获取机身姿态，未写入 `requires`；缺失或被其他插件占用时自动降级为手动框线）
- 冲突插件：无
- 闪存 / NVM：不写入。由 `camera.card.config` 管理插件配置，Alpha 5 功能分支按模块文件名保存。长文件名版本使用 `FENESTRA\P_COMPOSE.CFG`，旧编号文件保留且不自动载入，切换短文件名也需重新设置，16 字节有效记录写入时补齐至 248 字节。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：构图辅助子页与选择项已迁出扩展功能菜单，声明于 `FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST`（原厂监看菜单 `0x193`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件不存在构图辅助叠加菜单，挂于监看辅助页 `0x193` 为最接近原生操作习惯的位置。待配合新 Port 真机回归验收。

- 插件放置：`FENESTRA/PLUGINS/compose.wlm`
- 菜单位置：原厂监看菜单 `0x193`（`FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST`）› **构图辅助**（`native_monitor_assist`，`order: 25`）
  - **显示构图线**：开启 / 关闭（对应 `z63.gate` 开关 `compose`，保存于 `GATE.CFG`）
  - **框线**：关闭 / `2.39:1` / `1.85:1` / `4:3` / `1:1` / `9:16`，默认 `2.39:1`
  - **中心准星**：开启 / 关闭，默认开启
  - **自动竖屏**：开启 / 关闭，默认关闭
- 行为说明：
  - 插件按 200 ms 间隔查询取景区域（`FX_SCENE_VIEW`），实际间隔受调度影响。照片 3:2 为 1024×682，视频 16:9 为第 54～630 行，区域变化时自动重算。
  - 手动框线单选，关闭框线可保留中心准星。关闭构图辅助会清除本插件的框线和准星。
  - 使用配套 Port 时，后屏或电子取景器显示原厂 d16/g17 网格（含 `2.35:1`）期间暂停构图框线和自动竖屏标记，中心准星仍按设置显示。用 DISP 隐藏网格后，恢复所选画幅。旧 Port 不报告网格状态，两种线仍可能同时显示。
  - 手动模式下，线画在居中画幅框外侧（白 2 px + 外侧黑 2 px），仅在实时显示时提交。
  - 开启**自动竖屏**后，每 500 ms 只读查询 `camera.video.orientation` 的实时姿态（`ORIENTATION_STATUS`，从不调用 `ORIENTATION_SET`）：
    - 当姿态为 `CCW90` / `CW90` 时，自动切换为竖屏安全框（`9:16` 主框 + 居中内嵌 `4:5` 参考线），并在画面对应旋转边沿绘制简洁的方向锁定细色条（`CCW90` 左边 / `CW90` 右边，橙色 4 px + 黑边 2 px）。
    - 机身回正（`LEVEL`）或姿态未知/倒置时自动恢复用户所选横屏框线并隐藏锁定色条。
    - 全部绘制矩形严格控制在 `display_scene` 的 `DS_COMMANDS=32` / `DS_PIXELS=32768` 预算内（竖屏安全框 + 内框 + 锁定色条 + 中心准星共 14 个矩形 / 15 条命令；照片 1024×682 约 12,440 像素，视频 1024×576 约 10,596 像素）。
    - 若旧版 Port 缺少 `camera.video.orientation` 或服务正被 `vorient` 占用，插件不报错、不阻塞，自动降级为手动框线。
    - 关闭**自动竖屏**或关闭**显示构图线**时会释放可选服务句柄并恢复手动框线。
  - 配置记录维持 16 字节（`CMPS` 头 + 版本 + FNV-1a 校验）：新版写入 v2（含 `auto_vertical`），读取时向后兼容旧版 v1 记录（保留 `frame` / `cross`，`auto_vertical` 默认关闭）。
  - 仅作为监看辅助，不写入或裁切照片/视频文件；录像中写卡被拒绝时会自动重试。
- 停用与回滚：关闭开关，或将 `compose.wlm` 改名为 `compose.wlm.disabled`。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/compose/tests -v`（通过，覆盖离开取景、服务忙重试、调度延迟下换框、清单、ABI、竖屏联动、绘制预算、配置兼容与字库校验）。
- AArch64 模拟：独立构建的 `compose.wlm` 配合 Port 场景服务，在两个模拟 OSD 缓冲区验证换框、退出菜单首帧、关闭与重开。未覆盖真实显示设备。
- 待真机验证：Nikon Z6III C2.01 后屏和电子取景器（EVF）间切换、原厂网格与构图框线交替显示、d16/g17 预览、录像和竖拍姿态联动。

## 更新日志

### 未发布

- [fixed] 原厂网格可见时暂停构图框线，避免宽框和其他参考线同时常驻。配套 Port 在菜单和回放期间暂停擦写画面，返回取景后再清除旧框。
- [fixed] 检测到离开取景后撤下旧场景，避免返回时短暂显示上次的宽框。调度延迟时继续处理换框和关闭事件。
- 校验配置长度、菜单事件与画面边界。姿态回复损坏时恢复手动框线，场景服务忙时保留隐藏请求并重试，避免关掉构图辅助后残留框线。
- 内联同步最新版 `include/port_orientation.h`，以可选只读服务方式接入 `camera.video.orientation` v1（不加入 `requires`，缺失或被占用时自动降级）。
- `compose_policy.{h,c}` 与 `src/module.c` 新增「自动竖屏」开关（默认关闭）：`CCW90` / `CW90` 竖拍时自动切换 `9:16` 主框 + `4:5` 内框参考线并绘制边沿方向锁定细色条，回正后恢复用户所选横屏框线；严格受 `DS_COMMANDS=32` / `DS_PIXELS=32768` 预算约束。
- 升级 `P_COMPOSE.CFG` 为 v2（仍为 16 字节），完全向后兼容旧版 v1 配置记录。
- 扩充 `tests/test_compose_host.py`，补充自动竖屏切换、回正恢复、预算检查、旧配置兼容与字库校验。

### v0.1.0 (2026-12-26)

- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h` 与最新版 `include/port_scene_view.h`，移除外部头路径依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
