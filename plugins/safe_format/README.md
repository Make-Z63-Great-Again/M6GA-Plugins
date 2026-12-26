# 格卡保护（safe_format）

“格卡保护”的菜单开关插件（portable WLM）。实际格卡拦截与清理保护均在 Port 内实现，插件本身不含固件地址，不直接读写卡。

## 维护者

- @Ran-ying

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：M6GA-Fenestra Port `v0.4.0-alpha.4`（Core ABI 3）。
- 依赖服务：`service:z63.menu`（v2）、`service:z63.gate`（v1）
- 冲突插件：无
- 闪存 / NVM：不写入，仅通过 `z63.gate` 读写 `GATE.CFG` 中的 `Z63_FEATURE_SAFE_FORMAT`（功能码 `32`，bit `31`）
- **服务端支持现状（重要）**：
  - 底座内置保护默认开启。开关使用 `safe_format`，功能码 32，对应配置位 31。
  - 底层格卡拦截器 `fx_card_port_safe_format()`（`src/platform/common/port_safe_format_glue.c`）读取的是 `fx_port_safe_format_enabled()` -> `s->safe_format_off`（默认 `0`，即开启），并在 `z63_menu_ui.c` 的系统分类页（`CAT_SYSTEM`）已自带内置「格卡保护」行（`0x7ff8u`，调用 `fx_port_safe_format_toggle()`）。
  - 配套修复版 Port 同步内置开关与配置位。在已有内置保护行的系统页隐藏重复的 `safefmt.gate` 行。
  - 本插件的 `plugin.json` 中 `switch.default` 保持为 `false`（不默认随包启用重复开关行）。

## 功能与使用

- `make pack` 使用 FAT32 短文件名 `FENESTRA/PLUGINS/safefmt.wlm`。独立构建仍生成 `safe_format.wlm`。
- 菜单位置：设定 -> 扩展功能 -> 系统 -> **格卡保护**（`cat_system`，`order: 30`，行 ID `safefmt.gate`）
- 底座格卡保护目标行为（由 Port `src/card_safe_format.c` 执行）：
  - 保护开启时，格式化带 `FENESTRA` 文件夹的卡仅清空媒体目录（如 `DCIM` / `MISC`），保留 `FENESTRA` 插件及其他文件夹。
  - 没有 `FENESTRA` 文件夹（`dir_open` 明确返回 `FX_SAFE_FORMAT_MISSING`）的卡按原厂流程格式化。
  - 探测失败或文件系统错误时拒绝格式化（fail-closed），不删除任何文件。
- 移除插件不会自动关闭底座内置保护。格式化仍可能删除素材，应先备份。

## 测试记录

- 宿主机测试：`python -B -m unittest discover -s plugins/safe_format/tests -v`（通过，3/3：清单/README 校验、与最新版 `z63_ext_abi.h` / `z63_ext_gate.c` ABI 及 `Z63_GATE_DEFAULT_MASK` 一致性校验、`module.c` + `m6ga_menu2_toggle.h` 完整交换契约测试）
- 构建校验：`python -B scripts/build_plugin.py safe_format` 与 `--compile`（portable EL0，`required=0x310000`）
- 未执行实体卡格式化，测试只验证开关与菜单协议。

## 更新日志

### v0.1.0 (2026-12-26)

- 拒绝保留字段异常的事件，菜单失效时重新注册，不重复切换或丢失保存请求。
- 从 `origin/dev-all-features-20261224` 迁入并适配 `m6ga.plugin/v1` 规范与自包含结构。
- 内联 `include/m6ga_menu2_toggle.h` 与对齐 `M6GA-Fenestra` v0.4.0-alpha.3 的 `include/fenestra_z63_sdk.h`，移除 `..` 路径依赖。
- `plugin.json` 补齐 `maintainers` 并为 `requires` 统一添加 `service:` 前缀。
- 补充 `Makefile`、标准五节 `README.md` 与宿主机契约单元测试，如实记录 `Z63_GATE_DEFAULT_MASK` 默认开启、未联动 `s->safe_format_off` 及尚未真机格卡的现状。
