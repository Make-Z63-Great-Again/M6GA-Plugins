# Project LuoTianyi (`luotianyi`)

将**海边城 1.00**（录音底噪滤波与内置联动峰值保护）和**夏日无尽蓝 1.0.0**（只读双声道输入峰值 dBFS 电平表）合并为同一个 EL0 插件，机内页面标题与菜单名为 **Project LuoTianyi**，插件 ID 为 `luotianyi`。

## 维护者

- @ShuGuangP

## 支持环境与依赖

- 机身与固件：Nikon Z6III C2.01，EL0 Portable 模块。
- 配套底座：M6GA-Fenestra `port-c15-hplus-20270101` + 配套 Port PR（版本标记 `v0.5.4-beta.3`，提供 `camera.audio.record` 的 `NF_QUERY`/`NF_SWITCH` 扩展操作码，以及 `camera.display.scene` 的电平表绘制与峰值读取支持）。
- **必须与该配套 Port 构建的 `BOOT.BIN`（Core + Port 捆绑）配套使用**，不能与原版 `v0.5.4-beta.2` 或更早的 `BOOT.BIN` 交叉搭配。`min_port_version` 为 `v0.5.4-beta.3`。
- 依赖服务：
  - `service:card.files`
  - `service:camera.audio.record`（v1，仅海边城底噪滤波开启时绑定）
  - `service:camera.display.scene`（v1，夏日无尽蓝只读峰值 `SB_READ` 与数字绘制）
  - `service:z63.menu`
- 冲突声明：`noise_filter`。请勿同时开启独立的 `noise_filter`、旧版独立海边城或旧版 `sblue` 插件。本插件 `card_stem` 为 `luotian`，官方打包文件名为 `luotian.wlm`。

## 功能与使用

入口：**设定 › 扩展功能 › 视频功能 › Project LuoTianyi**。扩展功能菜单只包含 ON/OFF 总开关与只读状态，不含任何参数档位选择。

- **扩展总开关「Project LuoTianyi」**：默认关闭。关闭时停用本插件运行并释放全部绑定；开启后进入插件菜单页。本插件当前只使用两个 ON/OFF 子开关，均只挂在扩展功能页，因此无需原厂菜单选择槽位（`native_menus` 为空，理由：机身原厂不存在对应的「底噪滤波 + 自定义电平表」统一组合功能，且两个子开关本身均为 ON/OFF 类型而非参数选择）。
- **第 1 行「海边城底噪滤波」**：默认关闭。按 OK 开启/关闭海边城 1.00 滤波与内置联动峰值保护（24 Hz 低切、4 个固定陷波、约 -1.80 dBTP 联动限峰、NEON 加速），保存为 `LTY01.CFG`（`L11`/`L10`）。
  - **接口占用语义**：只在开启底噪滤波的请求下打开 `camera.audio.record`；关闭该行开关或停用本插件时会先发送 `NF_SWITCH` 关闭滤波，再立即关闭 `camera.audio.record` 绑定，把录音接口还给其他插件。
- **第 3 行「夏日无尽蓝电平表」**：默认关闭。按 OK 独立开启/关闭电平表；只读 `camera.display.scene` 的量化前双路输入峰值，**绝不修改 PCM 样本，也不绑定 `camera.audio.record`**。因此单独开启电平表时不会占用音频处理接口，可与其它录音处理插件并存。保存为 `LTY02.CFG`（`S11`/`S10`）。
- **只读状态行**：显示底噪滤波运行状态（含是否接口空闲）、电平表运行状态、联动保护门限，以及接口被其他插件占用或配置保存失败的提示。
- **诊断日志**：运行状态写入 `FENESTRA/luotianyi.LOG`；海边城分段诊断沿用 `L8xxxxxx.BIN` 与 `LT8INDEX.BIN`。
- 安全约束：不写相机 Flash/NOR/NAND/NVM；不在 `APP_READY` 之前进行卡 I/O。

## 测试记录

- **离线测试**：
  - 单 WLM 交叉编译与 `m6ga.plugin/v2` 清单/README 校验通过（`--channel beta`）。
  - 配套 Port 与 Core + Port 捆绑 `BOOT.BIN` 交叉编译通过，`check_public_export.py` 0 违规。
  - 录音会话与路由相关 Port 主机测试通过。
  - 海边城 1.00（提交 `1e447f369925bae651bc563c0c3369df9a2398d1`）与夏日无尽蓝 1.0.0（提交 `df39a13cb0fd7005eb6b279dee116aa88a898e10`）均只保留了各自已独立定型的 DSP/绘制算法；合并逻辑只改了菜单整合与服务绑定生命周期。
- **实机测试**：合并后的单 WLM + 配套 Port **尚未完成真机联合验收**。独立版状态：海边城 1.00 独立版已通过真机回归（停录立即关机可能遗漏末次诊断的已知限制保留）；夏日无尽蓝 1.0.0 独立功能已由用户确认真机验收通过。两者整合版在 `dev` 分支联测，`compat.verified_hardware` 留空。

## 更新日志

### v0.2.0 (2027-01-02)

- [added] 将海边城 1.00 与夏日无尽蓝 1.0.0 合并为单一 `luotianyi` 插件（页面与菜单名 `Project LuoTianyi`），两个功能独立开关、均默认关闭。
- [added] 只开电平表时不占用 `camera.audio.record`；关闭底噪滤波立即关闭滤波并释放录音服务绑定。
