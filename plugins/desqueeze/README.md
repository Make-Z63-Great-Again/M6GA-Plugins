# 变形反挤压监看（desqueeze）

Nikon Z6III C2.01 变形镜头后屏实时取景与机内回放反挤压的 portable WLM 插件，默认关闭。插件计算裁剪行，通过 `camera.video.desqueeze` v1 应用到监看画面，并由支持回放反挤压的 Port 同步应用到后屏回放显示。

> [!IMPORTANT]
> 需要提供反挤压服务和相应监看路由的 Port。服务不可用或未确认所选倍率时回到关闭状态。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.menu` v1/v2、`service:z63.gate` v1、`service:camera.video.desqueeze` v1
- 冲突插件：无
- 倍率仅在当前会话生效，不写卡或闪存。若 Port 没有固定的独立开关，使用注册后分配给 `desq.gate` 的会话开关，默认关闭。总开关开启不会自动启用反挤压。回放反挤压需配套包含回放拟合修复的 Port（旧 Port 仅作用于实时取景，回放保持原厂尺寸）。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：选择内容（变形反挤压倍率）已迁出扩展功能菜单，声明于 `FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST`（原厂监看菜单 `0x193`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件无变形镜头反挤压菜单，挂于监看辅助页 `0x193` 为最接近原生操作习惯的位置。需配合包含 `fix/native-menu-projection` 的 Port 做真机回归验收。

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/desq.wlm`。独立构建仍生成 `desqueeze.wlm`。
- 默认状态：关闭（`switch.default=false`，`always_keep=true`）。
- 开关位置：设定 › 扩展功能 › 视频 › 变形反挤压。先开启，再到监看页选择倍率。
- 菜单位置：原厂监看菜单 `0x193`（`FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST`）› **变形反挤压**（`native_monitor_assist`，`order: 30`）。
- 核心策略（`include/desqueeze_policy.h` + `src/desqueeze_policy.c`）：
  - 支持倍率：关闭、`1.25x`、`1.30x`、`1.33x`、`1.50x`、`1.60x`、`1.80x`、`2.00x`（菜单当前暴露 关 / `1.33x` / `1.5x` / `2.0x` 四档选项）。
  - 居中偶数行裁剪（普通 `54..630` 与整窗 `0..682`）、`shown <-> native` 坐标/高度圆整映射与钳位、AF lit 点等比缩放及变化掩码去重。
  - 将普通/整窗偶数行压缩进 32 位选择值（7/9/7/9 位），作用域严格限制在后屏 LCD（output 0、class 1、1024 宽、`54..630` 行）。
- 选「关」、关闭总开关、退出回放或退出插件时，由 Port 恢复原画面与原厂回放拟合。重新开启后需再选倍率。

## 测试记录

- 清单校验：`python -B scripts/build_plugin.py desqueeze`（通过）
- 编译产物：`python -B scripts/build_plugin.py desqueeze --compile`（通过，portable EL0，`required=0x310000`）
- 宿主机测试：`python -B -m unittest discover -s plugins/desqueeze/tests -v`（设置 `FENESTRA_SDK_DIR` 后含菜单、倍率下发与关闭回滚模拟）。
- AArch64 模拟：配套 Port 下验证原厂监看页滚动选中、首尾切换、相邻行变化后重入、选择倍率和关闭恢复。模拟了绘制和底层服务环境。
- 真机验证：未验证，待确认页眉、重启、监看倍率和关闭恢复。

## 更新日志

### 未发布

- [fixed] 无固定开关时，使用本插件的会话开关。需配套包含监看页分组修复的 Port，单独更新插件无法修复光标移入时的页眉异常。
- 修复选择倍率后只更新菜单、未发送裁剪行的问题。校验返回状态和行值，失败、停用或停止时释放监看服务。

### v0.1.1 (2026-12-28)

- [added] 配套支持回放拟合反挤压的 Port 时，机内视频回放也按所选倍率还原后屏显示比例；旧 Port 保持实时取景专用行为。
- [changed] 同步菜单 `?` 说明与清单描述，覆盖后屏实时取景与机内回放。
- 真机待验收：回放启动、退出回放切回拍摄、EVF/HDMI 输出不串扰。

### v0.1.0 (2026-12-26)

- 从 `origin/dev-thin-all-20261223` 迁入并适配 `m6ga.plugin/v1` 规范。
- 内联自包含 `include/fenestra_z63_sdk.h`（对齐 `z63_ext_abi.h`），移除外部头依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
