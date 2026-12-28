# 插件目录模板（`m6ga.plugin/v2`）

新建插件时，复制以下三份文件到 `plugins/<id>/` 并替换占位符。严格遵守 [AGENTS.md](../AGENTS.md) §0：**「扩展功能」只放开关，所有选择内容必须放进原厂菜单（及对应 `i` 菜单）**。

## `plugins/<id>/plugin.json`

```json
{
  "schema": "m6ga.plugin/v2",
  "id": "example_plugin",
  "card_stem": "example",
  "version": "0.1.0",
  "kind": "portable",
  "target": "portable",
  "name_zh": "示例插件",
  "name_en": "Example Plugin",
  "description_zh": "一句话说明功能效果与是否写入机身闪存。",
  "description_en": "Short description of what this plugin does.",
  "category": "photo",
  "maintainers": [
    "@your-github-handle"
  ],
  "entry": "src/module.c",
  "sources": [],
  "includes": [
    "include"
  ],
  "required": "0x370000",
  "optional": "0x0",
  "feature_id": "org.m6ga.example_plugin",
  "requires": [
    "service:card.files",
    "service:z63.menu"
  ],
  "provides": [],
  "conflicts": [],
  "min_port_version": "v0.4.0-alpha.4",
  "switch": {
    "id": "example_plugin",
    "name_zh": "示例插件",
    "description": "扩展功能菜单仅保留开关，不写入闪存",
    "default": false,
    "group": "photo"
  },
  "menu": {
    "id": "example.gate",
    "place": "cat_photo",
    "order": 100,
    "title_zh": "示例插件",
    "title_en": "Example plugin",
    "help_zh": "开启后在原厂菜单使用示例功能。",
    "help_en": "Enable options in stock menu."
  },
  "menus": {
    "extensions_switch": {
      "place": "cat_photo",
      "path_zh": "设定 › 扩展功能 › 照片 › 示例插件",
      "path_en": "Setup > Extensions > Photo > Example",
      "control": "toggle"
    },
    "native_menus": [
      {
        "place": "native_photo_image",
        "path_zh": "照片拍摄菜单 › 图像品质",
        "path_en": "Photo Shooting Menu > Image Quality",
        "i_menu_path_zh": "i 菜单 › 图像品质",
        "i_menu_path_en": "i menu > Image Quality",
        "control": "choice",
        "note_zh": "示例：所有档位/选项均挂入原厂菜单"
      }
    ]
  },
  "assets": [],
  "compat": {
    "camera_models": [
      "Nikon Z6III"
    ],
    "firmware": [
      "C2.01"
    ],
    "min_port_version": "v0.4.0-alpha.4",
    "verified_hardware": [
      {
        "model": "Nikon Z6III",
        "firmware": "C2.01",
        "port_version": "v0.4.0-alpha.4",
        "date": "YYYY-MM-DD"
      }
    ]
  }
}
```

> **双分支差异**：
> - **`main`（稳定验收）**：仅收已真机验收插件，`version` 不得带预发布后缀，`compat.verified_hardware` 必须填写至少一条真实实测记录，PR 仅允许修改 `plugins/<id>/`。
> - **`dev`（当前第三轮内测）**：CI 使用 `scripts/build_plugin.py --channel beta`，允许预发布版本号（如 `0.1.0-beta.1`）与待补全的 `verified_hardware`；每次改动或测试状态变化必须同步更新 [handoff.md](handoff.md)。

## `plugins/<id>/README.md`

```markdown
# 示例插件（example_plugin）

一句话说明插件功能。

## 维护者

- @your-github-handle

## 支持环境与依赖

- 机型 / 固件：Nikon Z6III C2.01
- 最低底座：`M6GA-Fenestra` v0.4.0-alpha.4（ABI 3）
- 依赖服务：`card.files`、`z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，仅会话级生效

## 功能与使用

- 扩展功能菜单开关：设定 › 扩展功能 › 照片 › 示例插件（仅 ON/OFF 开关，不含选择项）
- 原厂菜单选择位置：照片拍摄菜单 › 图像品质
- i 菜单入口：i 菜单 › 图像品质（与原厂菜单行为及状态一致）
- 配置文件 / 资源路径：无
- 停用与回滚：在扩展功能菜单中关闭开关即可恢复原厂状态

## 测试记录

- 宿主机测试：待补充
- 真机测试：待补充（冷启动 / 关机唤醒 / 总开关关闭回滚 / 卡槽）

## 更新日志

### v0.1.0 (YYYY-MM-DD)

- [added] 初始版本，接入 M6GA-Plugins v2 清单与下载器规范。
```

## `plugins/<id>/Makefile`

```makefile
PYTHON ?= python3
REPO_ROOT := $(abspath ../..)
PLUGIN_ID := example_plugin
FENESTRA_SDK_DIR ?= $(REPO_ROOT)/../M6GA-Fenestra

.PHONY: all build validate test clean
all: build

build:
	$(MAKE) -C "$(REPO_ROOT)" plugins PLUGINS="$(PLUGIN_ID)" PYTHON="$(PYTHON)" FENESTRA_SDK_DIR="$(abspath $(FENESTRA_SDK_DIR))"

validate:
	$(PYTHON) -B "$(REPO_ROOT)/scripts/build_plugin.py" "$(PLUGIN_ID)"

test:
	$(PYTHON) -B -m unittest discover -s tests -v

clean:
	rm -rf "$(REPO_ROOT)/build/$(PLUGIN_ID)"
```
