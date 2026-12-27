# 高光测光扩展（hlrange）

在相机自带「微调优化曝光」（±1 EV）基础上，为高光重点测光额外增加最多 ±2 EV（步进 1/3 EV）的调节范围。用于 Nikon Z6III（C2.01），不写相机闪存。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:card.files`（写入）、`service:camera.exposure.highlight` v1、`service:z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，不修改相机原厂菜单设置

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：扩展功能菜单（`cat_photo`）仅放置总开关。已通过 `z63.menu` v3 `VALUE_SLIDER`（`-12..+12`, `step=2`, `1/6EV`）将调节滑块直接内嵌于原厂照片测光页 `2/0x07D` 与视频测光页 `2/0x164`，不再在 `2/0x07D` 下新建独立子页。待配合新 Port 真机回归验收。

- 插件放置：`FENESTRA/PLUGINS/hlrange.wlm`
- 菜单位置（`z63.menu` v3）：
  - `设定 › 扩展功能 › 照片功能 › 高光测光扩展`：仅 ON/OFF 总开关
  - `照片拍摄菜单 › 测光 (2/0x07D) › 高光测光扩展`：`VALUE_SLIDER`（`±2 EV`，步进 `1/3 EV`）
  - `视频拍摄菜单 › 测光 (2/0x164) › 高光测光扩展`：`VALUE_SLIDER`（与照片侧同步）
- 行为说明：
  - **仅对「高光重点测光」生效**；矩阵、中央重点、点测光与手动 M 档（固定快门/光圈/ISO）不受影响。
  - 正负号与相机自带微调保持一致；相机微调 + 额外量 + 曝光补偿合计上限为 ±3 EV。
  - 需要三处测光点均已接入的 Port；未就绪或被占用时状态行明确提示并保持原厂测光。
- 配置文件与日志：
  - `A:\FENESTRA\HLRANGE.CFG`：额外量设置（符号 + 两位数字，单位 1/6 EV）
  - `A:\FENESTRA\HLRANGE.LOG`：启动状态日志

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/hlrange/tests -v`（通过，3/3：清单/README 校验、`port_highlight_metering.h` ABI 一致性、`module.c` 行为/限幅/配置/降级测试）
- 构建校验：`python -B scripts/build_plugin.py hlrange --compile`（通过，portable EL0，`required=0x370000`）
- 待真机验证：Nikon Z6III C2.01 拍照与视频高光重点测光模式下实际成片曝光偏移量、以及与曝光补偿叠加边界行为。

## 更新日志

### v0.2.0 (2026-12-26)

- 配置只接受符号和两位数字，可带 LF 或 CRLF。忽略尾随损坏数据，测光服务拒绝设置时保留原配置，保存失败时在状态行提示。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 同步最新 `fxhost` 公共文件与 `include/port_highlight_metering.h`。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
