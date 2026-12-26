# Fn3 自定义控制（fn3）

Nikon Z6III（C2.01）Fn1+Fn2 组合键自定义控制插件，默认关闭。插件负责 `FN3.CFG` 编解码、原厂前像校验策略、安装/恢复状态机、按键分配同步与失败回滚。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:camera.plugin.callback` v1、`service:camera.controls.fn3` v1
- 冲突插件：无
- 闪存 / NVM：不写入；配置保存于 `FN3.CFG`（默认关闭）

## 功能与使用

- 插件放置：`FENESTRA/PLUGINS/fn3.wlm`
- 功能说明：
  - `FN3.CFG` 为 `0` 或缺失时保持关闭。
  - 原厂布局表 `fn3_layout.h` 由 `host/z63_fn3_layout.py` 在本地构建时从原厂固件生成，不提交到本仓库；未提供时自动按 fail-closed 占位编译，拒绝修改任何原生表项。
- 真机验收关注点：`DIAG.TXT` 中的 `fn3_state`、`fn3_applied`、`fn3_cfg`、`fn3_cfg_valid_mask`、`fn3_save_rc`，以及单键与 Fn1+Fn2 组合键响应。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/fn3/tests -v`（通过，3/3：清单/README/无越界校验、`fn3_policy.c` `FN3.CFG` 编解码/CRC 校验/按键路由测试）
- 构建校验：`python -B scripts/build_plugin.py fn3 --compile`（通过，portable EL0，`required=0x310000`；未附带本地 `fn3_layout.h`，按 fail-closed 占位编译）
- 待扩展 Port / 真机验证：Nikon Z6III C2.01 上配合提供 `camera.controls.fn3` 的 Port 与本地生成的 `fn3_layout.h` 验证安装、配置持久化、单键/组合键与回滚。

## 更新日志

### 未发布

- [fixed] 缺少本地布局时直接拒绝请求，不打开 Fn3 服务，不读取配置。构建时检查 C2.01 表项数量，运行时拒绝无效的报告长度，保留原厂前像校验。配置关闭、缺失或无效时不启动安装。
- [compat] 组合键仍阻塞。历史布局头不能替代 Port 配套的站点表，回调投递、设置同步和配置持久化也有待联调。

### v0.1.0 (2026-12-26)

- 空轮询不再误确认。校验请求、安装结果和配置长度，异常时保留原按键行为。
- 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/fenestra_z63_sdk.h`（`camera.plugin.callback` v1 对齐 `M6GA-Fenestra` v0.4.0-alpha.3，`camera.controls.fn3` v1 对齐 `dev-all-features-20261224`）。
- 对缺失的本地生成表 `fn3_layout.h` 增加 `__has_include` fail-closed 保护。
- 服务依赖统一使用 `service:` 前缀，补充 `Makefile`、标准 `README.md` 与宿主机测试。
