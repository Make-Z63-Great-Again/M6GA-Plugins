# M6GA-Plugins

本项目收录测试成熟、正式发布的 Fenestra WLM 插件。

[WLM 插件开发与交付规范 v1 草案](CONTRIBUTING.md) 供各插件仓库的维护者评审。当前只定义约定，现有源码与构建入口仍在原仓库。

## 目录约定

- 开发时，一个插件对应一个独立目录。私有仓库的插件根目录应能整体放入 `plugins/<id>/`，无需改代码或调整相对路径。
- 构建后，每个插件生成 `<id>.wlm` 和 `<id>.manifest.json`。多个插件的产物放在同一层。
- 安装时，按匹配的 BOOT 和 Port 选择目录。当前 [C2.01 发布包](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/releases/tag/v0.1.0-c98c21e) 使用卡根目录下的 `FENESTRA/`。Native 扩展需先确认对应版本的框架支持。

插件编译可以独立进行。真机验证需要匹配的 BOOT、Port 和机身固件。

## 许可证

本仓库的代码按 [PolyForm Noncommercial 1.0.0](LICENSE) 提供，摄影用途的额外许可见 [EXCEPTIONS.md](EXCEPTIONS.md)，署名声明见 [NOTICE](NOTICE)。与 Fenestra 主线一致。

黑电平修正、变形还原、H.265 码率档、N-Log 降噪、RAW 预拍、Open Gate 和 ProRes 422 档位七个插件在首次发布前拿掉，对应的 Port 服务也已移除。
