# 影像风格 / Film Look（Nikon Z6III C2.01，Fenestra 外部模块）

[中文](#中文) · [English](#english)

## 中文

在相机把照片压缩成 JPEG 之前，直接在机内加上胶片色调、胶片颗粒和去雾。RAW 数据不在处理范围内。

> 状态：0.1.0，**还没有在真机上测过**。算法在电脑和模拟器上的结果逐字节一致；模拟器不能真正拍照，
> 所以"照片真的被处理"、耗时和各拍摄模式的覆盖范围都要以真机为准。

### 使用方法

1. 把 `filmlook.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 开机，进入 **设定菜单 › Fenestra › 外部模块**，确认"加载外部模块"是开启。
3. 进入 **影像风格**，在某一行按 OK 切换：

| 行 | 选项 |
| --- | --- |
| 风格 | 关闭、沉稳、鲜艳、柔和、负片、电影、琥珀、黑白 |
| 噪点 | 关闭；弱、中、强 × 细、粗（胶片颗粒，只加在亮度上，中间调最明显） |
| 通透 | 关闭、弱、中、强（去雾；画面没有雾时不改动） |
| 状态 | 等待拍摄、已处理几张和每张用时，或没有生效的原因 |

设置立即对之后拍的照片生效并保存，不用重启。菜单字库里没有"胶、颗、粒、雾"，所以用了上面的叫法。

- 全部关闭时不改动固件；第一次打开某一项时才安装。
- 取景画面不会变，只有拍出来的 JPEG 会变。
- 建议先用 RAW+JPEG 试，这样总有一份没处理的原片。
- 模块保存的文件：`FILMLOOK.CFG`（三位数字；第四个字符写 `C` 表示色度顺序相反）和 `FILMLOOK.LOG`（最近 16 张的记录）。

### 目前的限制

- 只处理 8 位 JPEG。HEIF 和其他 10 位格式会原样保留，状态行显示"此格式不处理"。
- 处理在 CPU 上进行，会增加每张照片的保存时间。高速连拍时建议关闭。
- 色度平面里 Cb、Cr 的先后还没有真机证据；如果照片颜色明显不对（例如红蓝对调），请看上面的 `C`。
- 相机里回放用的小图可能来自另一条处理路径，看起来可能和 JPEG 不一样。

### 工作原理

照片流程最后一步有五处入口，每处都先调用同一个固件函数来填写图像描述（尺寸、行距、亮度和色度平面的地址）。
模块把这五处调用改到代码区 `0x41782000` 的一小段代码：先执行原函数，再处理这张图。

- **风格**：17×17×17 的三维查找表，用亮度和两个色度做三线性插值。配方是自己写的，不是任何厂商的胶片模拟。
- **噪点**：预先生成两张颗粒图，每 64×64 像素随机取一块，按亮度调整强度，每张照片的颗粒都不同。
- **通透**：用暗通道估计雾的分布和雾的颜色，平滑后按位置恢复对比度，最多两倍。

只改内存，关机时由 Port 还原。五处原指令必须和 C2.01 完全一致才会安装。

### 编译与测试

```
EG=<C2.01 原厂 EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/film.c -o check_pc && ./check_pc
clang -O2 -Isrc/core tests/film_pc.c src/core/film.c -o film_pc     # film_pc 输入.nv16 宽 高 风格 噪点 通透 种子 输出.nv16
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Adds a film colour look, film grain and haze removal inside the camera, just before a photo is compressed to
JPEG. The raw data is not part of it.

> Status: 0.1.0, **not yet tested on a real camera**. The processing gives byte-identical results on a PC and in
> the emulator. The emulator cannot take real photos, so whether photos are processed, how long it takes and
> which shooting modes are covered still have to be confirmed on the camera.

### Use

1. Put `filmlook.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Open **Setup menu › Fenestra › 外部模块** (external modules) and make sure loading is switched on.
3. Open **影像风格** and press OK on a row to change it:

| Row | Choices |
| --- | --- |
| 风格 look | off, calm, vivid, soft, negative, cinema, amber, black and white |
| 噪点 grain | off; weak, medium, strong × fine, coarse (luma only, strongest in the middle tones) |
| 通透 haze removal | off, weak, medium, strong (a picture without haze is left alone) |
| 状态 status | waiting, how many photos were processed and the time for each, or why nothing happens |

Settings apply to the next photo and are saved. With everything off the firmware is not changed. The live view
does not change. Start with RAW+JPEG so there is always an untouched original.
Files: `FILMLOOK.CFG` (three digits; a fourth character `C` swaps the chroma order) and `FILMLOOK.LOG` (the last
16 photos).

### Limits

- 8 bit JPEG only; HEIF and other 10 bit pictures are left as they are.
- It runs on the CPU, so saving each photo takes longer. Switch it off for fast bursts.
- The order of Cb and Cr in memory has no camera evidence yet; if colours are clearly wrong, try the `C` above.
- The small playback picture may come from another path and look different from the JPEG.

### How it works

Five places at the end of the photo pipeline call one firmware function that fills in the picture's descriptor.
The module points those calls at a short piece of code at `0x41782000`, which runs the original function and then
processes the picture in place. The look is a 17×17×17 table with trilinear interpolation, the grain comes from
two generated tiles placed at random per 64×64 block, and haze removal uses a dark channel estimate with at most
twice the contrast. The looks are own recipes, not any maker's film simulations. Only memory is changed and the
Port restores it at power-off; nothing is installed unless all five instructions match C2.01.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
