# menuv2 — z63.menu v2 self-declared menu rows (demo)

示例插件：演示 `.wlm` 如何用 z63.menu v2 自己声明菜单行，不改 Port 内置目录。
**没有任何相机动作**，不打开 z63.menu 以外的服务，不写卡、不写机身存储。

## 菜单位置

| id | 位置 | 控件 | 中文 | English |
|---|---|---|---|---|
| `menuv2.hello` | 扩展功能 › 系统与调试（`FX_Z63_MENU_PLACE_CAT_SYSTEM`） | 动作 | 自声明演示 | Self-declare demo |
| `menuv2.status` | 相机 Setup 菜单，Fenestra 行之后（`FX_Z63_MENU_PLACE_NATIVE_SETUP`） | 只读状态 | 演示状态：已点击 N | Demo status: 已点击 N |

点「自声明演示」一次，计数加一，状态行文字通过 `FX_Z63_MENU2_UPDATE` 刷新。

## 默认关闭

模块本身不做任何事，直到 z63.menu 接纳它。要看到这两行，卡上需要：
`cfgmenu` 开、扩展功能总开关开、APP_READY 之后。行文字、控件类型和位置都来自描述符，
Port 内置目录（`z63_feature_catalog`）里没有 `menuv2.*`。

## 构建

在插件根目录，`FENESTRA_SDK` 指向含本提交的 M6GA-Fenestra 源码：

```sh
python3 -B "$FENESTRA_SDK/fenestra.py" module src/module.c \
  --id menuv2 --version 0.1.0 --portable --required 0x330000 --optional 0x0 \
  --feature-id org.m6ga.menuv2 --requires service:z63.menu --include-dir "$FENESTRA_SDK/include" \
  --emit-manifest --output-dir build/menuv2
```

`--required 0x330000` = QUERY | NATIVE | MENU | BINDING。产物 `menuv2.wlm` 是 8.3 短名，
放在卡包 `FENESTRA/` 下。

## 真机要看什么

`DIAG.TXT` 里应出现 `menu2` 相关字段（槽位、owner、句柄），Setup 菜单 Fenestra 行之后多出
「演示状态」一行，扩展功能 › 系统与调试多出「自声明演示」。两行在总开关关闭时消失。
QEMU 通过不等于真机可用；本插件只验证菜单声明与点击事件链路。

## 支持范围

Nikon Z6III 固件 C2.01，M6GA-Fenestra 基线 `0e7d887` 之后（含 z63.menu v2）。
作者：M6GA。许可证随仓库。
