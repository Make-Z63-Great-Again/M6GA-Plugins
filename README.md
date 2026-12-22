# 人脸记录 / Face Recorder（Nikon Z6III C2.01，Fenestra 便携模块）

[中文](#中文) · [English](#english)

## 中文

这是“人脸注册”的第一步：**只记录，不识别是谁，也不影响对焦**。

> 状态：0.2.0，便携版，**目前还不能在相机上用**（见下一节）。原生版 0.1.0 也还没有在真机上测过。

### 便携版（`dev-facereg-portable` 分支）

从 0.2.0 起，本模块按 Fenestra 原版的做法改成便携模块：在 EL0 运行，只通过有名字的服务工作，不含固件地址，也不改固件代码。原生版（0.1.0）保留在原来的分支里。

- **目前还不能在相机上用。** 读取相机的主体数据表和小图必须由 Port 来做。本模块为它定义了只读服务 `camera.af.subjects`（[include/port_subjects.h](include/port_subjects.h)），现在还没有 Port 提供。没有这个服务时，菜单照常显示，状态为"需要新版 Port"。
- 菜单：Port 有 `z63.menu` v2 时放在对焦菜单里，否则用 Fenestra 标准页面。
- 写记录要用标准服务 `card.files` 的写入功能，现有的 Z6III C2.01 Port 只能读。
- 内存：模块映像约 1.2 MiB（其中 900 KiB 放一张小图）。
- 已测（2026-12-22，都在电脑上）：用一个模拟的 Fenestra Core 测过完整的 60 秒记录、保存 8 张小图、没有识别数据、缺少服务；记录的文字格式与原生版的测试用例一致。相机用的 AArch64 代码在一台裸 QEMU 虚拟机里启动、显示菜单、响应按键正常。**没有在相机固件的模拟器里测过，也没有在真机上测过。**

### 为什么先做记录

C2.01 固件会找出人脸和眼睛，并给每个主体一个编号，但在已分析的部分里没有找到“这是谁”的结果。要做人脸注册，
必须自己写识别算法。动手之前要先从真机知道：

1. 编号跟不跟人：转头、被挡住、走出画面再回来之后，还是不是同一个编号。
2. 相机用来追踪的小图是什么样：尺寸、颜色排列、人脸有多少像素。看代码大约是 384×256，人脸可能太小。
3. 哪些对焦模式下，固件会使用“指定主体编号”的入口。

### 使用方法

1. 把 `facereg.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`，在对焦菜单里打开 **人脸记录**（没有 `z63.menu` v2 时在 Fenestra 页面）。
2. 需要小图时，把 **保存图片** 切到开启。
3. 在 **记录** 上按 OK，5 秒内返回拍摄画面，对着两三个人拍 60 秒：转头、互相遮挡、走出再走回。
4. 记录结束后，重新进入本页可以看到结果。

生成的文件在 `FENESTRA/`：`FACEREC.TXT`（主体编号、位置和对焦请求）和 `FACE0.RAW`～`FACE7.RAW`（小图）。

**隐私**：小图里有被拍者的脸。文件只写到存储卡，不会发送到任何地方；请先征得对方同意，不要公开上传。

### 需要的版本与限制

- Nikon Z6III，固件 C2.01；提供 `camera.af.subjects` 和可写 `card.files` 的 Fenestra Port（目前还没有）。
- 模块和它要的服务都只读，不改任何固件指令或数据。分工见 [docs/PORT_SERVICE.md](docs/PORT_SERVICE.md)。
- 和其他模块没有冲突。

编译：`bash build.sh <Fenestra 源码目录> [输出目录]`，不需要相机固件（用 M6GA-Fenestra 提交 `5d098dc` 编译核对过）。

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

The first step towards face registration. It **only records; it does not tell people apart and does not influence the
autofocus**.

> Status: 0.2.0, portable, **cannot be used on a camera yet** (see the next section). The native version 0.1.0 has not been tested on a camera either.

### Portable version (branch `dev-facereg-portable`)

Since 0.2.0 this is a portable module, the way upstream Fenestra does it: it runs at EL0, works only through named services, holds no firmware address and changes no firmware code. The native version (0.1.0) stays on the original branch.

- **It cannot be used on a camera yet.** Reading the camera's subject table and small images has to be done by the Port. This module defines the read-only service `camera.af.subjects` for it ([include/port_subjects.h](include/port_subjects.h)); no Port offers it yet. Without it the menu appears and the status says "需要新版 Port" (needs a newer Port).
- Menu: in the focus menu where the Port has `z63.menu` v2, else the standard Fenestra page.
- Writing the recording needs the writing part of the standard service `card.files`; today's Z6III C2.01 Ports can only read.
- Memory: the module image takes about 1.2 MiB, 900 KiB of it for one small image.
- Tested on 2026-12-22, on a PC only: on a small stand-in for the Fenestra Core: a whole 60 second recording, eight saved images, no detection data, a missing service; the text format matches the native version's test cases. The AArch64 code starts, shows its menu and answers presses on a bare QEMU machine. **Not tested in the camera firmware emulator and not on a camera.**

The C2.01 firmware finds faces and eyes and numbers its subjects, but nothing that says whose face it is was found in the
parts analysed so far. Before writing a recogniser we need to know from a camera whether a number stays with a person, what
the small tracking image looks like (about 384×256 according to the code, so faces may be too small), and in which focus
modes the firmware accepts a chosen subject number.

Use: put `facereg.wlm` into `FENESTRA/PLUGINS/`, open **人脸记录** in the focus menu (on the Fenestra page without `z63.menu` v2), switch **保存图片** (save
images) on if wanted, press OK on **记录** (record) and go back to the shooting screen within five seconds. One minute is
recorded to `FENESTRA/FACEREC.TXT`, with up to eight small images `FACE0.RAW` to `FACE7.RAW`.

**Privacy:** the images show faces. They are written to the memory card only. Ask the people first and do not publish them.

Requirements: firmware C2.01 and a Fenestra Port with `camera.af.subjects` and a writable `card.files` (there is none yet). The module and the service only read; nothing in the firmware is changed. It does not conflict with other modules.

Build: `bash build.sh <Fenestra source folder> [output folder]`; no camera firmware is needed. Licence: CC BY-NC-SA 4.0 with
Fenestra's commercial photography permission (`LICENSE`, `EXCEPTIONS.md`).

Check on a PC (no camera data needed): `gcc -O1 -Wall -Wextra -Werror -Isrc -Iinclude tests/check_pc.c src/table.c -o check_pc && ./check_pc`
