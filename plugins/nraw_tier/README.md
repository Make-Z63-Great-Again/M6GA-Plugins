# nraw_tier

Nikon Z6III C2.01 的 N-RAW 档位、码率预算、6K Open Gate 安全上限、剩余时长行策略与菜单插件。默认为关闭（`switch.default=false`）。

## 运行时

- 插件通过 `camera.video.codec_nraw` v2 打开同一 owner/token 服务，先读 72 B STATUS，再以 `expected_revision` 发送 396 B `FxZ63NrawPolicySet`。策略包含档位映射、Open Gate 映射、factor 表、几何上限和行缩放参数；Port 不保存第二份 N-RAW 策略表。
- UI 提供基础/精细/标准/高画质四档。选择后发送 v2 SET，忙时有限重试；关闭、STOP、capability/stale 或绑定 detach 都清理到原厂直通。
- 配置仍为 `A:/DCIM/100NCZ63/b_nraw.cfg`（20 B）。只有用户触发恢复且 UI 进入就绪态后才打开 `card.files`，APP_READY 前没有卡 I/O。
- Port 保留：`nraw_routes.S` 两处固定 hook、stock 调用桩、请求副本与 `+0x88` 写回、owner/token lease、6K 写越界安全上限（在插件缺席时也会把 4040 行 6K 的 index >1 降到 1）。

## 策略与数据

`include/nraw_tier_policy.h` 和 `src/nraw_tier_policy.c` 是纯 C11 策略：

- factor 表 `10,20,30,40,50,60,70,15,25`，按 `factor * width * height / 80` 向上对齐 512 B。
- Lease 映射：Fine 将 stock High(2) 降到 1；Basic 将 stock Normal(7) 降到 0；High 在 6K Open Gate 映射到 8 并受 6,753,792 B 上限封顶到 1。
- 剩余时长 46 行按 High/Normal 行对插值 `norm + (high - norm) * (factor - 15) / 15`；仅 MovieFileType 6 生效。
- `nraw_tier_policy_config()` 输出完整 `camera.video.codec_nraw` v2 参数，模块不复制 port 的业务逻辑。

## 验证

- `python -B tests/run_tests.py`（设 `FENESTRA_SDK_DIR` 指向 M6GA-Fenestra 工作树）：策略 176 项、模块状态机 legacy/modern/codec/disable 四组 fixture 均通过。
- `python -B tools/check_public_export.py`：0 违规。
- 可移植 `.wlm` 由 Fenestra `fenestra.py module` + LLVM `-Werror` 编译。
- 未在 QEMU/真机验证真实 N-RAW 录制、Open Gate 录速与回放；这些不能由 host 或 QEMU 替代。
