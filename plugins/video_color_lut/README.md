# video_color_lut

视频色彩 / LUT 插件骨架（阶段 1，无业务逻辑）。

- 插件 ID：`video_color_lut`，对应统一构建产物 `video_color_lut.wlm` 与
  `video_color_lut.manifest.json`。
- 默认状态：**关闭**（`switch.default=false`），符合新功能默认关约束。

## 依赖的 SDK 服务

本插件通过服务句柄调用，不持有任何固件地址：

- `z63.log_curve`：Log 曲线写入与恢复（DETECT / APPLY / RESTORE）。
- `z63.view_assist`：监看矩阵与曲线表查询 / 设置。
- `z63.tone`：白名单 DSID 键的读写。

## 迁移来源（阶段 3 计划）

来自 M6GA-Fenestra `src/platform/z63_c201/` 的纯业务部分：
`lut3d.c`、`assets/log_preload.c`（曲线数据）、`view_assist_runtime.c`、
`log_display.c`、`photo_log.c`。Port 侧只保留 `*_routes.S` 与 cave 写入原语，
见拆分设计文档 §1.2。

## 接口契约

- 入口：`src/module.c` 导出 `fenestra_module_entry`，WLM v2 / 入口 ABI 1。
- 构建：`scripts/build_plugin.py video_color_lut --compile`，需要
  `FENESTRA_SDK_DIR` 指向 M6GA-Fenestra 导出的 SDK 头目录（含
  `fenestra_sdk.h` 与 `fenestra.py`）。
- 无 FENESTRA_SDK_DIR 时仅做 manifest / 文件存在性校验，不产生二进制。

## 验收边界

本骨架只通过 host 侧 schema / 脱敏校验；未编译、未跑 QEMU、未上真机。
