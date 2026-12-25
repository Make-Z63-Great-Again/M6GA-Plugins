# 参考线解锁（grid_unlock）

仅在内存中覆盖 Nikon Z6III（C2.01）拍照与视频取景器参考线比例，不写 SNOR / Flash / NVM。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：`M6GA-Fenestra` v0.4.0-alpha.1（ABI 3；在 v0.4.0-alpha.2+ 挂载到「拍摄辅助」，在 alpha.1 上自动降级挂载到「照片功能」）
- 依赖服务：`card.files`、`camera.display.grid` v1、`z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，仅会话级 RAM 生效

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/grid_unlock.wlm`
- 菜单位置：设定 -> 扩展功能 -> 拍摄辅助 -> **参考线解锁**（三行：拍照参考线、视频参考线、状态）
- 独立切换（按 OK 分别循环 10 档）：
  1. 机身默认
  2. 3x3
  3. 4x4
  4. 2.35:1
  5. 1.85:1
  6. 5:4
  7. 4:3
  8. 1:1
  9. 16:9
  10. 90%
- 配置文件与日志：`GRID.CFG`（两字符：`'_`' 表示机身默认，`'0'..'8'` 对应上述 9 种参考线，后跟 `\r\n`）、`GRID_UNLOCK.LOG`（启动状态日志）
- 停用与回滚：插件退出 / 关机停止时自动调用 `GRID_SET {GRID_OFF, GRID_OFF}` 恢复原厂参考线，且**不会**覆盖 `GRID.CFG`

## 测试记录

- 宿主机测试：`python3 -B -m unittest discover -s plugins/grid_unlock/tests -v`（通过，3/3，含 6 项 C 断言：默认关闭与还原、拍照/视频独立 10 档循环与回绕、`GRID.CFG` 开机恢复与退出保留、损坏配置安全回退、`GRID_SET` 失败补查 `GRID_STATUS`、缺失服务提示）
- 构建校验：`FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=grid_unlock`（通过，`grid_unlock.wlm` 21,635 B，portable EL0，`required=0x370000`）
- 真机测试：
  - 冷启动加载与 `GRID.CFG` 自动恢复：待真机验证
  - 拍照 / 视频参考线独立切换 10 档及取景器实时生效：待真机验证
  - 关机与快速热重启稳定性（不触发安全模式）：待真机验证
  - 卡槽读写（`GRID.CFG` / `GRID_UNLOCK.LOG`）：待真机验证

## 更新日志

### v0.1.0 (2026-12-26)

- 初始版本，接入 M6GA-Plugins v1 规范与 `camera.display.grid` v1。
- 菜单挂载到「拍摄辅助」（`FXH_PLACE_ASSIST`），并在旧版 Port 返回 `FX_ARGUMENT` 时自动回退到「照片功能」。
- `GRID_SET` 失败时补调 `GRID_STATUS` 以准确区分 `GRID_TAKEN` 与 `GRID_FAILED`。
- 退出 / 关机停止时主动发送 `{GRID_OFF, GRID_OFF}` 还原原厂参考线，不覆盖 `GRID.CFG`。
- 随插件内置 `port_grid.h` 线协议头文件与宿主机单元测试。
