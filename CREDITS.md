# 致谢与参考仓库（Credits & References）

本项目（`Make-Z63-Great-Again/M6GA-Plugins`）采用 [PolyForm Noncommercial License 1.0.0](LICENSE)（附 [EXCEPTIONS.md](EXCEPTIONS.md) 商业摄影额外许可，署名要求见 [NOTICE](NOTICE)）。

本文件完整列出项目在研究、架构设计、离线仿真、功能对照与工具链开发过程中致谢并参考过的所有上游开源项目与社区仓库。

## 许可证合规与使用边界声明

- **仅作参考 / 致谢，不并入不兼容代码或资产**：下表所有上游仓库均**仅作技术研究、功能行为对照、架构启发或开发调试参考与致谢**；本仓库**不并入**任何与 `PolyForm-Noncommercial-1.0.0` 不兼容的 **AGPL / GPL** 源代码、二进制载荷、图标或受保护资产。
- **独立许可归属**：上游各仓库的版权与许可证以对应仓库的 `LICENSE`、`NOTICE` 或 `README` 为准。未声明统一开源许可证的仓库仅列出链接以作致谢，不构成复制或再分发其代码、模型权重、固件或资源的授权。
- **无第三方专有素材托管**：任何 Nikon / RED 固件、密钥、第三方神经网络权重、商业字体或原厂受版权保护的图标均不由本仓库托管。

---

## 上游项目与参考仓库清单

| 上游项目 / 仓库 | 用途与主要参考点 | 上游许可证 | 本仓库合规边界 |
|---|---|---|---|
| **NLoader Developers**（[ShiSheng233/NLoader](https://github.com/ShiSheng233/NLoader) · [ShiSheng233/NLoader-apps](https://github.com/ShiSheng233/NLoader-apps)） | 面向 Nikon EXPEED 7 全系的开源扩展加载器、SDK、CLI 与相机端示例应用；启发早期插件生命周期与机内交互参考 | MIT + Commons Clause v1.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产（且本仓库仅面向 Fenestra Portable EL0 ABI） |
| **[WonderLantern/Fenestra](https://github.com/WonderLantern/Fenestra)** | 相机固件扩展运行时、`.wlm` Portable EL0 模块架构、服务 ABI 与 AnyZCam 卡启动打包设计上游 | CC BY-NC-SA 4.0（附 `EXCEPTIONS.md` 商业摄影许可） | 仅作架构上游参考/致谢；遵循各自 `LICENSE`/`NOTICE` 署名与边界，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[RdWing/z63patch](https://github.com/RdWing/z63patch)** | Nikon Z6III 固件补丁研究、功能行为对照与模拟器研究参考（上游注明 `DO_NOT_FLASH`） | AGPL-3.0-only | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[RdWing/z8-qemu](https://github.com/RdWing/z8-qemu)** | Nikon Z8 C3.11 QEMU 实验性仿真器（虚拟存储与多图层 UI 调试参考） | GPL-2.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[XinmiaoZhao/NikonFirmwarePatch](https://github.com/XinmiaoZhao/NikonFirmwarePatch)** | Nikon Z8 C3.11 社区补丁与高级摄影/视频功能行为对照参考 | GPL-3.0-only | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[WonderLantern/z63-qemu](https://github.com/WonderLantern/z63-qemu)** | Nikon Z6III QEMU 补丁与离线模拟/PTP 调试工具链参考 | 未声明顶层统一许可证（面向 QEMU 派生部分须按 QEMU GPL-2.0 核实） | 仅作离线调试参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[71031123/z63-qemu](https://github.com/71031123/z63-qemu)** | Z6III 全硬件基线离线 QEMU 仿真环境、虚拟存储与显示/录制扩展调试参考 | GPL-2.0 | 仅作离线调试参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[WonderLantern/zr-qemu](https://github.com/WonderLantern/zr-qemu)** | Nikon ZR 独立 QEMU 仿真器参考 | GPL-2.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[WonderLantern/nikon-fw-key-tool](https://github.com/WonderLantern/nikon-fw-key-tool)** | 早期 Nikon 固件密钥方案对照研究参考 | GPL-3.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[WonderLantern/z30-sapp](https://github.com/WonderLantern/z30-sapp)** | Nikon Z30 裸机 `SAPP.BIN` 引导机制参考 | MIT | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[WonderLantern/e7-bird-network](https://github.com/WonderLantern/e7-bird-network)** | EXPEED 7 鸟类识别神经网络 CPU 复现与验证研究参考 | 未声明统一软件许可（`NOTICE` 明确模型资产不附统一许可） | 仅作参考/致谢，不复制模型资产，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[AnyZcam/zplugin-examples](https://github.com/AnyZcam/zplugin-examples)** | SAPLUGIN v6/v7 `.zplugin` 格式与卡启动加载示例参考 | AGPL-3.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[AnyZcam/ZFlashCore](https://github.com/AnyZcam/ZFlashCore)** · **[ZFlashKit](https://github.com/AnyZcam/ZFlashKit)** · **[ZFlashCli](https://github.com/AnyZcam/ZFlashCli)** · **[cardtool](https://github.com/AnyZcam/cardtool)** | AnyZCam 免密钥卡启动安装、校验、回滚与启动卡工具链参考 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[Ran-ying/Z63](https://github.com/Ran-ying/Z63)** | EXPEED 7 固件容器结构与研究笔记参考 | MIT | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[PIPA12344/Fenestra-Z8-C311-source](https://github.com/PIPA12344/Fenestra-Z8-C311-source)** | Nikon Z8 C3.11 Fenestra 移植源码与工具链参考 | CC BY-NC-SA 4.0（附商业摄影例外） | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[QHXWL/zf-burst-precapture](https://github.com/QHXWL/zf-burst-precapture)** | Nikon Zf C3.01 Fenestra 连拍 / 预拍模块参考 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[QHXWL/zf-topscreen](https://github.com/QHXWL/zf-topscreen)** | Nikon Zf C3.01 肩屏信息定制模块参考 | CC BY-NC-SA 4.0 | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[JKWTCN/z7ii-extensions](https://github.com/JKWTCN/z7ii-extensions)** | Nikon Z7 II（EXPEED 6）开源固件扩展项目参考 | MIT | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[PuzzleFF/zfc-patchkit](https://github.com/PuzzleFF/zfc-patchkit)** | Nikon Zfc 功能补丁工具包参考 | MIT | 仅作参考/致谢，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |
| **[YCX81/expeed7-models](https://github.com/YCX81/expeed7-models)** | EXPEED 7 主体识别模型研究与模型文件格式说明参考（本仓库不托管模型权重，需用户自行获取） | 未声明顶层统一许可证（`README` 仅标注 `measurement/` 为 AGPL-3.0-only，模型与权重按上游单独条款处理） | 仅作参考/致谢，不复制模型或测量脚本，不并入与本仓库 PolyForm-Noncommercial-1.0.0 不兼容的 AGPL/GPL 代码或资产 |

---

## 社区致谢

感谢所有参与 Nikon EXPEED 7 逆向研究、仿真调试、插件测试、菜单本地化与安全边界审查的社区开发者与内测贡献者。若您发现本文件存在遗漏的参考来源或署名偏差，欢迎提交 Issue 或 PR 补充更正。
