# 人脸记录 / Face Recorder（Nikon Z6III C2.01，Fenestra 外部模块）

[中文](#中文) · [English](#english)

## 中文

这是“人脸注册”的第一步：**只记录，不识别是谁，也不影响对焦**。

> 状态：0.1.0，**还没有在真机上测过**。模拟器里能读到识别数据表，但模拟器没有真实人脸。

### 为什么先做记录

C2.01 固件会找出人脸和眼睛，并给每个主体一个编号，但在已分析的部分里没有找到“这是谁”的结果。要做人脸注册，
必须自己写识别算法。动手之前要先从真机知道：

1. 编号跟不跟人：转头、被挡住、走出画面再回来之后，还是不是同一个编号。
2. 相机用来追踪的小图是什么样：尺寸、颜色排列、人脸有多少像素。看代码大约是 384×256，人脸可能太小。
3. 哪些对焦模式下，固件会使用“指定主体编号”的入口。

### 使用方法

1. 把 `facereg.wlm` 放进存储卡的 `FENESTRA/PLUGINS/`，在 **设定菜单 › Fenestra › 外部模块** 打开 **人脸记录**。
2. 需要小图时，把 **保存图片** 切到开启。
3. 在 **记录** 上按 OK，5 秒内返回拍摄画面，对着两三个人拍 60 秒：转头、互相遮挡、走出再走回。
4. 记录结束后，重新进入本页可以看到结果。

生成的文件在 `FENESTRA/`：`FACEREC.TXT`（主体编号、位置和对焦请求）和 `FACE0.RAW`～`FACE7.RAW`（小图）。

**隐私**：小图里有被拍者的脸。文件只写到存储卡，不会发送到任何地方；请先征得对方同意，不要公开上传。

### 需要的版本与限制

- Nikon Z6III，固件 C2.01；Fenestra Loader 和 C2.01 Port。不需要照片服务。
- 模块只读内存，不改任何固件指令或数据。读取前会先向处理器确认地址有效。
- 和其他模块没有冲突。

编译：`EG=<C2.01 原厂 EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]`

许可证：CC BY-NC-SA 4.0，附 Fenestra 的商业摄影许可（`LICENSE`、`EXCEPTIONS.md`）。

## English

The first step towards face registration. It **only records; it does not tell people apart and does not influence the
autofocus**.

> Status: 0.1.0, **not yet tested on a real camera**. The detection table can be read in the emulator, which has no real
> faces.

The C2.01 firmware finds faces and eyes and numbers its subjects, but nothing that says whose face it is was found in the
parts analysed so far. Before writing a recogniser we need to know from a camera whether a number stays with a person, what
the small tracking image looks like (about 384×256 according to the code, so faces may be too small), and in which focus
modes the firmware accepts a chosen subject number.

Use: put `facereg.wlm` into `FENESTRA/PLUGINS/`, open **Setup menu › Fenestra › 外部模块 › 人脸记录**, switch **保存图片** (save
images) on if wanted, press OK on **记录** (record) and go back to the shooting screen within five seconds. One minute is
recorded to `FENESTRA/FACEREC.TXT`, with up to eight small images `FACE0.RAW` to `FACE7.RAW`.

**Privacy:** the images show faces. They are written to the memory card only. Ask the people first and do not publish them.

Requirements: firmware C2.01, the Fenestra Loader and a C2.01 Port. The module only reads memory, asks the processor whether
an address is valid before reading it, and does not conflict with other modules.

Build: `EG=<stock C2.01 EG image> bash build.sh <Fenestra source folder> [output folder]`. Licence: CC BY-NC-SA 4.0 with
Fenestra's commercial photography permission (`LICENSE`, `EXCEPTIONS.md`).

Check on a PC (no camera data needed): `clang -O1 -Wall -Wextra -Werror -Isrc tests/check_pc.c src/table.c -o check_pc && ./check_pc`
