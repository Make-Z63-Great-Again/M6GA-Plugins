# 手持辅助（guide）

手持拍摄像素位移连拍和长曝光时的辅助插件，用于 Nikon Z6III（C2.01）。只通过命名服务工作，不含固件地址，不写相机闪存。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:card.files`（写入）、`service:camera.stabilizer.guide` v1、`service:z63.menu`
- 冲突插件：无（可与 `compose` 同时使用）
- 闪存 / NVM：不写入；仅改防抖芯片运行内存参数，关闭或关机时恢复，修改前自动备份原始参数到 `A:\FENESTRA\VRPARn.DAT`

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：手持辅助选项已迁出扩展功能菜单，声明于 `FXH_PLACE_NATIVE_MONITOR_ASSIST`（原厂监看菜单 `0x193`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件无手持防抖/取景辅助叠加菜单，挂于监看辅助页 `0x193` 为最接近原生操作习惯的位置。待配合新 Port 真机回归验收。

- 插件放置：`FENESTRA/PLUGINS/guide.wlm`
- 菜单位置：原厂监看菜单 `0x193`（`FXH_PLACE_NATIVE_MONITOR_ASSIST`）› **手持辅助**
  - **开关**：开启 / 关闭（连拍或长曝光期间保持屏幕常亮并显示方框与圆点，指示相对第一张的偏移）
  - **稳定像素位移**：开启 / 关闭（像素位移时保留机身防抖工作）
  - **记录**：按 OK 保存最近一次连拍数据到 `A:\FENESTRA\GUIDEn.DAT`
  - **状态**：显示当前开关状态、提示或上次连拍张数
- 配置文件与日志：
  - `A:\FENESTRA\GUIDE.CFG`：默认关闭。读取两个 0/1 字符，可带 CRLF。有效的开启设置在界面就绪约 5 秒后恢复。关闭扩展总开关时保存关闭状态，卡只读或写入失败时原设置可能保留。
  - `A:\FENESTRA\GUIDE.LOG`：运行日志
  - `A:\FENESTRA\VRPARn.DAT`：修改前备份的芯片参数
  - `A:\FENESTRA\GUIDEn.DAT`：手动保存的连拍记录
- 备注：点的移动量仅在 120 mm 焦距下完成标定，其他焦距比例可能存在偏差；合成工具参考 `z6iii-handheld-pixel-shift`。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/guide/tests -v`（通过，3/3：清单/README 与 `FXH_PLACE_NATIVE_MONITOR_ASSIST` 校验、`port_stabilizer_guide.h` ABI 一致性、`guide_motion.c`/`guide_draw.c`/`guide_record.c` 基础测试）
- 构建校验：`python -B scripts/build_plugin.py guide --compile`（通过，portable EL0，`required=0x370000`）
- 待真机验证：Nikon Z6III C2.01 像素位移连拍/长曝光亮屏保持、防抖参数备份与恢复、以及 `VRPARn.DAT` / `GUIDEn.DAT` 读写。

## 更新日志

### 未发布

- [fixed] 手动开启和开机恢复时不再立即画框。收到曝光事件才显示，连拍结束或长曝光结束后清除。防止普通息屏重新触发提示。
- [fixed] 拒绝损坏的手持辅助配置，关闭扩展总开关时同步保存关闭状态。菜单和回放图层的保护依赖配套 Port 修复，待真机验证。

### v0.2.2 (2026-12-26)

- 修复手持辅助配置短读和只读文件服务的写权限判断，服务忙时重试。
- 迁入并适配 `m6ga.plugin/v1` 规范与 `M6GA-Fenestra` v0.4.0-alpha.3。
- 同步最新 `fxhost` 公共文件（支持 `FXH_PLACE_ASSIST` 回退 `FXH_PLACE_PHOTO`）与 `include/port_stabilizer_guide.h`。
- 菜单挂载调整为拍摄辅助（`FXH_PLACE_ASSIST`），旧版 Port 自动回退照片功能。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机单元测试。
