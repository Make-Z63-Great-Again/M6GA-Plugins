# 插件目录模板

新建插件时，复制以下两份文件到 `plugins/<id>/` 并替换占位符。

## `plugins/<id>/plugin.json`

```json
{
  "schema": "m6ga.plugin/v1",
  "id": "example_plugin",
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
    "card.files",
    "z63.menu"
  ],
  "provides": [],
  "conflicts": [],
  "switch": {
    "id": "example_plugin",
    "name_zh": "示例插件",
    "description": "一句话说明插件用途与是否写闪存",
    "default": false,
    "group": "system"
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
- 最低底座：`M6GA-Fenestra` v0.4.0-dev.6（ABI 3）
- 依赖服务：`card.files`、`z63.menu`
- 冲突插件：无
- 闪存 / NVM：不写入，仅会话级生效

## 功能与使用

- 菜单位置：设置 -> 扩展功能 -> ...
- 配置文件 / 资源路径：无
- 停用与回滚：在扩展功能菜单中关闭开关或关闭总开关即可立即回滚

## 测试记录

- 宿主机测试：待补充
- 真机测试：待补充（冷启动 / 关机唤醒 / 总开关关闭回滚 / 卡槽）

## 更新日志

### v0.1.0 (YYYY-MM-DD)

- 初始版本，接入 M6GA-Plugins v1 规范。
```
