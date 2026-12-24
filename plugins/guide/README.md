# guide（手持辅助）

手持拍像素位移连拍和长曝光时的辅助，用于尼康 Z6III（C2.01）。

- 菜单：设定菜单 › 扩展功能 › 照片功能 › **手持辅助**，四行：开关、稳定像素位移、记录、状态。
- 开关：连拍或长曝光期间屏幕保持亮着，并显示一个方框和一个点。点表示现在比第一张偏了多少，尽量让它留在框里。
- 稳定像素位移：原厂在像素位移时关掉机身防抖，打开后防抖照常工作。只改防抖芯片内存里的参数，关闭或关机后恢复；改之前先把原来的参数存到卡上。
- 卡上的文件（`A:\FENESTRA\`）：`GUIDE.CFG` 设置，`GUIDE.LOG` 日志，`VRPARn.DAT` 芯片原来的参数，`GUIDEn.DAT` 按“记录”时保存的数据。
- 合成照片用电脑上的 [z6iii-handheld-pixel-shift](https://github.com/Make-Z63-Great-Again/z6iii-handheld-pixel-shift)。
- 点的移动量只在 120 mm 标定过，其他焦距的比例可能不准。
- 需要 `camera.stabilizer.guide`、`card.files`（写入）和 `z63.menu`。可以和“构图辅助”同时使用。

模块只通过有名字的服务工作，不含固件地址，不写相机闪存。所有选项默认关闭，不打开就不改变拍摄。

构建：`python -B scripts/build_plugin.py guide --compile`（需要 `FENESTRA_SDK_DIR`）。
