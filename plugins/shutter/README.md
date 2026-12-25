# shutter（快门声）

用存储卡上自己的 WAV 文件替换尼康 Z6III（C2.01）电子快门的声音。

- 菜单：设定菜单 › 扩展功能 › 照片功能 › **快门声**，三行：声音、播放方式、状态。选好后约 1.2 秒生效。
- 声音文件：`A:\FENESTRA\SOUNDS\*.WAV`，16 位 PCM、8–48 kHz、单声道或立体声（自动转为 48 kHz 立体声），最长 1.5 秒并自动加 32 帧尾端淡出，文件名用英文字母和数字，最多列出 16 个。插件不带声音文件。
- 播放方式：间隔后完整播放（默认）、立即完整播放（配合新版 Port 支持慢门 ≥ 1/50 s 与 B 门不断音）、仅机身声音长度（支持原厂类型 A–E）。
- 卡上的文件：`SHUTSND.CFG` 设置，`SHUTTER.LOG` 日志。
- 机械快门没有测过。不要和 `wav_shutter` 同时启用。
- 需要 `camera.photo.wav_shutter` 第 2 版、`card.files`（写入）和 `z63.menu`。

模块只通过有名字的服务工作，不含固件地址，不写相机闪存。所有选项默认关闭，不打开就不改变拍摄。

构建：`python -B scripts/build_plugin.py shutter --compile`（需要 `FENESTRA_SDK_DIR`）。
