# 本模块需要 Port 提供的服务

合约：`include/port_photo_finish.h`（photolut、photofx、filmlook 三个仓库里是同一个文件）。目前没有任何 Port 提供这两个服务。

| 服务 | 操作 | Port 要做的固件接触 |
| --- | --- | --- |
| `camera.photo.finish` v1 | `REGISTER`、`UNREGISTER`、`TAKE`、`READ`、`WRITE`、`DONE` | 在照片显影之后、压缩之前挂钩；找到图像的地址、尺寸和格式；读机身方向；做缓存维护 |
| `camera.photo.log` v1 | `SET` | 在照片显影开始处把色调模式从 SDR 换成 N-Log |

模块里只有算法、菜单、设置和日志，看不到图像地址。

## 照片怎么交给模块

1. 有选项打开时模块 `REGISTER`；全部关闭时 `UNREGISTER`，没有模块登记时 Port 恢复固件原指令。
2. 照片到了，相机的照片任务停在 Port 里，按 `order` 逐个等模块：LUT 100、镜头 200、风格 300。
3. 模块用 `TAKE` 领取照片，用 `READ` / `WRITE` 一次复制若干行，最后 `DONE`。`every` 让去雾只读每第 8 行。
4. 模块要在 2 秒内领取，并在 `REGISTER` 给定的时限内（最多 30 秒）完成。超时后 Port 收回照片并取消登记，照片继续往下走。

**超时、停止、故障时的照片：** Port 不留备份。已写回的行保持写回后的样子，其余行是原样；还没写过任何一行的照片完全不变。
关机时 Core 只再给模块很少几次调用，所以正好在处理中的那张可能只处理了一部分。原生版没有这个问题，因为它会一直等到处理完。

## 为什么 N-Log 是单独的服务

它挂在固件的另一个位置；Port 可以只有其中一个；同一时间只能归一个模块；只拍 N-Log、不选 LUT 时，模块并不登记
`camera.photo.finish`。`camera.video.photo_log` 不能代替它：那个服务只替换 229 点曲线，而且文档写明成片是否受影响还没有证实；
这里需要的是由固件自己选用整套 N-Log 曲线、矩阵和电平，并在照片上留下标记。

## 可以参考的原生实现

Fenestra Z6III 移植的分支 `c201-photo-service-20261221`：`src/platform/z63_c201/photo_service.c` 和 `photo_service_cave.S`
（挂钩、图像描述、方向、同一张照片只交一次、N-Log 标记、C2.01 地址），接口说明在 `include/fenestra_z63_module.h`。改成本合约时要注意：

- 函数回调换成“等待租约”。照片任务等待时不能占着模块工作任务需要的锁。
- `READ` / `WRITE` 的地址必须先确认属于调用者自己的内存；正在进行的复制结束之后才能放走照片。
- 原实现中后一张照片最多等 15 秒；几个模块连着处理时可能不够，要按已给出的时限重新计算。
- 模块停止、故障、卸载时要自动 `UNREGISTER`，并关闭 N-Log。
