# Fn3

Port 只保留 `fn3_report.S`、8 字节报告状态槽和受门控的特权原语。
本插件负责 `FN3.CFG` 编解码、stock 前像策略、安装/恢复状态机、按键分配恢复和失败回滚。
布局表由 `host/z63_fn3_layout.py` 在本地构建时从 C2.01 原厂 EG 生成，不进入本仓。

依赖服务：`camera.plugin.callback`、`camera.controls.fn3`。
默认关闭；`FN3.CFG` 为 `0` 或缺失时不启用组合键。
真机验收查看 `DIAG.TXT` 的 `fn3_state`、`fn3_applied`、`fn3_cfg`、`fn3_cfg_valid_mask`、`fn3_save_rc`，并实际验证单键与 Fn1+Fn2。
