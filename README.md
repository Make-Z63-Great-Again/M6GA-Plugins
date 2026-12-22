# 镜头特效 / Lens Effects（Nikon Z6III C2.01，Fenestra 外部模块）

[中文](#中文) · [English](#english)

## 中文

在相机把照片压缩成 JPEG 之前，直接在机内加上微缩景观、柔光和单色保留效果。RAW 数据不在处理范围内。

> 状态：0.2.0，**还没有在真机上测过**。算法在电脑和模拟器上的结果逐字节一致；模拟器不能真正拍照，
> 所以"照片真的被处理"、耗时和各拍摄模式的覆盖范围都要以真机为准。

### 需要的版本

- Nikon Z6III，固件 C2.01；Fenestra Loader 加带 `z63.photo.finish` 服务的 C2.01 Port（分支 `c201-photo-service-20261221` 起）。
- 旧版 Port 上模块不会改动照片，状态行显示“需要新版 Port”。
- 可以和“照片 LUT”“镜头特效”“影像风格”同时使用，处理顺序固定为 LUT → 镜头 → 风格。
- **不要**和 0.1.0 版的“镜头特效”“影像风格”混用：旧版自己改固件指令，会和新版抢同一处。

### 使用方法

1. 把 `photofx.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 开机，进入 **设定菜单 › Fenestra › 外部模块**，确认"加载外部模块"是开启。
3. 进入 **镜头特效**，在某一行按 OK 切换：

| 行 | 选项 |
| --- | --- |
| 微缩 | 关闭、中间清晰、上方清晰、下方清晰。只留一条清晰带，其余逐渐变模糊，颜色略微加强，像拍模型 |
| 柔光 | 关闭、弱、中、强。亮部向周围溢出柔和的光，像加了柔光镜 |
| 留色 | 关闭、红、黄、绿、蓝。只保留一种颜色，其余变黑白 |
| 状态 | 等待拍摄、已处理几张和每张用时，或没有生效的原因 |

三种效果可以同时开。设置立即对之后拍的照片生效并保存，不用重启。

- 竖拍时，微缩的清晰带会按机身方向自动转过来。
- 可以和"影像风格"模块一起用：先做镜头特效，再加胶片色调和颗粒。
- 取景画面不会变，只有拍出来的 JPEG 会变。建议先用 RAW+JPEG 试，这样总有一份没处理的原片。
- 模块保存的文件：`PHOTOFX.CFG`（三位数字；第四个字符写 `C` 表示色度顺序相反）和 `PHOTOFX.LOG`（最近 16 张的记录）。

### 目前的限制

- 只处理 8 位 JPEG。HEIF 和其他 10 位格式会原样保留，状态行显示"此格式不处理"。
- 处理在 CPU 上进行，会增加每张照片的保存时间。高速连拍时建议关闭。
- 色度平面里 Cb、Cr 的先后还没有真机证据；如果留色选红却留下了蓝，请看上面的 `C`。
- 微缩方向取自处理那一刻的机身方向。拍完立刻转动相机，方向可能不对。
- 每个外部模块最多四行，所有模块合计最多 32 行。放不下的模块照常运行，但没有自己的菜单页，外部模块页的标题会写明有几个。

### 工作原理

机身的图像 DSP 程序里有一条"微缩"指令，但在 C2.01 主固件里没有找到调用它的代码，所以这里不用它，
而是自己在 CPU 上实现。

照片显影完成、压缩成 JPEG 之前，Port 的 `z63.photo.finish` 服务会依次调用登记过的模块，本模块排在 LUT 之后、
胶片风格之前。模块自己不含照片流程的固件地址，也不改固件指令。

- **微缩**：三层由细到粗的模糊，按到清晰带的距离混合。
- **柔光**：取出亮部，做两层大范围模糊，再像二次曝光那样叠回去，纯白不会溢出。
- **留色**：按色相查表决定保留多少颜色，边缘平滑过渡；红色范围避开了肤色。

模糊层只保留当前行附近的数据，整个模块的工作内存约 0.6 MB。
挂钩由 Port 管理：全部关闭或关机时恢复原指令，原指令与 C2.01 不一致时不安装。

### 编译与测试

```
EG=<C2.01 原厂 EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/photofx.c -o check_pc && ./check_pc
clang -O2 -Isrc/core tests/photofx_pc.c src/core/photofx.c -o photofx_pc   # photofx_pc 输入.nv16 宽 高 微缩 柔光 留色 方向 输出.nv16
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Adds a miniature look, a mist filter and "keep one colour" inside the camera, just before a photo is compressed to
JPEG. The raw data is not part of it.

> Status: 0.2.0, **not yet tested on a real camera**. The processing gives byte-identical results on a PC and in
> the emulator. The emulator cannot take real photos, so whether photos are processed, how long it takes and
> which shooting modes are covered still have to be confirmed on the camera.

### Requirements

- Nikon Z6III with firmware C2.01, the Fenestra Loader, and a C2.01 Port that has the `z63.photo.finish` service (branch
  `c201-photo-service-20261221` or later). On an older Port the module leaves photos alone and says so in its status row.
- Works together with Photo LUT, Lens Effects and Film Look; the order is always LUT, lens, look.
- Do **not** mix with version 0.1.0 of Lens Effects or Film Look: those patch the same firmware place themselves.

### Use

1. Put `photofx.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Open **Setup menu › Fenestra › 外部模块** (external modules) and make sure loading is switched on.
3. Open **镜头特效** and press OK on a row to change it:

| Row | Choices |
| --- | --- |
| 微缩 miniature | off, sharp band in the middle, higher, lower; everything else fades into blur |
| 柔光 mist | off, weak, medium, strong; light spreads softly out of bright parts |
| 留色 keep one colour | off, red, yellow, green, blue; the rest turns black and white |
| 状态 status | waiting, how many photos were processed and the time for each, or why nothing happens |

The three can be combined, and with the Film Look module too (this one runs first). Settings apply to the next photo
and are saved. With the camera held upright the sharp band turns with it. The live view does not change. Start with
RAW+JPEG so there is always an untouched original.
Files: `PHOTOFX.CFG` (three digits; a fourth character `C` swaps the chroma order) and `PHOTOFX.LOG` (the last
16 photos).

### Limits

- 8 bit JPEG only; HEIF and other 10 bit pictures are left as they are.
- It runs on the CPU, so saving each photo takes longer. Switch it off for fast bursts.
- The order of Cb and Cr in memory has no camera evidence yet; if red is chosen and blue stays, try the `C` above.
- The band follows the camera's posture at the moment of processing, not of the exposure.
- A module has at most four menu rows and all modules together 32; later modules may be cut short.

### How it works

The camera's picture DSP has a miniature command, but no code that sends it was found in the C2.01 main firmware, so
these effects are own code on the CPU. The Port's `z63.photo.finish` service calls the module after a colour
LUT and before the film look; the module holds no firmware address of the photo pipeline. Blurred
copies are made row by row just ahead of the output, so the work area is about 0.6 MB. The Port owns
the hook and puts the firmware instruction back when everything is off and at power-off.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
