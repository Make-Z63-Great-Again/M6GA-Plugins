# 视频方向数据 (`vorient`)

在录制新视频时向 MP4/MOV `tkhd` 头写入带 `tx`/`ty` 平移分量的 ISO/IEC 14496-12 标准旋转矩阵，使竖拍视频在播放器、手机和剪辑软件中自动正向显示，不重编码画面数据。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 机身与固件：Nikon Z6III C2.01（EL0 Portable 模块）
- 依赖服务：
  - `service:card.files`
  - `service:camera.video.orientation`（v1）
  - `service:z63.menu`
- Port 侧已内置三处写入时机挂钩：
  1. `sample`：开始录制时按当前机身姿态锁定方向（防止录中晃动翻转）；
  2. `copy`：写入显示矩阵时填入旋转参数及 `width`/`height` 对应的 `tx`/`ty` 平移；
  3. `close`：视频收尾时清理对应 writer 槽位。

## 功能与使用

> **菜单职责边界（`AGENTS.md` §0）**：5 档视频方向选择已迁出扩展功能菜单，声明于 `FXH_PLACE_NATIVE_VIDEO_EXTRA`（原厂视频菜单 `0x10A`）；`cat_*` 仅放 ON/OFF 总开关。**原厂无直接对应控件说明（§0.3 例外）**：Z6III 原厂固件仅提供基础旋转记录，无独立 5 档视频方向强制覆盖菜单，挂于视频菜单扩展页 `0x10A` 为最接近位置。待配合新 Port 真机回归验收。

1. 将 `vorient.wlm` 放入 `<启动盘>:\FENESTRA\PLUGINS\`（自动适配 CFexpress `A:` 与 SD `B:`）。
2. 先到「设定 › 扩展功能 › 视频功能 › 视频方向数据」确认开关已开启，再进入原厂视频菜单 `0x10A`（`FXH_PLACE_NATIVE_VIDEO_EXTRA`）› **视频方向数据**：
   - `方向`：按 OK 循环切换 `关闭 (横向)` → `自动按机身方向` → `顺时针 90 度` → `逆时针 90 度` → `旋转 180 度`。
   - `状态`：显示生效状态；自动模式下每 500 ms 实时刷新当前检测到的机身姿态。
3. 选择自动保存到 `<启动盘>:\FENESTRA\VORIENT.CFG`，开机自动恢复；运行日志写入 `VORIENT.LOG`。
4. 仅影响设置之后新开始录制的视频，不改动已有文件，不写相机闪存。

## 测试记录

- 宿主机单元测试：`make -C plugins/vorient test`（覆盖配置恢复、模式循环、`VORIENT.CFG` 保存、自动模式实时姿态刷新、`ORIENTATION_TAKEN` 错误提示及 `port_orientation.h` ABI 一致性校验）。
- 实机测试：**已通过**（2026-12-26，Nikon Z6III C2.01）。

## 更新日志

### 未发布（仅宿主机验证）

- [fixed] 优先注册视频功能下的方向开关。菜单暂忙时重试，原厂设置页重试时保留已注册的开关。
- [compat] 配套 Port 在每段录制开始时锁定方向。录中切换设置只影响下一段，缺少采样、姿态未知或没有空槽时保留原厂矩阵。停用插件时清除锁定，待真机复验。
- 方向设置无状态数据时查询失败原因，单独识别写入权占用。设置失败保留原配置，保存失败时提示“已生效, 未保存”。
- 宿主测试支持用 `FENESTRA_SDK_DIR` 核对方向接口，并通过 SDK 消息模拟只读、短读、临时忙和配置保存失败。
- 修复 `fxhost` 将 `z63.file` 的非空读取误判为文件结束的问题。文件服务临时忙时重试，只读时不发起写入打开请求。

### v0.1.0 (2026-12-26)

- 按 `m6ga.plugin/v1` 规范迁入，接入 `M6GA-Fenestra` `camera.video.orientation` v1 三处写入时机 Hook。
