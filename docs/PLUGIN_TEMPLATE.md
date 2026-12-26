# 插件目录模板

新建插件时，复制以下三份文件到 `plugins/<id>/` 并替换占位符。参考仓库内已验收的模板插件：`plugins/lang_switch/` 与 `plugins/grid_unlock/`。

## `plugins/<id>/plugin.json`

```json
{
  "schema": "m6ga.plugin/v1",
  "id": "example_plugin",
  "card_stem": "example",
  "version": "0.1.0",
  "kind": "portable",
  "target": "portable",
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
  "min_port_version": "v0.4.0-alpha.4",
  "provides": [],
  "conflicts": [],
  "switch": {
    "id": "example_plugin",
    "name_zh": "示例插件",
    "description": "一句话说明插件用途与是否写闪存",
    "default": false,
    "group": "system"
  },
  "menu": {
    "id": "example.gate",
    "place": "cat_system",
    "order": 100,
    "title_zh": "示例插件",
    "title_en": "Example plugin",
    "help_zh": "用一句话通俗说明该功能的作用，方便小白按问号键看懂。",
    "help_en": "Show extra menu options."
  }
}
```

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

- 原厂菜单位置：写明对应的尼康原厂菜单路径（无对应位置时写「无，挂于设定 › 扩展功能 › ...」）
- i 菜单入口：写明对应的 i 菜单项与交互一致性要求（如双端均须可选、状态/图标同步；不适用时写「无」）
- 回退位置（旧 Port 兼容）：设定 › 扩展功能 › ...（说明何时回退）
- 配置文件 / 资源路径：无
- 停用与回滚：在对应原厂菜单 / 扩展功能菜单中关闭开关或关闭总开关即可立即回滚

## 测试记录

- 宿主机测试：待补充
- 真机测试：待补充（冷启动 / 关机唤醒 / 总开关关闭回滚 / 卡槽）

## 更新日志

### v0.1.0 (YYYY-MM-DD)

- 初始版本，接入 M6GA-Plugins v1 规范。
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
