# 镜头特效 / Lens Effects（Nikon Z6III，Fenestra 便携模块）

[中文](#中文) · [English](#english)

## 中文

在相机把照片压缩成 JPEG 之前，直接在机内加上微缩景观、柔光和单色保留效果。RAW 数据不在处理范围内。

> 状态：0.3.0 便携版，**目前还不能在相机上用**，原因见“便携版”。原生版 0.2.0 保留在分支 `dev-photofx`，也还没有在真机上测过。

### 便携版（`dev-photofx-portable` 分支）

从 0.3.0 起，本模块按 Fenestra 原版的做法改成便携模块：在 EL0 运行，只通过有名字的服务工作，不含固件地址，也不改固件指令。

- **还缺的东西：**
  - 服务 `camera.photo.finish`。现有 Port 都没有。合约在 `include/port_photo_finish.h`，说明在 `docs/PORT_SERVICE.md`。
  - Port 的 SIMD 能力（算法用到浮点和向量）。现有的 C2.01 Port 没有声明这项能力，会拒绝加载本模块。
  - `card.files` 的写入。现有的 C2.01 Port 只能读，设置和日志保存不了，关机后恢复成卡上的设置。
- 模块能加载但缺照片服务时，菜单照常显示，状态为“需要新版 Port”，照片不变。
- 菜单：Port 有 `z63.menu` v2 时放在照片拍摄菜单里，否则用 Fenestra 标准页面。选项的值最多显示 12 个字符。
- 内存：模块映像约 1.5 MiB（模糊层和行缓存 0.6 MB，照片行缓冲 0.55 MB，提前读取的缓冲 0.2 MB）。照片每次只复制若干行，不会整张读进来。三个照片模块合计约 4.0 MiB，有的 Port 把所有插件合计限制为 4 MiB。
- 和原生版不同：处理有时限（最多 30 秒）。超时或处理中关机时，那张照片可能只处理了一部分，状态行会显示超时。
- 已测（2026-12-22，都在电脑上）：用模拟的 Fenestra Core 和照片服务，13 种尺寸的照片（最大 8256×5504）、多组设置的结果与原生版的整张处理**逐字节相同**；
  也测了服务缺失、只读卡、中途超时、没有及时领取、处理中停止、设置保存和读回。相机用的 AArch64 代码在裸 QEMU 虚拟机里启动、显示菜单、响应按键正常（没有处理照片）。
  **没有在相机固件的模拟器里测过，也没有在真机上测过。**

### 需要的版本

- Nikon Z6III，固件 C2.01；Fenestra Loader，加一个提供上述服务和能力的 Port（目前还没有）。
- 可以和“照片 LUT”“镜头特效”“影像风格”同时使用，处理顺序固定为 LUT → 镜头 → 风格。
- **不要**和这几个模块的原生版混用。

### 使用方法

1. 把 `photofx.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 开机，进入 **设定菜单 › Fenestra**，确认外部模块允许加载。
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
- 处理在 CPU 上进行，会增加每张照片的保存时间。单张要几秒。用新版 Port 时，连拍的照片不处理，状态行显示“连拍时不处理”；旧版 Port 会让连拍的每张都排队等待，相机看起来像卡死，请先关闭再连拍。
- 色度平面里 Cb、Cr 的先后还没有真机证据；如果留色选红却留下了蓝，请看上面的 `C`。
- 微缩方向取自处理那一刻的机身方向。拍完立刻转动相机，方向可能不对。

### 工作原理

机身的图像 DSP 程序里有一条"微缩"指令，但在 C2.01 主固件里没有找到调用它的代码，所以这里不用它，
而是自己在 CPU 上实现。

照片显影完成、压缩成 JPEG 之前，Port 的 `camera.photo.finish` 服务会把照片依次交给登记过的模块，本模块排在 LUT 之后、
胶片风格之前。模块自己不含照片流程的固件地址，也不改固件指令。

- **微缩**：三层由细到粗的模糊，按到清晰带的距离混合。
- **柔光**：取出亮部，做两层大范围模糊，再像二次曝光那样叠回去，纯白不会溢出。
- **留色**：按色相查表决定保留多少颜色，边缘平滑过渡；红色范围避开了肤色。

模糊层只保留当前行附近的数据，工作内存约 0.6 MB，另有照片行的缓冲。
挂钩由 Port 管理：没有模块登记时恢复原指令。

### 编译与测试

```
bash build.sh <Fenestra 源码目录> [输出目录]           # 用 M6GA-Fenestra 提交 5d098dc 编译核对过，不需要相机固件
bash tests/run_tests.sh <Fenestra 源码目录> <结果目录>   # 全部电脑测试，要在 git 仓库里运行（MinGW gcc）
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/photofx.c -o check_pc && ./check_pc
clang -O2 -Isrc/core tests/photofx_pc.c src/core/photofx.c -o photofx_pc   # photofx_pc 输入.nv16 宽 高 微缩 柔光 留色 方向 输出.nv16
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Adds a miniature look, a mist filter and "keep one colour" inside the camera, just before a photo is compressed to
JPEG. The raw data is not part of it.

> Status: 0.3.0, portable, **cannot be used on a camera yet**; see "Portable version". The native version 0.2.0 stays on
> branch `dev-photofx`; it has not been tested on a real camera either.

### Portable version (branch `dev-photofx-portable`)

Since 0.3.0 this is a portable module, the way upstream Fenestra does it: it runs at EL0, works only through named services,
holds no firmware address and patches nothing.

- **What is missing:**
  - The service `camera.photo.finish`. No Port has it yet. The contract is `include/port_photo_finish.h`,
    explained in `docs/PORT_SERVICE.md` (Chinese).
  - The Port's SIMD capability (the processing uses floating point and vectors). Today's C2.01 Port does not advertise it and
    refuses to load the module.
  - Writing in `card.files`. Today's C2.01 Port only reads, so settings and logs cannot be saved.
- Where the module loads but the photo service is missing, the menu still appears with the status 需要新版 Port (needs a newer
  Port), and photos are left alone.
- Menu: in the photo shooting menu where the Port has `z63.menu` v2, else the standard Fenestra page. Values show at most 12
  characters.
- Memory: the module image takes about 1.5 MiB (0.6 MB blurs, 0.55 MB picture rows, 0.2 MB rows read ahead). Only a few rows of a photo are copied at a time. The
  three photo modules together take about 4.0 MiB; some Ports limit all plugins together to 4 MiB.
- Different from the native version: there is a time limit (at most 30 s). After a timeout, or at power-off during processing,
  that photo may be processed only in part; a timeout is shown in the status row.
- Tested on 2026-12-22, on a PC only: against a stand-in for the Fenestra Core and the photo service, photos of 13 sizes (up to
  8256×5504) with several settings came out **byte-identical** to the native version's whole-picture code. Also: service
  missing, read-only card, timeout half way, picture not taken in time, stop while busy, settings saved and read back. The
  AArch64 code starts, shows its menu and answers presses on a bare QEMU machine (no photos there). **Not tested in the camera
  firmware emulator and not on a camera.**

### Requirements

- Nikon Z6III with firmware C2.01, the Fenestra Loader, and a Port with the services and the capability above (there is none
  yet).
- Works together with Photo LUT, Lens Effects and Film Look; the order is always LUT, lens, look.
- Do **not** mix with the native versions of these modules.

### Use

1. Put `photofx.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Open **Setup menu › Fenestra** and make sure external modules may load.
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
- It runs on the CPU, so saving each photo takes longer. One photo takes seconds. With a current Port, photos of a burst are left as they are (status 连拍时不处理). With an older Port every photo of a burst waits in line and the camera seems to hang: switch it off before a burst.
- The order of Cb and Cr in memory has no camera evidence yet; if red is chosen and blue stays, try the `C` above.
- The band follows the camera's posture at the moment of processing, not of the exposure.

### How it works

The camera's picture DSP has a miniature command, but no code that sends it was found in the C2.01 main firmware, so
these effects are own code on the CPU. The Port's `camera.photo.finish` service hands the photo to the module after a colour
LUT and before the film look; the module holds no firmware address of the photo pipeline. Blurred
copies are made row by row just ahead of the output, so the work area is about 0.6 MB. The Port owns the hook and puts the firmware
instruction back when no module is registered.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
