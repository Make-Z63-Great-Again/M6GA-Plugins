# filmlook（影像风格）

在尼康 Z6III（C2.01）把照片压缩成 JPEG 之前加上色调、颗粒和去雾。RAW 不受影响。

- 菜单：设定菜单 › 扩展功能 › 照片功能 › **影像风格**，四行：风格（沉稳、鲜艳、柔和、负片、电影、琥珀、黑白）、噪点（弱、中、强 × 细、粗）、通透（弱、中、强）、状态。
- 只处理单张和自拍的 8 位 JPEG。连拍的照片和 HEIF 原样保存，状态行会说明。
- 单张从拍摄到存完约 4.5 到 6.5 秒。取景画面不变，只有拍出来的 JPEG 会变。
- 配方是自己写的，不是任何厂商的胶片模拟。
- 卡上的文件：`FILMLOOK.CFG` 设置，`FILMLOOK.LOG` 最近 16 张的记录。
- 需要 `camera.photo.finish`、`card.files`（写入）、`z63.menu`，以及 Port 的 SIMD 能力。

模块只通过有名字的服务工作，不含固件地址，不写相机闪存。所有选项默认关闭，不打开就不改变拍摄。

构建：`python -B scripts/build_plugin.py filmlook --compile`（需要 `FENESTRA_SDK_DIR`）。
