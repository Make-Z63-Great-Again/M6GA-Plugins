# 录音处理 / Audio Tools（Nikon Z6III C2.01，Fenestra 外部模块）

[中文](#中文) · [English](#english)

## 中文

录像时，在声音编码之前直接在机内处理：选声道、切低频、加增益并自动限幅。

> 状态：0.1.0，**还没有在真机上测过**。算法在电脑和模拟器上的结果逐字节一致；模拟器不能真正录像，
> 所以声音的实际排列、覆盖的录像格式和效果都要以真机为准。**先用不重要的素材试录，再用于正式拍摄。**

### 使用方法

1. 把 `recfx.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 开机，进入 **设定菜单 › Fenestra › 外部模块**，确认"加载外部模块"是开启。
3. 进入 **录音处理**，在某一行按 OK 切换：

| 行 | 选项 |
| --- | --- |
| 声道 | 不变、仅左声道、仅右声道、左右混合、左右交换。"仅左声道"会把左声道同时放到两边，适合只有一边有声音的领夹麦或无线麦 |
| 低切 | 关闭、80 Hz、120 Hz、200 Hz。切掉风声、空调声、手持震动等低频（每倍频程 24 dB） |
| 增益 | 关闭、+6 dB、+12 dB、+18 dB。带限幅，声音突然变大时自动压低，不会爆音 |
| 状态 | 等待录像、正在处理录音、已处理几段，或没有生效的原因 |

设置立即生效并保存，不用重启。录像途中也能改，但改动处可能听到轻微变化，建议在开录前设好。

- **机内的电平表和耳机监听不会变**：它们取自处理之前的声音。要听效果请回放录好的文件。
- 增益放大的是已经录进来的数字信号，底噪会一起变大。话筒灵敏度够用时，优先调相机自己的灵敏度。
- 模块保存的文件：`RECFX.CFG`（三位数字）和 `RECFX.LOG`（最近 8 段录音的格式信息，不含声音内容，
  只有开头 8 个采样值和平均大小）。

### 目前的限制

- 按 48 kHz、双声道设计。AAC 只处理每帧 1024 组 16 位立体声的那种格式，另一种会原样保留并显示"此格式不处理"。
- 线性 PCM 按左右交替的双声道处理。如果相机在某种外接设备下录四声道，声道选择会不对；`RECFX.LOG` 里的四个平均值可以看出来。
- 32 位浮点等其他格式没有见过，也没有处理。

### 工作原理

相机把每一小段声音搬进音频 DSP（CEVA TeakLite-4）的输入缓冲，再由它编成 AAC，或把 32 位数据打包成 24 位 PCM。
模块接管这两处搬运：先照原样搬完，再在 CPU 上修改缓冲里的声音，然后 DSP 才开始工作。
DSP 的程序没有被改动，回放影片用的同一套流程也不会被处理。

代码放在 `0x41784000`。只改内存，关机时由 Port 还原。两处原指令必须和 C2.01 完全一致才会安装；
三项全部关闭时不安装。

### 编译与测试

```
EG=<C2.01 原厂 EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/recfx.c -o check_pc && ./check_pc
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Processes the sound of movies inside the camera before it is encoded: channel choice, low cut, and gain with a
limiter.

> Status: 0.1.0, **not yet tested on a real camera**. The processing gives byte-identical results on a PC and in
> the emulator. The emulator cannot record, so the real sample layout, the movie formats covered and the result
> still have to be confirmed on the camera. **Try it on recordings that do not matter first.**

### Use

1. Put `recfx.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Open **Setup menu › Fenestra › 外部模块** (external modules) and make sure loading is switched on.
3. Open **录音处理** and press OK on a row to change it:

| Row | Choices |
| --- | --- |
| 声道 channels | unchanged, left on both sides, right on both sides, both mixed, swapped |
| 低切 low cut | off, 80, 120, 200 Hz (24 dB per octave) |
| 增益 gain | off, +6, +12, +18 dB, with a limiter just under full scale |
| 状态 status | waiting, processing, how many recordings were processed, or why nothing happens |

Settings apply at once and are saved. The camera's level display and headphones do not change: they are fed before
this step. Digital gain also raises the noise; use the camera's own sensitivity first.
Files: `RECFX.CFG` (three digits) and `RECFX.LOG` (format details of the last 8 recordings; no sound, only the first
8 sample values and mean sizes).

### Limits

- Made for 48 kHz, two channels. AAC is processed in the form with 1024 pairs of 16 bit samples per frame; the other
  form is left alone and the status says so.
- Linear PCM is taken as alternating left and right. A four channel recording would be mixed up; the four mean
  values in `RECFX.LOG` show it.

### How it works

The camera copies each portion of sound into the input buffer of its sound DSP (CEVA TeakLite-4), which makes AAC or
packs 32 bit words to 24 bit PCM. The module takes over those two copies: the original copy runs first, then the CPU
changes the buffer, then the DSP starts. The DSP program is not changed and movie playback is not processed. The code
sits at `0x41784000`. Only memory is changed and the Port restores it at power-off; nothing is installed unless both
instructions match C2.01.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
