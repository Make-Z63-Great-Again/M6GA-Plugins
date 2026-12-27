# Fn3 自定义控制（fn3）

Nikon Z6III（C2.01）Fn1+Fn2 组合键自定义控制插件，默认关闭。插件负责配置、分配同步与回调。Port 校验机型、按键分发路由和设置权限。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座为 M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。还需支持 Fn3 输入回调与已校验路由。版本号或绑定成功本身不能证明支持。
- 必需服务为 `camera.plugin.callback` v1、`camera.controls.fn3` v1、`z63.menu` v1（使用 Menu2 协议）和 `z63.gate` v1。
- 每次启动和重新启用时通过 `REPORT_SIZE` 查询报告长度和路由标识。插件核对服务应答，Port 负责机型、原厂前像、三个分配键与运行中路由的验证。缺少站点表、仅返回长度的旧版服务、标识不匹配均保持关闭，不读写配置或分配。
- 冲突插件：无
- 闪存 / NVM：不写入；配置保存于 `FN3.CFG`（默认关闭）

## 功能与使用

- 安装文件为 `FENESTRA/PLUGINS/fn3.wlm`。在「设定 › 扩展功能 › 拍摄辅助 › Fn3 自定义控制」切换 `fn3.gate`（仅总开关）。同时通过 `z63.menu` v3 注册 `KEY_SHORTCUT`（`FX_Z63_M3_KEY_FN3`，条件绑定动态门控编号），保留原厂受管键校验。分配记录与开关分开管理，重新加载后需再次开启。
- 首次安装还需提供 `FENESTRA/FN3.CFG`，内容为单字节 ASCII `0`，不带换行。已有文件请保留。先打开开关，再进入「自定义设定菜单」的 f2、f3 或 g2，选择「Fn3 自定义控制」。配套 Alpha 5 Port 提供以下选项。支持输入但没有分配接口的旧 Port 仅显示状态。

| 原厂页 | 可选操作 |
| --- | --- |
| f2 拍摄 | 无、AE/AF锁定、AF-ON、虚拟水平、白平衡、设定优化校准 |
| f3 回放 | 无、保护 |
| g2 视频 | 无、虚拟水平、白平衡 |

- 返回或取消不改变分配。确认后保存，星号标记已保存的选项。即使首次选择的值与当前值相同（包括「无」），也能完成分配。重复确认同一分配不会重复写文件。按住组合时要先松开两键。分配失败时关闭报告、撤销仍归插件管理的设置，检查配置文件后重新开启。短暂失去就绪状态后，旧列表里尚未处理的选择会失效，须重新确认。
- 插件先注册开关，再通过 `z63.gate` 查询动态编号。开关请求被拒绝时恢复原显示。输入路由或配置读取失败时撤销本次开启请求。旧版服务缺少必需能力时保持关闭。
- 仅在 APP_READY、挂载、主开关、功能开关、受管设置保护和输入路由均就绪时处理分配。单按 Fn1 或 Fn2 保持原功能。同时按下会产生 Fn3，先松一键后需全松才开始下一次组合。
- 缺失、损坏或显式禁用的配置保持关闭。初始单字节 `0` 在开关打开后等待分配，首次保存并核验成功才启用。兼容旧单字节 `1` 及带 CRC32 的 28 字节记录。完整启用记录须至少有一项有效分配，掩码外的键保持原值。有效分配值可以为零。
- 通过 `FN3.NEW` 写入并读回，再将旧文件转为 `FN3.BAK`，替换失败时尝试还原。配套 Port 在恢复、保存和启用时核对主文件，不在空闲时轮询文件。发现主文件被替换或无法确认还原时，停止报告并等待重新开启。两次重命名之间若断电或移卡，可能只留下备份。下次启动不从备份自动启用。停用时撤销仍由插件持有的设置，保留之后由用户更改的值。

## 测试记录

- 在插件仓根目录用以下 PowerShell 命令构建。`$py` 指向 Python 3.12，`FENESTRA_SDK_DIR` 指向配套 Port。插件编译不需要原厂镜像、`CPATH` 或 `fn3_layout.h`。仅 Port 从校验后的原厂镜像生成 `fn3_sites.h`。

```powershell
& $py -B -m unittest discover -s plugins/fn3/tests -v
& $py -B scripts/build_plugin.py fn3 --compile
if ($LASTEXITCODE) { throw 'Fn3 build failed' }
$env:FENESTRA_FN3_WLM = (Resolve-Path build/fn3/fn3.wlm).Path
$env:M6GA_PLUGINS_DIR = (Resolve-Path plugins).Path
```

- 在配套 Port 仓设置本地 `FENESTRA_Z63_ORIGINAL` 和 `FENESTRA_LLVM_BIN`，保留以上环境变量，运行 `& $py -B -m unittest tests.test_ms_fn3_debug tests.test_fn3_input -v`。联合测试通过 Port 的菜单分发、动态闸门、回调及 Fn3 服务，验证开关、原厂页投影、列表确认与取消、受管恢复、保存失败回滚、旧版应答和缺表拒绝。三页共 11 个选项通过菜单回调提交，设置与文件由内存后端模拟。`test_standard_wlm` 使用 Unicorn 加载并重定位标准包，逐次比对宿主服务请求。原厂按键处理器另行离线回放。未进行真机验收。

## 更新日志

### 未发布

- [fixed] 拒绝启用但没有有效分配的完整配置。保存时丢失主文件或回滚失败后清除过期状态，需配套使用包含存储复核的 Port。
- [fixed] 普通 `--compile` 生成可查询配套服务的 WLM，移除对本地生成头和旧投影代码的依赖。运行时未核对通过的服务不能接收分配、配置或启用请求。
- [fixed] 核对配套 Port 输入路由，仅在受管设置恢复成功后开启报告。保留单键，修复部分分配误清零和保存失败后无法重试。
- [changed] 配套 Alpha 5 在原厂 f2、f3、g2 页面支持首次分配与改选。只有开关放在扩展功能中，旧 Port 保持只读。尚未进行真机验收。

### v0.1.0 (2026-12-26)

- 空轮询不再误确认。校验请求、安装结果和配置长度，异常时保留原按键行为。
- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`camera.plugin.callback` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.controls.fn3` v1 对齐 `dev-all-features-20261224`）。
- 对缺失的本地生成表 `fn3_layout.h` 增加 `__has_include` fail-closed 保护。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
