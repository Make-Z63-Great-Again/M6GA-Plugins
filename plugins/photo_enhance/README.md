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
- 菜单用 `z63.menu` v2，三行都在“照片”类：总开关，以及开关打开后才显示的两行档位。

## 档位

| 菜单 | 档位 | 实际作用（C2.01 静态核对） |
| --- | --- | --- |
| 延时曝光平滑 | 关 / 低 / 高 | 低、高会打开相机“延时视频”里的曝光平滑（`0x02000437`），并限制快门、光圈、ISO 每次写入的变化量，高比低更平缓。间隔拍摄自己的曝光平滑是另一个设置，不受影响。 |
| 长曝结束时间 | 原厂 / 延长 | 只改间隔拍摄页“预计结束时间”的计算：曝光够长时把长曝降噪的时间也算进去。不改变照片，也不会让相机多拍暗场。 |

- 从没选过档位时，不写任何相机设置，与以前相同。选过之后保存在 `PHOTOENH.CFG`，下次开机沿用。
- 选“关”、关掉总开关或正常关机，都会放回相机自己原来的设置。
- 录像中或非普通照片模式下，两行变灰；保存失败时退回原来的档位。
- 注意：选了低或高以后，凡是经过同一写入口的光圈、快门、ISO 设置也会被分步写入，
  手动调整可能一次到不了位。平时拍照请保持“关”。真机效果尚未验证。

## 验证

`python -B tests/run_tests.py` 运行策略与模块事务 host 测试；设置 `FENESTRA_SDK_DIR`
时模块测试会编译真实 `fenestra_sdk.h` 契约。`check_public_export.py` 必须 0 违规。
QEMU 与真机验收由整合批次统一执行。
