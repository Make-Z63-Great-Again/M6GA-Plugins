# photo_enhance

Z6III C2.01 照片增强 portable ABI-1 WLM，默认关闭。

## 归属

- WLM 拥有曝光平滑、长曝暗电流、选择队列、失败回滚、菜单状态和 `PHOTOENH.CFG` 16 字节编解码。
- Port 只保留原厂设置/前像读取、薄 `camera.photo.enhance` v2 原语、`photo_enhance_routes.S` 两处 hook 以及 RAW 卡文件读写。
- 插件不包含固件地址、路由汇编或直接卡/Flash/NOR/NVM 访问。
- Port 的两处 hook 通过 `z63.gate` v1 的 `EVENT_POLL` 发布设置事件，不直接引用 Fn3 符号。

## 运行时接线

- 先打开 `z63.gate`；仅在 `GET(26)==1` 后打开 `camera.photo.enhance` v2。
- `STATUS` 返回原厂 stock 值和环境 flags；`CONFIG_READ`/`CONFIG_WRITE` 只在 APP_READY 后允许。
- WLM 解码配置、选择目标档位，通过 `WRITE_SMOOTHING` 写原厂开关，再以 `REPORT` 发布
  `flicker_limit_q8` 和 `lenr_units_floor`；失败时回滚 stock 并重新 `REPORT`。
- `FX_EVENT_STOP` 先恢复 stock 状态并 `CLEAR` hook，再按 photo → menu → gate 顺序关闭绑定。
- 菜单通过 `z63.menu` v1 注册 feature 26，状态包为 `flicker | (dark << 16)`。

## 验证

`python -B tests/run_tests.py` 运行策略与模块事务 host 测试；设置 `FENESTRA_SDK_DIR`
时模块测试会编译真实 `fenestra_sdk.h` 契约。`check_public_export.py` 必须 0 违规。
QEMU 与真机验收由整合批次统一执行。
