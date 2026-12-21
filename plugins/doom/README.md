# DOOM for Nikon Z6III

在尼康 Z6III（固件 C2.01）上玩 DOOM。这是一个 [Fenestra](https://github.com/Make-Z63-Great-Again/fenestra-z6iii) 原生模块（`doom.wlm`），用的是 id Software 公开的[原版源码](https://github.com/id-Software/DOOM)。

> **非官方项目**，与尼康和 id Software 无关。修改相机固件有风险，后果自负。

## 状态

- 真机上测过（2026-12-21，C2.01）：能启动、游戏、正常退出，画面流畅，快门开火正常，退出后拍照正常。
- **有音效，没有音乐**。音效最多 8 个同时响，按远近和左右变化；音量先受相机的声音设置影响（关闭时游戏无声，其他照常），再由游戏里 Options → Sound Volume 调。相机上测过：声音正常，174 秒游戏中播放没有断档。
- 只在内存里改动，不写相机闪存。
- 副选择器（AF 摇杆）的四个方向在真机上确认正确。

## 适用范围

| 项目 | 内容 |
|---|---|
| 插件 ID / 版本 | `doom` / 0.2.0，Native（`native` / `z63-c201`），功能标识 `org.m6ga.doom` |
| 机型、固件 | Nikon Z6III，C2.01，只认这一版 |
| SDK | [OniNezuko/fenestra-z6iii](https://github.com/OniNezuko/fenestra-z6iii) `c201-native` 分支提交 `fba0356`（[Native 支持提案](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/pull/1)），clang / ld.lld 23.1.4，Python 3 |
| 底座 | 同一分支的 BOOT 和 Port：要支持 Native 常驻模块和“外部模块”菜单页。现有正式发布包不能加载 |
| 菜单位置 | 设定菜单 › Fenestra Z63-Ultra › 外部模块 › DOOM |
| 资源格式 | DOOM 的 IWAD 文件（见下），不随插件提供 |
| 配置和存档 | `A:\FENESTRA\DOOM\`（`DOOM.CFG`、`DOOMSAV*.DSG`），记录 `A:\FENESTRA\DOOM.LOG` |
| 冲突 | 固件补丁位置见“对原版源码的改动”最后一段；与快门声插件同时装在模拟器里测过，互不影响 |
| 停用 | 在“外部模块”里关掉，或把文件改名为 `doom.wlm.disabled` |
| 实测范围 | 电脑（演示回放、36 关、声音）、QEMU 模拟器（启动、存读档、退出、再次启动、关开屏幕、游戏中关机、声音状态）、真机（游戏、按键、声音、退出后拍照）。只用 1 号卡槽的 CFexpress 卡测过 |

### 与《WLM 插件开发与交付规范》v1 草案不一致的地方

这个插件按规范的目录、`plugin.json`、构建和卡包格式交付，但做不到三条红线：

- **写卡**：存档、设置和记录要写到卡上（只在按下“开始”之后，不会在 `APP_READY` 之前读写卡）。
- **插件内有固件地址**：按键、快门、触摸、声音都要直接改固件（地址见下），现有 SDK 服务没有对应接口。
- **默认关闭**：插件被加载后什么也不做，要用户在菜单里按“开始”才运行；`plugin.json` 没有声明 `switch`。

## 需要的东西

1. Z6III，固件 C2.01，装好能加载原生模块的 Fenestra（Port 需支持模块菜单页）。
2. 1 号卡槽的 CFexpress 卡。
3. 一个 DOOM 数据文件（WAD）。源码里不带关卡、图片和声音，本仓库也不提供。按文件里的关卡识别版本：DOOM、终极 DOOM、共享版、DOOM 2 都可以。实际测过的只有终极 DOOM 关卡（E1–E4）的文件。

## 安装

1. 编译出 `doom.wlm`（见下），放到 `A:\FENESTRA\PLUGINS\doom.wlm`。
2. WAD 放到 `A:\FENESTRA\DOOM\`，文件名用 `DOOM.WAD`、`DOOM1.WAD`、`DOOMU.WAD`、`DOOM2.WAD`、`TNT.WAD`、`PLUTONIA.WAD`、`FREEDOOM1.WAD` 或 `FREEDOOM2.WAD`。
3. 开机，进入 **设定菜单 › Fenestra Z63-Ultra › 外部模块 › DOOM › 开始**，按 OK。

## 按键

| 按键 | 游戏中 | 游戏菜单里 |
|---|---|---|
| 多重选择器 | 前进、后退、转身 | 移动 |
| 副选择器（摇杆） | 前进、后退、横移 | 移动 |
| 快门全按 / AF-ON | 开火 | 快门 = 确定 |
| OK / 选择器中央 / 摇杆按下 | 开门、开关 | 确定 |
| 拨盘 | 换武器 | |
| 播放 | 地图 | |
| 放大 / 缩小 | 画面大小 | |
| i | 一直跑 / 走 切换 | 返回 |
| MENU | 游戏菜单 | 关闭；提问时 = 否 |

退出：MENU → Quit Game → OK 两次。存档、设置和记录在 `A:\FENESTRA\DOOM\`（`DOOMSAV*.DSG`、`DOOM.CFG`）和 `A:\FENESTRA\DOOM.LOG`。

## 游戏时相机会怎样

- 快门、录像、触摸等都被拦下，不会拍照，也不会退出菜单。电源开关不受影响。
- 菜单不会自动关闭。屏幕如果关了，游戏暂停并把按键交还相机；屏幕恢复后继续，三分钟不恢复就退出游戏（没存档的进度会丢）。
- 游戏卡死约 6 秒后，按键自动交还相机。
- 游戏占用 2.5–5 MiB 主内存（留至少 1.5 MiB 整块给相机），退出时全部归还。

## 编译

需要 clang、ld.lld、python 和 C2.01 的 EG 映像（从官方固件解出的应用正文，不是整个升级包；映像不对时，模块会被加载器跳过，菜单里看不到）。

    EG=<EG 映像> bash build.sh <Fenestra 源码目录> [输出目录]

电脑上测试：`bash tests/build_pc.sh pcdoom.exe`，参数见 `tests/pc_main.c`；设环境变量 `SOUND=文件` 会把声音写成 48 kHz、16 位、双声道的原始数据。`python tests/pc_ring.py 目录` 用模拟的播放器检查声音缓冲（正常、抖动、卡顿三种情况）。

声音的做法：相机自己的声音任务循环播放一个声音，`hook_sound` 把缓冲换成游戏的环形缓冲（16 段，每段 512 帧），游戏提前混好 6 段（约 64 毫秒），播过的清零。退出时日志里以 `sound` 开头的各行是播放情况。

## 对原版源码的改动

`src/engine/` 来自 linuxdoom-1.10（提交 a77dfb96）：指针按 64 位处理；存档按 8 字节对齐（与别处的存档不通用）；去掉浮点运算、网络、声音服务程序；WAD 读取加了出错检查；版本按关卡识别；出错信息只记源文件名，不记编译时的完整路径；存档自动命名；缺少的菜单图片用文字代替；提示语改成相机按键；接受 1.9 版的演示；补上退出语列表里漏掉的三个逗号，加大菜单提示的行缓冲（原版会写过界）。系统层（`src/cam_*.c`、`src/video.c`、`src/module.c`、`src/hooks.S`）是新写的。

固件里改动的位置：`0x41011978`（按键报告）、`0x40fc7d7c`（快门触点）、`0x40d5a058`（菜单触摸）、`0x40e4383c`（声音任务交给播放器的缓冲），处理代码在空闲页 `0x417d0000`。每处改之前都核对原有指令，对不上就不改（声音对不上时游戏照常、没有声音）。模块停止时这四处都恢复原样。游戏没在运行时，声音那处不改变相机自己的提示音。

## 许可证

源码可以按 GPL-2.0-or-later 公开：引擎来自 id Software（GPL-2.0-or-later），其余文件是作者自己写的；`src/common`、`include/common` 和 `tools/plugin_args.py` 在本仓库里可任选 GPL-2.0-or-later 或 CC BY-NC-SA 4.0（附 Fenestra 摄影例外）。

编译时会把 Fenestra SDK 的部分代码（CC BY-NC-SA 4.0）编进模块，两种许可证不能同时满足：**自己编译自己用可以，不要分发编译好的 `doom.wlm`**。详见 [NOTICE](NOTICE)。
