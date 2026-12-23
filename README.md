# 照片 LUT / Photo LUT（Nikon Z6III，Fenestra 便携模块）

[中文](#中文) · [English](#english)

## 中文

在相机把照片压缩成 JPEG 之前套用 `.cube` LUT；也可以让照片用相机自带的 N-Log 参数显影。RAW 数据不变。

> 状态：0.2.0 便携版，**目前还不能在相机上用**，原因见“便携版”。原生版 0.1.0 保留在分支 `dev-photolut`，也还没有在真机上测过。

### 便携版（`dev-photolut-portable` 分支）

从 0.2.0 起，本模块按 Fenestra 原版的做法改成便携模块：在 EL0 运行，只通过有名字的服务工作，不含固件地址，也不改固件指令。

- **还缺的东西：**
  - 服务 `camera.photo.finish`；N-Log 拍摄还要 `camera.photo.log`。现有 Port 都没有。合约在 `include/port_photo_finish.h`，说明在 `docs/PORT_SERVICE.md`。
  - Port 的 SIMD 能力（算法用到浮点和向量）。现有的 C2.01 Port 没有声明这项能力，会拒绝加载本模块。
  - `card.files` 的写入。现有的 C2.01 Port 只能读，设置和日志保存不了，关机后恢复成卡上的设置。
- 模块能加载但缺照片服务时，菜单照常显示，状态为“需要新版 Port”，照片不变。
- 菜单：Port 有 `z63.menu` v2 时放在照片拍摄菜单里，否则用 Fenestra 标准页面。选项的值最多显示 12 个字符。
- 内存：模块映像约 2.0 MiB（LUT 节点表 1.6 MB，照片行缓冲借用同一块内存；换算好的表 0.3 MB）。照片每次只复制若干行，不会整张读进来。三个照片模块合计约 4.0 MiB，有的 Port 把所有插件合计限制为 4 MiB。
- 和原生版不同：处理有时限（最多 30 秒）。超时或处理中关机时，那张照片可能只处理了一部分，状态行会显示超时。
- 已测（2026-12-22，都在电脑上）：用模拟的 Fenestra Core 和照片服务，13 种尺寸的照片（最大 8256×5504）、多组设置的结果与原生版的整张处理**逐字节相同**；
  也测了服务缺失、只读卡、中途超时、没有及时领取、处理中停止、设置保存和读回。相机用的 AArch64 代码在裸 QEMU 虚拟机里启动、显示菜单、响应按键正常（没有处理照片）。
  **没有在相机固件的模拟器里测过，也没有在真机上测过。**

### 需要的版本

- Nikon Z6III，固件 C2.01；Fenestra Loader，加一个提供上述服务和能力的 Port（目前还没有）。
- 可以和“照片 LUT”“镜头特效”“影像风格”同时使用，处理顺序固定为 LUT → 镜头 → 风格。
- **不要**和这几个模块的原生版混用。

### 使用方法

1. 把 `photolut.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 把 LUT 放进存储卡：
   - `FENESTRA/LUTS/`：给普通照片用的 LUT（输入是 Rec.709 / sRGB 画面）。
   - `FENESTRA/LUTS/NLOG/`：给 N-Log 照片用的 LUT（输入是 N-Log）。
3. 开机，进入 **设定菜单 › Fenestra**，确认外部模块允许加载。
4. 进入 **照片 LUT**，在某一行按 OK 切换：

| 行 | 选项 |
| --- | --- |
| 照片 LUT / N-Log LUT | 关闭，或文件夹里的某个 LUT。两种照片各记各的选择 |
| 强度 | 100%、75%、50%、25% |
| N-Log 拍摄 | 关闭、开启。开启后，普通照片改用 N-Log 显影，再套用 N-Log LUT |
| 状态 | 等待拍摄、已处理几张和每张用时，或没有生效的原因 |

设置立即对之后拍的照片生效并保存。文件较大时会显示“读取中”。

- 建议先用 RAW+JPEG 试，这样总有一份没处理的原片。
- 开启 N-Log 拍摄但不选 LUT，得到的是发灰的 N-Log JPEG，适合后期调色。只有 8 位，大幅调整容易出现色带。
- 使用 N-Log 时，相机的优化校准建议选平面或自然：对比度等调整可能仍会叠加在上面。
- 模块保存的文件：`PHOTOLUT.CFG` 和 `PHOTOLUT.LOG`（最近 16 张的记录）。

### LUT 文件的要求

- 三维 `.cube`，2 到 65 级，支持 `DOMAIN_MIN` / `DOMAIN_MAX`。一维 LUT 不支持。
- 文件名用英文、数字，最长 63 个字符。每个文件夹最多列出 48 个 LUT，其他文件不占名额。
- 开机时读取文件列表；更换文件后要重启相机。
- 仓库不附带任何 LUT，请自备并遵守其许可。

### 目前的限制

- 只处理 8 位 JPEG。HEIF 和 HLG 照片会原样保留。
- N-Log LUT 按“全范围 N-Log 码值”查表。照片里的 N-Log 是否正好对应这个范围，还没有真机证据。
- 取景画面不会变。处理在 CPU 上进行，单张要几秒。用新版 Port 时，连拍的照片不处理，状态行显示“连拍时不处理”；旧版 Port 会让连拍的每张都排队等待，相机看起来像卡死，请先关闭再连拍。
- 如果颜色明显不对（例如红蓝对调），把 `PHOTOLUT.CFG` 第一行末尾加上 `C`（例如 `S0L0C`）后重启。

### 工作原理

- **LUT**：把 `.cube` 换算成 33×33×33 的 YCbCr 表，每个像素做四面体插值，不用逐点转成 RGB。
  与直接在 RGB 里计算相比，测试 LUT 的平均误差约 0.5 级，最大不到 2 级（满刻度 255）。
- **N-Log**：Port 的 `camera.photo.log` 服务在照片显影开始时把色调模式从 SDR 换成 N-Log，
  由固件自己选用整套曲线、颜色矩阵和黑电平，不替换任何数据表。
- 照片都带有是否按 N-Log 显影的标记。标记和 LUT 类型不一致时不套用，避免用错。

### 编译与测试

```
bash build.sh <Fenestra 源码目录> [输出目录]           # 用 M6GA-Fenestra 提交 5d098dc 编译核对过，不需要相机固件
bash tests/run_tests.sh <Fenestra 源码目录> <结果目录>   # 全部电脑测试，要在 git 仓库里运行（MinGW gcc）
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/lut.c -o check_pc && ./check_pc
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Applies a `.cube` LUT inside the camera just before a photo is compressed to JPEG, and can have photos developed with the
camera's own N-Log set. The raw data is not changed.

> Status: 0.2.0, portable, **cannot be used on a camera yet**; see "Portable version". The native version 0.1.0 stays on
> branch `dev-photolut`; it has not been tested on a real camera either.

### Portable version (branch `dev-photolut-portable`)

Since 0.2.0 this is a portable module, the way upstream Fenestra does it: it runs at EL0, works only through named services,
holds no firmware address and patches nothing.

- **What is missing:**
  - The service `camera.photo.finish`, and `camera.photo.log` for N-Log shooting. No Port has it yet. The contract is `include/port_photo_finish.h`,
    explained in `docs/PORT_SERVICE.md` (Chinese).
  - The Port's SIMD capability (the processing uses floating point and vectors). Today's C2.01 Port does not advertise it and
    refuses to load the module.
  - Writing in `card.files`. Today's C2.01 Port only reads, so settings and logs cannot be saved.
- Where the module loads but the photo service is missing, the menu still appears with the status 需要新版 Port (needs a newer
  Port), and photos are left alone.
- Menu: in the photo shooting menu where the Port has `z63.menu` v2, else the standard Fenestra page. Values show at most 12
  characters.
- Memory: the module image takes about 2.0 MiB (1.6 MB LUT nodes, whose end doubles as the buffer for picture rows, and a 0.3 MB table). Only a few rows of a photo are copied at a time. The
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

1. Put `photolut.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Put LUTs for ordinary photos (Rec.709 / sRGB input) into `FENESTRA/LUTS/` and LUTs that expect N-Log into
   `FENESTRA/LUTS/NLOG/`.
3. Open **Setup menu › Fenestra** and make sure external modules may load.
4. Open **照片 LUT** and press OK on a row to change it:

| Row | Choices |
| --- | --- |
| 照片 LUT / N-Log LUT | off, or one of the files; each kind of photo keeps its own choice |
| 强度 strength | 100%, 75%, 50%, 25% |
| N-Log 拍摄 N-Log shooting | off, on: ordinary photos are developed as N-Log, then the N-Log LUT is applied |
| 状态 status | waiting, how many photos were processed and the time for each, or why nothing happens |

Settings apply to the next photo and are saved. A large file shows 读取中 (reading). Start with RAW+JPEG so there is always an untouched original. N-Log without a LUT gives a flat 8 bit JPEG that
bands when pushed hard. Use a flat or neutral Picture Control with N-Log: its contrast may still be applied on top.
Files: `PHOTOLUT.CFG` and `PHOTOLUT.LOG` (the last 16 photos).

### LUT files

3D `.cube`, 2 to 65 steps, with `DOMAIN_MIN` / `DOMAIN_MAX`; no 1D LUTs. Plain ASCII names up to 63 characters, at most 48
LUTs listed per folder; other files do not count. The list is read at power-on. No LUT comes with this repository.

### Limits

- 8 bit JPEG only; HEIF and HLG photos are left as they are. The live view does not change.
- N-Log LUTs are read with full range N-Log code values; there is no camera evidence yet that photos match that exactly.
- It runs on the CPU. One photo takes seconds. With a current Port, photos of a burst are left as they are (status 连拍时不处理). With an older Port every photo of a burst waits in line and the camera seems to hang: switch it off before a burst.
- If colours are clearly wrong (red and blue swapped), add `C` to the first line of `PHOTOLUT.CFG` (`S0L0C`) and restart.

### How it works

The `.cube` is turned into a 33×33×33 table in YCbCr with tetrahedral interpolation; for the test LUT the mean difference
from the exact way through RGB is about 0.5 of 255, the largest below 2. For N-Log the Port's `camera.photo.log` service
changes the tone mode from SDR to N-Log where a photo's development starts, so that the firmware picks its own complete
set of curves, matrices and levels. Every photo carries a mark that says how it was developed, and a LUT is only applied to
the kind it is meant for.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
