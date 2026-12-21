# WLM 插件开发与交付规范 v1 草案

适用范围为 Nikon Z6III C2.01 的 M6GA 插件。本文定义将来统一构建的输入和输出。下文的 `plugin.json` 和 `release.json` 是拟议的仓库约定，当前 Fenestra 不读取这两个文件。本文未要求开发者现在移动仓库。

## 0. 三仓边界、分支规范与安全红线

三仓按职责拆分，不把单仓目录原样复制到每个仓库：

| 仓库 | 职责 | 分支命名 |
|---|---|---|
| `M6GA-Fenestra` | 薄 Boot / Core / SDK / Port 原语：启动与门控、Hook/cave 骨架、快照回滚、SDK 服务宿主 | `<topic>-<yyyymmdd>` |
| `M6GA-Plugins` | 插件业务逻辑与 `.wlm` 交付物：菜单交互、解析、状态机、配置、曲线数据等 | `dev-<功能名>` |
| `M6GA-devtools` | 调试、审计与 CLI 工具：debug bridge、导出检查、只读分析工具等 | `<topic>-<yyyymmdd>` |

- M6GA-Plugins 中每个新功能开发，以及从 Fenestra 迁出的既有功能收口，都必须开统一命名的 `dev-<功能名>` 分支，例如 `dev-video-color-lut`、`dev-opengate`。一个分支只做一件事，功能合入后删除；禁止直接在 `main` 或杂名分支上提交。
- `dev-<功能名>` 只在 M6GA-Plugins 使用；M6GA-Fenestra 与 M6GA-devtools 沿用各自的 `<topic>-<yyyymmdd>` 规范，两套并行、不混用。
- 三仓共守的安全红线：不写 Flash / NOR / NVM，不写卡；`APP_READY` 之前禁止任何卡 I/O；新功能默认关闭（fail-closed）；插件内禁止裸固件地址（地址表与 `*_routes.S` 不进插件仓，插件只经 SDK 服务句柄访问）；`push` 前 `tools/check_public_export.py` 必须 0 违规，且不得自行 `push`。

## 1. 一个目录交付一个插件

独立仓库根目录与将来的 `plugins/<id>/` 内容一致。以示例插件 `frame_guide` 为例，编译所需文件都随这个目录交付。

```text
frame_guide/
├── plugin.json
├── README.md
├── LICENSE
├── src/
│   ├── module.c
│   └── geometry.c
├── include/
│   └── geometry.h
└── tests/
```

- 插件 ID 与 SDK 的 `--id` 一致，使用 1 至 15 个小写 ASCII 字母、数字、下划线或短横线，避开 Windows 保留名。目录名、清单的 `package_id`、产物主文件名必须一致。中文名称用于界面显示。
- 源文件可保留现有子目录名。入口和依赖全部显式声明。路径相对插件根目录，禁止绝对路径、向上越界、跨插件引用和依赖开发者本机目录。SDK 路径由构建方传入。
- 共享代码随插件携带，或通过已声明的 SDK 接口使用。资源、主机端工具、测试和文档可以同仓。构建输出放在独立工作目录，不覆盖源码。
- README 写明支持的机型、固件、SDK 提交、最低 BOOT/Port 组合、菜单位置、资源格式、配置路径、冲突、停用方法和实测范围。保留作者、许可证、第三方声明及例外条款。

## 2. 声明构建输入

开发者维护 UTF-8 无 BOM 的 `plugin.json`。以下是使用查询、菜单和绑定能力的 Portable 示例。示例中的插件名和路径仅用于说明。

```json
{
  "schema": "m6ga.plugin/v1",
  "id": "frame_guide",
  "version": "1.0.0",
  "kind": "portable",
  "target": "portable",
  "entry": "src/module.c",
  "sources": ["src/geometry.c"],
  "includes": ["include"],
  "required": "0x310000",
  "optional": "0x0",
  "feature_id": "org.m6ga.frame_guide",
  "requires": [],
  "provides": [],
  "conflicts": []
}
```

| 字段 | 规则 |
|---|---|
| `schema`、`id`、`version` | 必填。使用上面的模式标识和语义化版本。版本描述插件本身 |
| `kind`、`target` | 必填。Portable 使用 `portable` 和 `portable`，本机型 Native 使用 `native` 和 `z63-c201` |
| `entry` | 必填。唯一主编译单元，对应 `fenestra.py module` 的位置参数 |
| `sources`、`includes` | 有序数组，缺省为空。逐项传入 `--source` 和 `--include-dir`，入口不重复列入 |
| `required`、`optional` | 必需能力显式声明，可选能力缺省为零。按实际调用申请，不直接照抄示例 |
| `feature_id` | 稳定的逻辑功能标识，缺省使用插件 ID。跨机型实现可共享同一功能标识 |
| `requires`、`provides`、`conflicts` | 按 SDK 参数格式逐项传入，缺省为空。记录依赖、提供的服务及互斥功能 |
| `sdk_sources`、`simd`、`optimize` | 可选。SDK 内相对路径数组、布尔值、优化级别字符串。默认分别为 `[]`、`false`、`"2"` |
| `switch` | 可选。需要主线开关元数据时使用，包含 `id`、`name_zh`、`description`、`default`、`group`。新功能默认关闭，须确认 Port 已实现相应开关 |

有资源生成或汇编预处理时，在插件内提供独立、可复现的准备步骤，文档列明输入和输出。统一构建器应显式支持并审核这些步骤，遇到不支持的字段、同名产物或缺失依赖时停止。禁止仅靠扫描目录自动执行任意仓库脚本。

## 3. 编译与框架兼容

| 类型 | 入口 | WLM 格式 | 运行要求 |
|---|---|---|---|
| Portable | `fenestra_module_entry` | 当前正式包使用 v2、入口 ABI 1。SDK 也定义了带栈参数的 v3 | EL0 服务接口，能力和设备绑定由 Port 提供 |
| Native | `fenestra_native_entry` | v4、入口 ABI 2 | 指定机型与固件，依赖支持 Native 常驻模块及所需服务的 BOOT 和 Port |

WLM 是以 `FENESTRA` 为前八字节的 AArch64 二进制容器，含目标标识、摘要、段、入口和重定位信息。格式版本、入口 ABI、插件版本与底座 Loader ABI 分别管理。重命名文件不能转换类型。

现有 [SDK 编译入口](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/blob/db8e90a25b10da5ddcfb8ccf9e5a6354f68e5c44/host/build_sdk_module.py) 可独立使用。以下示例从插件根目录执行，环境变量 `FENESTRA_SDK` 指向已检出的框架源码。使用 Python 3 和 SDK 对应的 Clang、LLD。

```sh
python3 -B "$FENESTRA_SDK/fenestra.py" module src/module.c \
  --id frame_guide --version 1.0.0 --portable \
  --required 0x310000 --optional 0x0 \
  --feature-id org.m6ga.frame_guide \
  --include-dir include --source src/geometry.c \
  --emit-manifest --output-dir build/frame_guide
```

Native 构建使用 `--native --target z63-c201`，按匹配 SDK 的要求在本地提供 C2.01 原厂应用正文的 SHA-256。不要使用完整升级包的摘要。当前 [Native 支持提案](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/pull/1) 有独立的 SDK 与 Port 要求，不能据此推断现有发布包能够加载 Native。构建记录应固定 SDK 提交、编译器和链接器版本。

## 4. 卡包与发布

```text
FENESTRA/
├── frame_guide.wlm
└── frame_guide.manifest.json
```

以上展示插件部分。整卡还需要配套的 BOOT、Port 和资源。安装时不要在卡上复制开发目录或为每个 WLM 新建同名子目录。

- `<id>.wlm` 是机内加载文件。配套的 `<id>.manifest.json` 由 SDK 生成，采用 `fenestra.module-manifest/v1`，记录目标、入口 ABI、能力、文件长度、SHA-256 和依赖。不要手填摘要或复用旧版清单。
- C2.01 发布包使用 `FENESTRA/`。当前 [嵌入式 Port](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/blob/db8e90a25b10da5ddcfb8ccf9e5a6354f68e5c44/src/platform/z63_c201/storage_paths.h) 优先扫描 `FENESTRA/PLUGINS/`，非嵌入式则顺序相反。[目录枚举逻辑](https://github.com/Make-Z63-Great-Again/M6GA-Fenestra/blob/db8e90a25b10da5ddcfb8ccf9e5a6354f68e5c44/src/platform/z63_c201/catalog.c) 在首选目录打不开或枚举到零条目等条件下回退。两个目录不会自动合并。每套卡包统一选择一处，不能在两处混放。
- 优先使用框架提供的启动盘和文件接口。需要固定 A 盘的功能必须在 README 明示。首次发布应说明 exFAT 长名支持情况，FAT32 短名映射由整卡打包流程处理。
- 统一构建建议以 `release.json` 显式列出正式插件 ID。单插件构建只编译指定目录，全量构建只遍历发布清单。使用独立的空输出目录，全部成功后再汇总。未经批准的私有仓库、实验模块和本机诊断文件不得自动进入公开包。
- 保留现有框架对 `.wlm.disabled` 和开关状态的处理。配置使用插件独立的命名空间，避免覆盖其他插件和用户已有设置。

## 5. 正式收录前的检查清单

- [ ] 在干净目录独立编译成功。将同一目录放入统一构建环境后，使用相同 SDK 与参数逐字节比较 WLM，检查清单中的摘要、大小、能力和入口 ABI。
- [ ] 检查 ID、依赖、资源路径和服务冲突。明确必要绑定缺失、资源损坏、缺卡或不支持目标时如何退出。
- [ ] 验证初始化失败回滚、停止新任务、回调退出和资源释放。Native 模块需说明线程归属、Hook 冲突及恢复顺序。
- [ ] 分别记录主机测试、QEMU 和真机结果。真机覆盖实际功能、冷启动、关机唤醒、禁用与恢复，以及声称支持的卡槽。
- [ ] 确认代码和资源可公开，保留原始授权和来源。排除密钥、固件、机身转储、个人路径、调试日志和未审核的构建产物。
