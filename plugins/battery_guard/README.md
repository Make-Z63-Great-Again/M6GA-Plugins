# 电池防护（battery_guard）

电量低于所选百分比时，阻止 Fenestra 与插件在照片/录像目录新建文件，降低合成写入途中低电断电风险；默认关闭，不影响相机自身拍摄。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.power.status` v1、`service:camera.card.config` v1、`service:z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入；配置保存于 `FENESTRA\P_BATGUARD.CFG`

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：低电量防护档位与状态已迁出扩展功能菜单，声明于 `FX_Z63_MENU_PLACE_NATIVE_SETUP`（原厂 Setup 菜单 `FX_PORT_SETUP_ID`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件无低电量写入阈值保护选项，挂于 Setup 菜单为最接近位置。待配合新 Port 真机回归验收。

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/batguard.wlm`。独立构建仍生成 `battery_guard.wlm`。
- 菜单位置：原厂设定菜单（`FX_Z63_MENU_PLACE_NATIVE_SETUP`）› **电池防护**（`order: 40`）
  - **电池防护**：关闭 / `低于10%` / `低于20%` / `低于30%`
  - **电池电量**：当前百分比、`外接供电` 或 `未知`；停写时追加 `已停写`，配置未写入卡时追加 `未保存`
- 行为说明：
  - 停写由 Port 的 `camera.power.status` 执行；插件停用或异常退出时 Port 立即取消阈值。
  - 相机自身照片/录像、已经开始的文件写入、启动记录和关机流程均不受影响。
  - 外接供电或无法读取电量时从不触发停写；不显示缺乏可靠依据的 USB 充电状态。
- 恢复默认：删除 `FENESTRA\P_BATGUARD.CFG` 即可恢复默认关闭。

安装短文件名版本时使用当前启动盘的 P_BATGUARD.CFG。直接加载 battery_guard.wlm 时使用 P_BATTERY_GUARD.CFG。旧版按加载序号保存，升级后请重新选择阈值。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/battery_guard/tests -v`（通过，4/4：清单/README 校验、`port_power_status.h` ABI 一致性、`battery_guard_policy.c` 阈值/编解码/文案测试）
- 构建校验：`python -B scripts/build_plugin.py battery_guard --compile`（通过，portable EL0，`required=0x310000`）
- 待真机验证：Nikon Z6III C2.01 低电量阈值触发停写、外接供电识别与耗尽态保存拦截。

## 更新日志

### v0.1.0 (2026-12-26)

- 接受底座实际发送的菜单事件，核验配置长度、路径和返回值，单行失效时保留另一行。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 内联自包含 `include/fenestra_z63_sdk.h` 与最新版 `include/port_power_status.h`，移除外部头路径依赖。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
