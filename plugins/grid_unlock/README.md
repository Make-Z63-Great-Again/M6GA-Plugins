# 参考线解锁（grid_unlock）

仅在内存中解锁 Nikon Z6III（C2.01）原厂 **d16（拍照网格）** 与 **g17（视频网格）** 中的全部 9 种参考线选项，不写 SNOR / Flash / NVM。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`card.files`、`camera.display.grid` v1、`z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，仅会话级 RAM 生效（Port 拦截扩展枚举写回原厂 setter）

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/gridunlk.wlm`。独立构建仍生成 `grid_unlock.wlm`。
- 菜单位置：设定 -> 扩展功能 -> 拍摄辅助 -> **参考线解锁**（直接显示开关和只读状态，无子页）
  - **参考线解锁**：按 OK 切换 **开启 / 关闭**
  - 开启后，直接回原厂 **d16（拍照网格）** / **g17（视频网格）** 菜单选择全部 9 种参考线（`3×3` / `4×4` / `2.35:1` / `1.85:1` / `5:4` / `4:3` / `1:1` / `16:9` / `90%`）
- 配置文件与日志：
  - `GRID.CFG`：格式为 `"<0|1> <p> <v>\r\n"`（开关 + 拍照/视频索引，`'_'` 为默认，`'0'..'8'` 为 9 种参考线），在 d16/g17 中切换约 1 秒内自动记忆；同时兼容旧版 2 字符格式
  - `GRID_UNLOCK.LOG`：启动状态日志
- 关闭解锁会保存关闭状态与最近一次读取的选择，退出 / 关机只还原原厂菜单与显示。原厂网格仍由机身控制。构图辅助的 2.39:1 框线独立于 d16/g17。

## 测试记录

- 宿主机测试：`python3 -B -m unittest discover -s plugins/grid_unlock/tests -v`（通过，3/3，含 6 组 C 测试：默认关闭与还原、开关开启与 d16/g17 自动记忆、换档后立即关开、`GRID.CFG` 恢复与退出保留、旧版格式与损坏配置安全回退、`GRID_TAKEN`/`GRID_FAILED`/旧版 Port `FX_ARGUMENT` 降级）
- 构建校验：`FENESTRA_SDK_DIR=../M6GA-Fenestra make plugins PLUGINS=grid_unlock`（通过，portable EL0，`required=0x370000`）
- 真机测试（Nikon Z6III C2.01，SD 卡槽 `B:`，底座 `M6GA-Fenestra` v0.4.0-alpha.2-dev `e2896b3`）：
  - 与 `lang_switch.wlm` 同启多插件稳定加载、无 `E9` / 缺字 / 截断：通过（开启状态显示为「`d16/g17 已解锁`」）
  - 开关开启后原厂 d16 / g17 全部 9 档显示、预览图与自动记忆：通过
  - 关闭开关与关机自动还原原厂菜单（不触发安全模式）：通过
  - 卡槽读写（`GRID.CFG` / `GRID_UNLOCK.LOG`）：通过

## 更新日志

### 未发布

- [fixed] 更换参考线后立即关闭解锁，再开启时恢复刚选的档位。新增宿主机回归，待真机复验。

### v0.1.1 (2026-12-26)

- 分类页直接注册开关和只读状态，移除子页及模拟选择项。参考线仍在原厂 d16 / g17 选择，保留旧版拍摄辅助到照片功能的开关回退。旧版无菜单 v2 时使用标准开关。待真机复验。

### v0.1.0 (2026-12-26)

- 修复参考线配置短读和只读文件服务的写权限判断，服务忙时重试。
- 初始版本，接入 M6GA-Plugins v1 规范与 `camera.display.grid` v1（`GRID_SET_UNLOCK`）。
- 交互对齐 `z63rt`：插件菜单仅提供「开启 / 关闭」开关，具体参考线在原厂 d16 / g17 菜单选择并自动记忆到 `GRID.CFG`。
- 开启状态文案精简为 `状态: d16/g17 已解锁`（避开 Z6III 原厂字库缺失的 `厂` 字与 `menu2` 选项槽位截断）。
- 菜单挂载到「拍摄辅助」（`FXH_PLACE_ASSIST`），并在旧版 Port 返回 `FX_ARGUMENT` 时自动回退到「照片功能」。
- `GRID_SET_UNLOCK` 失败时补调 `GRID_STATUS` 区分 `GRID_TAKEN` 与 `GRID_FAILED`；旧版 Port 不支持时明确提示「需要新版 Port」。
- 随插件内置 `port_grid.h` 线协议头文件与宿主机单元测试。
