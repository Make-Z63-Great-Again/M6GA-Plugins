# vorient（视频方向数据）

给尼康 Z6III（C2.01）的视频写入旋转方向，竖着拍的视频在电脑和手机上直接竖着播放。画面不重新编码、不裁切。

- 菜单：设定菜单 › 扩展功能 › 视频功能 › **视频方向数据**，两行：方向（关闭、自动、顺时针 90 度、逆时针 90 度、旋转 180 度）和状态。
- 自动：配合新版 Port 按**开始录制时**（首帧视频写入时）的机身姿势按每个录制器实例（主录/代理）独立锁定方向，并写入带 `(tx, ty)` 平移的完整 ISO/IEC 14496-12 / QuickTime 36 字节 `tkhd` 显示矩阵（原矩阵非单位矩阵或宽高无效时 fail-closed 不修改）。只对之后开始的录制生效。
- 卡上的文件：`VORIENT.CFG` 设置，`VORIENT.LOG` 日志。
- 需要 `camera.video.orientation`、`card.files`（写入）和 `z63.menu`。

模块只通过有名字的服务工作，不含固件地址，不写相机闪存。所有选项默认关闭，不打开就不改变拍摄。

构建：`python -B scripts/build_plugin.py vorient --compile`（需要 `FENESTRA_SDK_DIR`）。
