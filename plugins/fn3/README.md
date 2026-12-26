# Fn3 自定义控制（fn3）

Nikon Z6III（C2.01）Fn1+Fn2 组合键自定义控制插件，默认关闭。插件负责配置、分配同步与回调。Port 校验机型、按键分发路由和设置权限。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.plugin.callback` v1、`service:camera.controls.fn3` v1
- 冲突插件：无
- 闪存 / NVM：不写入；配置保存于 `FN3.CFG`（默认关闭）

## 功能与使用

- 安装文件为 `FENESTRA/PLUGINS/fn3.wlm`。扩展功能（拍摄辅助，`FX_Z63_MENU_PLACE_CAT_ASSIST`）中注册 `fn3.gate` 总开关（默认关闭）；原厂 `f2`（`2/0x1E5`）、`f3`（`2/0x1EE`）、`g2`（`2/0x211`）自定义控制页仅投影只读状态行 `fn3.f2` / `fn3.f3` / `fn3.g2`，按键分配在原厂页面内完成，扩展功能不承载任何分配选择项。
- 启动后先注册 `fn3.gate` 再调用 `z63.gate` `LOOKUP("fn3.gate")` 获取动态门控码，切换开关经 `FX_Z63_GATE_SET` 同步给 Port；旧版 Port 拒绝 `z63.menu`、`z63.gate` 或动态原厂槽位时退避重试/仅禁用该槽位，不阻塞回调与回滚。尚未完成真机验收。
- 仅在 APP_READY、挂载、主开关、功能开关、受管设置保护和输入路由均就绪时处理分配。单按 Fn1 或 Fn2 保持原功能。同时按下会产生 Fn3，先松一键后需全松才开始下一次组合。
- 缺失、损坏或显式禁用的配置保持关闭。初始单字节 `0` 在功能开关打开后仅观察分配，首次有效更改保存成功才启用。兼容旧单字节 `1` 及带 CRC32 的 28 字节记录。重启只恢复有效掩码中的分配。
- 通过 `FN3.NEW` 写入并读回，再将旧文件转为 `FN3.BAK`，替换失败时尝试还原。两次重命名之间若断电或移卡，可能只留下备份。下次启动不从备份自动启用。停用时撤销仍由插件持有的设置，保留之后由用户更改的值。

## 测试记录

- 插件宿主回归用 `python -B -m unittest discover -s plugins/fn3/tests -v`，覆盖配置、无表拒绝、路由不匹配、回调、部分分配、失败回滚和重试。
- 在配套 Port 仓运行 `python -B -m unittest tests.test_ms_fn3_debug tests.test_fn3_input -v`。设置 `FENESTRA_Z63_ORIGINAL`、`FENESTRA_LLVM_BIN` 和 `M6GA_PLUGINS_DIR` 后可回放原厂输入处理器，并在宿主内存夹具内联测插件和服务。未进行真机验收。
- 使用配套 Port 的 `host/z63_fn3_layout.py` 校验本地原厂镜像并生成输入头，Port 构建时从同一路由生成 `fn3_sites.h`。两者均不提交。下列命令在插件仓根目录的独立 PowerShell 进程中运行，`$py` 为 Python 解释器。未提供输入头时普通编译仅得到拒绝启用的 WLM。

```powershell
$inc = (New-Item -ItemType Directory -Force build/fn3-input-headers).FullName
& $py -B "$env:FENESTRA_SDK_DIR/host/z63_fn3_layout.py" $env:FENESTRA_Z63_ORIGINAL "$inc/fn3_layout.h"
if ($LASTEXITCODE) { throw 'Fn3 layout verification failed' }
$env:CPATH = $inc
& $py -B scripts/build_plugin.py fn3 --compile
```

## 更新日志

### 未发布

- [fixed] 核对配套 Port 输入路由，仅在受管设置恢复成功后开启报告。保留单键，修复部分分配误清零和保存失败后无法重试。
- [compat] 旧菜单投影头不能授权输入路径。缺少运行时功能开关仍保持关闭，等待菜单集成和真机验收。

### v0.1.0 (2026-12-26)

- 空轮询不再误确认。校验请求、安装结果和配置长度，异常时保留原按键行为。
- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`camera.plugin.callback` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.controls.fn3` v1 对齐 `dev-all-features-20261224`）。
- 对缺失的本地生成表 `fn3_layout.h` 增加 `__has_include` fail-closed 保护。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
