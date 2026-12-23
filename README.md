# 录音处理 / Audio Tools（Nikon Z6III C2.01，Fenestra 便携模块）

[中文](#中文) · [English](#english)

## 中文

录像时，在声音编码之前由相机处理：选声道、切低频、加增益并自动限幅。

> 状态：0.2.1，便携版，需要提供 `camera.audio.record` 的 Port（见下一节）。0.2.0 在相机上处理 MOV 声音正常；同时录的 MP4 代理文件当时没有处理，现在由 Port 一起处理，还没有在相机上重测。原生版 0.1.0 也还没有在真机上测过。

### 便携版（`dev-recfx-portable` 分支）

从 0.2.0 起，本模块按 Fenestra 原版的做法改成便携模块：在 EL0 运行，只通过有名字的服务工作，不含固件地址，也不改固件代码。原生版（0.1.0）保留在原来的分支里。

- **目前还不能在相机上用。** 处理声音这一步必须由 Port 来做：相机约每 21 毫秒交给声音 DSP 一小段，便携模块不能保证赶得上。本模块为它定义了服务 `camera.audio.record`（[include/port_record_sound.h](include/port_record_sound.h)），现在还没有 Port 提供。没有这个服务时，菜单照常显示，状态为"需要新版 Port"。
- 菜单：Port 有 `z63.menu` v2 时放在视频拍摄菜单里，否则用 Fenestra 标准页面。
- 保存设置要用标准服务 `card.files` 的写入功能，现有的 Z6III C2.01 Port 只能读。
- 内存：模块映像约 58 KiB。
- 已测（2026-12-22，都在电脑上）：用一个模拟的 Fenestra Core 测过三项设置的切换、保存和恢复、录像状态和日志、缺少服务、位置被占用、只读卡。处理声音的算法不在本分支里，没有重新测。相机用的 AArch64 代码在一台裸 QEMU 虚拟机里启动、显示菜单、响应按键正常。**没有在相机固件的模拟器里测过，也没有在真机上测过。**

### 使用方法

1. 把 `recfx.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 开机，在视频拍摄菜单里找到 **录音处理**（没有 `z63.menu` v2 时在 Fenestra 页面）。
3. 进入后在某一行按 OK 切换：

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

- 按 48 kHz、双声道设计。AAC 的两种格式（每帧 1024 组 16 位或 32 位立体声）都处理。遇到别的格式会原样保留，并显示"部分录音未处理"；一段都没处理时显示"此格式不处理"。
- 同时录 MOV 和 MP4 代理时是两路声音，状态里的段数按两段算。
- 线性 PCM 按左右交替的双声道处理。如果相机在某种外接设备下录四声道，声道选择会不对；`RECFX.LOG` 里的四个平均值可以看出来。
- 32 位浮点等其他格式没有见过，也没有处理。

### 工作原理

相机把每一小段声音搬进声音 DSP 的输入缓冲，再由它编成 AAC 或打包成 24 位 PCM。Port 在搬完之后、DSP 开始之前修改缓冲里的声音；本模块只负责菜单、设置和日志，通过 `camera.audio.record` 告诉 Port 要做什么。回放影片不处理。分工见 [docs/PORT_SERVICE.md](docs/PORT_SERVICE.md)。

### 编译与测试

需要 LLVM（`clang`、`ld.lld`）、Python 3 和 Fenestra 源码（用 M6GA-Fenestra 提交 `5d098dc` 编译核对过）。不需要相机固件。

```
bash build.sh <Fenestra 源码目录> [输出目录]
MOCK_EXTRA=tests/mock_record.c bash tests/build_mock.sh <Fenestra 源码目录> mock.exe
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Processes the sound of movies inside the camera before it is encoded: channel choice, low cut, and gain with a
limiter.

> Status: 0.2.1, portable; needs a Port with `camera.audio.record` (see the next section). On a camera 0.2.0 changed the sound of the MOV file but not of the MP4 proxy recorded with it; the Port now does both, not tested on a camera yet. The native version 0.1.0 has not been tested on a camera either.

### Portable version (branch `dev-recfx-portable`)

Since 0.2.0 this is a portable module, the way upstream Fenestra does it: it runs at EL0, works only through named services, holds no firmware address and changes no firmware code. The native version (0.1.0) stays on the original branch.

- **It cannot be used on a camera yet.** The sound has to be changed by the Port: about every 21 ms the camera hands a portion to its sound DSP, and a portable module cannot be sure to be in time. This module defines the service `camera.audio.record` for it ([include/port_record_sound.h](include/port_record_sound.h)); no Port offers it yet. Without it the menu appears and the status says "需要新版 Port" (needs a newer Port).
- Menu: in the video recording menu where the Port has `z63.menu` v2, else the standard Fenestra page.
- Saving settings needs the writing part of the standard service `card.files`; today's Z6III C2.01 Ports can only read.
- Memory: the module image takes about 58 KiB.
- Tested on 2026-12-22, on a PC only: on a small stand-in for the Fenestra Core: changing, saving and restoring the three settings, the recording status and the log, a missing service, a taken place, a read-only card. The sound processing itself is not on this branch and was not tested again. The AArch64 code starts, shows its menu and answers presses on a bare QEMU machine. **Not tested in the camera firmware emulator and not on a camera.**

### Use

1. Put `recfx.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Switch on and find **录音处理** in the video recording menu (on the Fenestra page without `z63.menu` v2).
3. Open it and press OK on a row to change it:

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

- Made for 48 kHz, two channels. Both forms of AAC input (1024 pairs of 16 bit or of 32 bit samples per frame) are
  processed; anything else is left alone and the status says so. A MOV with an MP4 proxy counts as two recordings.
- Linear PCM is taken as alternating left and right. A four channel recording would be mixed up; the four mean
  values in `RECFX.LOG` show it.

### How it works

The camera copies each portion of sound into the input buffer of its sound DSP, which makes AAC or packs 24 bit PCM. The Port changes the buffer after the copy and before the DSP starts; this module has the menu, the settings and the log and tells the Port what to do through `camera.audio.record`. Movie playback is not processed. See [docs/PORT_SERVICE.md](docs/PORT_SERVICE.md) (Chinese).

Build and test: see the commands above; no camera firmware is needed. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
