# 照片 LUT / Photo LUT（Nikon Z6III C2.01，Fenestra 外部模块）

[中文](#中文) · [English](#english)

## 中文

在相机把照片压缩成 JPEG 之前套用 `.cube` LUT；也可以让照片用相机自带的 N-Log 参数显影。RAW 数据不变。

> 状态：0.1.0，**还没有在真机上测过**。LUT 计算在电脑和模拟器上的结果逐字节一致。模拟器不能真正拍照，所以
> 照片是否真的按 N-Log 显影、颜色是否准确、每张多花多少时间，都要以真机为准。

### 需要的版本

- Nikon Z6III，固件 C2.01；Fenestra Loader 加带 `z63.photo.finish` 服务的 C2.01 Port（分支 `c201-photo-service-20261221` 起）。
- 旧版 Port 上模块不会改动照片，状态行显示“需要新版 Port”。
- 可以和“照片 LUT”“镜头特效”“影像风格”同时使用，处理顺序固定为 LUT → 镜头 → 风格。
- **不要**和 0.1.0 版的“镜头特效”“影像风格”混用：旧版自己改固件指令，会和新版抢同一处。

### 使用方法

1. 把 `photolut.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`。
2. 把 LUT 放进存储卡：
   - `FENESTRA/LUTS/`：给普通照片用的 LUT（输入是 Rec.709 / sRGB 画面）。
   - `FENESTRA/LUTS/NLOG/`：给 N-Log 照片用的 LUT（输入是 N-Log）。
3. 开机，进入 **设定菜单 › Fenestra › 外部模块**，确认“加载外部模块”是开启。
4. 进入 **照片 LUT**，在某一行按 OK 切换：

| 行 | 选项 |
| --- | --- |
| 照片 LUT / N-Log LUT | 关闭，或文件夹里的某个 LUT。两种照片各记各的选择 |
| 强度 | 100%、75%、50%、25% |
| N-Log 拍摄 | 关闭、开启。开启后，普通照片改用 N-Log 显影，再套用 N-Log LUT |
| 状态 | 等待拍摄、已处理几张和每张用时，或没有生效的原因 |

设置立即对之后拍的照片生效并保存。文件较大时会显示“读取中”，稍等再进本页就能看到结果。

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
- 取景画面不会变。处理在 CPU 上进行，高速连拍时建议关闭。
- 如果颜色明显不对（例如红蓝对调），把 `PHOTOLUT.CFG` 第一行末尾加上 `C`（例如 `S0L0C`）后重启。

### 工作原理

- **LUT**：把 `.cube` 换算成 33×33×33 的 YCbCr 表，每个像素做四面体插值，不用逐点转成 RGB。
  与直接在 RGB 里计算相比，测试 LUT 的平均误差约 0.5 级，最大不到 2 级（满刻度 255）。
- **N-Log**：Port 的 `z63.photo.log` 服务在照片显影开始时把色调模式从 SDR 换成 N-Log，
  由固件自己选用整套曲线、颜色矩阵和黑电平，不替换任何数据表。
- 照片都带有是否按 N-Log 显影的标记。标记和 LUT 类型不一致时不套用，避免用错。

### 编译与测试

```
EG=<C2.01 原厂 EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]
clang -O2 -Isrc/core -Itests tests/check_pc.c src/core/lut.c -o check_pc && ./check_pc
```

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

Applies a `.cube` LUT inside the camera just before a photo is compressed to JPEG, and can have photos developed with the
camera's own N-Log set. The raw data is not changed.

> Status: 0.1.0, **not yet tested on a real camera**. The LUT gives byte-identical results on a PC and in the emulator.
> The emulator cannot take real photos, so N-Log development, colour accuracy and the time per photo still have to be
> confirmed on the camera.

### Requirements

- Nikon Z6III with firmware C2.01, the Fenestra Loader, and a C2.01 Port that has the `z63.photo.finish` service (branch
  `c201-photo-service-20261221` or later). On an older Port the module leaves photos alone and says so in its status row.
- Works together with Photo LUT, Lens Effects and Film Look; the order is always LUT, lens, look.
- Do **not** mix with version 0.1.0 of Lens Effects or Film Look: those patch the same firmware place themselves.

### Use

1. Put `photolut.wlm` into `FENESTRA/PLUGINS/` on the memory card.
2. Put LUTs for ordinary photos (Rec.709 / sRGB input) into `FENESTRA/LUTS/` and LUTs that expect N-Log into
   `FENESTRA/LUTS/NLOG/`.
3. Open **Setup menu › Fenestra › 外部模块** (external modules) and make sure loading is switched on.
4. Open **照片 LUT** and press OK on a row to change it:

| Row | Choices |
| --- | --- |
| 照片 LUT / N-Log LUT | off, or one of the files; each kind of photo keeps its own choice |
| 强度 strength | 100%, 75%, 50%, 25% |
| N-Log 拍摄 N-Log shooting | off, on: ordinary photos are developed as N-Log, then the N-Log LUT is applied |
| 状态 status | waiting, how many photos were processed and the time for each, or why nothing happens |

Settings apply to the next photo and are saved. A large file shows 读取中 (reading); open the page again to see the
result. Start with RAW+JPEG so there is always an untouched original. N-Log without a LUT gives a flat 8 bit JPEG that
bands when pushed hard. Use a flat or neutral Picture Control with N-Log: its contrast may still be applied on top.
Files: `PHOTOLUT.CFG` and `PHOTOLUT.LOG` (the last 16 photos).

### LUT files

3D `.cube`, 2 to 65 steps, with `DOMAIN_MIN` / `DOMAIN_MAX`; no 1D LUTs. Plain ASCII names up to 63 characters, at most 48
LUTs listed per folder; other files do not count. The list is read at power-on. No LUT comes with this repository.

### Limits

- 8 bit JPEG only; HEIF and HLG photos are left as they are. The live view does not change.
- N-Log LUTs are read with full range N-Log code values; there is no camera evidence yet that photos match that exactly.
- It runs on the CPU. Switch it off for fast bursts.
- If colours are clearly wrong (red and blue swapped), add `C` to the first line of `PHOTOLUT.CFG` (`S0L0C`) and restart.

### How it works

The `.cube` is turned into a 33×33×33 table in YCbCr with tetrahedral interpolation; for the test LUT the mean difference
from the exact way through RGB is about 0.5 of 255, the largest below 2. For N-Log the Port's `z63.photo.log` service
changes the tone mode from SDR to N-Log where a photo's development starts, so that the firmware picks its own complete
set of curves, matrices and levels. Every photo carries a mark that says how it was developed, and a LUT is only applied to
the kind it is meant for.

Build and test: see the commands above. Licence: CC BY-NC-SA 4.0 with Fenestra's commercial photography
permission (`LICENSE`, `EXCEPTIONS.md`).
