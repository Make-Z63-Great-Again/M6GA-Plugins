# compose（构图辅助）

在实时显示上叠加画幅框线和中心准星的 portable ABI-1 WLM。默认关闭
（`switch.default=false`）。本插件不含固件地址，只经 `z63.menu`、`z63.gate`、
`camera.card.config` 和 `camera.display.scene` 工作；画线由 Port 完成。

## 菜单

`扩展功能 > 视频功能 > 构图辅助`：

- 显示构图线：开启 / 关闭（就是功能开关 `compose`，保存在 `GATE.CFG`）。
- 框线：关闭 / 2.39:1 / 1.85:1 / 4:3 / 1:1 / 9:16，默认 2.39:1。
- 中心准星：开启 / 关闭，默认开启。原厂菜单字库把“十”画成图标，所以不叫“十字准星”。

框线和准星的选择存到存储卡 `FENESTRA/P_COMPOSE.CFG`（16 字节，带校验；没有文件或
文件损坏时用默认值）。录像中写卡会被拒绝，之后自动重试。

## 画在哪里

- Port 每 200 ms 告诉插件画面在 OSD 层里的位置（`FX_SCENE_VIEW`）。照片 3:2 时是整个
  1024x682，视频 16:9 时是第 54 到 630 行。画面区域改变，线就重新算。
- 框是画面里最大的居中方框，线画在方框外侧：白 2 像素，外面再加黑 2 像素。画面本身
  就是所选比例时没有线。最多 8 个矩形。
- 只在实时显示时提交；菜单、i 菜单、信息画面里没有线。相机自己的图标始终在线的上面。
- Port 不能画（没有服务，或没有 `GLOBAL`、`ALPHA`、`VIEW` 能力）时，开关显示关闭并锁定。

线只是监看辅助，不写进照片或视频，也不裁切文件。

## 要求

- Port 提供 `camera.display.scene` v1 并带 `FX_SCENE_CAP_VIEW`
  （`include/port_scene_view.h`），以及 `camera.card.config` 的插件自用路径。
- 停用：关掉开关，或把 `compose.wlm` 改名为 `compose.wlm.disabled`。

## 验证

`python -B tests/run_tests.py` 运行 `tests/compose_policy_test.c`（各种画面的几何、记录）；
设置 `FENESTRA_SDK_DIR` 时还运行 `tests/compose_module_contract_test.c`（菜单、保存、
画面变化、拒绝后重试、服务不可用）。模拟器里看过后屏照片实时显示；取景器、视频模式和
录像中的画面还没有在真机上验证。
