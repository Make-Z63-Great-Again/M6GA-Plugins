# grid_unlock（参考线解锁）

会话级覆盖尼康 Z6III（C2.01）拍照/视频参考线比例（含 `3x3`、`4x4`、`2.35:1`、`1.85:1`、`5:4`、`4:3`、`1:1`、`16:9`、`90%`），不写 NVM / 闪存。

- 菜单：设定菜单 › 扩展功能 › 照片功能 › **参考线解锁**，三行：拍照参考线、视频参考线、状态。
- 卡上的文件：`GRID.CFG` 设置，`GRID_UNLOCK.LOG` 日志。
- 关闭或停止模块时自动恢复机身原厂参考线设置。
- 需要 `camera.display.grid` v1、`card.files`（写入）和 `z63.menu`。

构建：`python -B scripts/build_plugin.py grid_unlock --compile`（需要 `FENESTRA_SDK_DIR`）。
