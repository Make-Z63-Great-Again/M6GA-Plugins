# photolut（照片 LUT）

在尼康 Z6III（C2.01）把照片压缩成 JPEG 之前套用 `.cube` LUT，也可以让照片用相机自带的 N-Log 参数显影。RAW 不受影响。

- 菜单：设定菜单 › 扩展功能 › 照片功能 › **照片 LUT**，四行：照片 LUT（开启 N-Log 拍摄后是 N-Log LUT）、强度（100%、75%、50%、25%）、N-Log 拍摄、状态。
- LUT 放在卡上：普通照片用的放 `FENESTRA/LUTS/`，N-Log 照片用的放 `FENESTRA/LUTS/NLOG/`。只收三维 `.cube`，2 到 65 级；文件名用英文和数字，最长 63 个字符；每个文件夹最多 48 个。文件列表在模块启动时读取。
- 仓库不附带任何 LUT，请自备并遵守其许可。
- 只处理单张和自拍的 8 位 JPEG。连拍的照片、HEIF 和 HLG 原样保存，状态行会说明。取景画面不变。
- 照片带有是否按 N-Log 显影的标记；标记和 LUT 种类不一致时不套用。N-Log 照片的颜色还没有在真机上核对。
- 和“镜头特效”“影像风格”同时使用时，顺序固定为 LUT、镜头、风格。
- 卡上的文件：`PHOTOLUT.CFG` 设置，`PHOTOLUT.LOG` 最近 16 张的记录。如果红蓝对调，把 `PHOTOLUT.CFG` 第一行末尾加 `C` 后重启。
- 需要 `camera.photo.finish`、`card.files`（写入）、`z63.menu`，以及 Port 的 SIMD 能力；`camera.photo.log` 只有 N-Log 拍摄才用，没有时那一项不可用，其他照常。占内存约 2.0 MiB。

模块只通过有名字的服务工作，不含固件地址，不写相机闪存。所有选项默认关闭，不打开就不改变拍摄。

构建：`python -B scripts/build_plugin.py photolut --compile`（需要 `FENESTRA_SDK_DIR`）。
