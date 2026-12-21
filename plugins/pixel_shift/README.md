# pixel_shift

Nikon Z6III C2.01 像素变化合成的纯业务切片（阶段 3 迁移；默认关闭）。

## 来源与边界

提取自 M6GA-Fenestra 提交 `9085628` 的
`src/platform/z63_c201/pixel_shift.c`、`pixel_shift.h` 与
`pixel_shift_file.c`，依据 `M6GA-SPLIT-DESIGN-20261221` §1.2、§2。

插件只保留可在主机独立验证的业务规则：

- 4/8/16/32 张帧组循环、原厂偏好 0..3 映射（其余保持当前档位）、勾选掩码与组完整性校验。
- 总开关/功能门控与空闲可编辑判定；合并启动、成功/取消/失败和完成状态映射。
- `.NEF` 不区分大小写筛选、`_MERGED.NEFX` 输出命名、帧路径校验和确定性排序。
- NEFX v1 的 64 字节头字段、字节数校验、CRC32、`.TMP` 路径与 sink 提交约束。

目录枚举、主机文件记录解码、原厂设置读取、NEF/RAW 解码、合并算术、卡写入、
快照/回滚、原子状态槽、菜单文案与 `*_routes.S` 均留在 Port。本目录不包含裸
固件地址或路由汇编，也不直接访问卡、Flash 或 NVM。

## 清单与入口

- 插件 ID：`pixel_shift`；发布版本：`0.1.0`。
- 开关：`switch.default=false`；固定 A 盘 `DCIM` 扫帧与 `_MERGED.NEFX` 输出由
  Port 适配层执行，停用时保持开关关闭或不安装 WLM。
- 依赖绑定：`camera.photo.pixel_shift`（原厂站点/合并适配）与 `z63.gate`
  （功能门控查询）；门控 catalog id 为 `pixel_shift_merge`。
- 入口：`src/module.c`，当前为无写入占位；策略源为
  `src/pixel_shift_policy.c`，接口在 `include/pixel_shift_policy.h`。
- 接口不依赖 SDK 头，Port 适配层把 bool/忙状态与帧/输出元数据传入，再执行
  返回的决策。NEFX 写入与目录读取服务尚未在 §2 的通用服务表中冻结。

## 验证

`python -B tests/run_tests.py` 检查清单/默认关闭/无裸地址/无路由汇编，编译并
运行 `tests/pixel_shift_policy_test.c`，最后执行公开导出检查；当前只证明
host 策略，未做 SDK/WLM 编译、QEMU 或真机验收。
