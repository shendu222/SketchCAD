# P9-02 能力边界表

> 执行日期：2026-11-28  
> 输入：`docs/baseline_freeze_report.md`、`tests/baseline/snapshots/baseline_snapshot.json`、命令注册表、文档模型、视图渲染入口、AI 命令执行入口。  
> 结论：协同适配层以非侵入方式新增；主工程 CMake 与业务源码未改动；默认关闭开关下，P9-01 基线回归通过。

## 1. 分类说明

| 分类 | 定义 | 是否允许协同改造直接修改 |
| --- | --- | --- |
| 核心能力 | 现状版、Web 版、移动版必须共用的业务规则与数据结构 | 否；只能通过稳定接口复用 |
| 客户端能力 | 单个端特有的会话、输入、权限与交互组织方式 | 可在各自端内实现，但不得改变核心语义 |
| 协同适配能力 | 服务端仲裁、待确认图层、主客户端确认、审计、导出触发等跨端协同规则 | 是；必须放在独立适配层或服务端 |
| 平台渲染能力 | Qt、WebGL、OpenGL ES 的画布实现 | 是；只消费统一几何数据，不得承载业务规则 |

## 2. 能力边界登记

| 能力 | 分类 | 现状版入口 | Web 版复用方式 | Android 版复用方式 | 边界结论 |
| --- | --- | --- | --- | --- | --- |
| 核心绘图图元与几何模型 | 核心能力 | `src/core/Element.cpp`、`src/core/Layer.cpp` | 核心引擎服务化后返回统一几何数据 | 只渲染服务端统一几何数据 | 不复制几何算法；跨端以几何等价为准 |
| 命令注册表与解释器 | 核心能力 | `src/core/Commands.cpp`、`src/core/CommandInterpreter.cpp`、`config/command_catalog.json` | 后端统一命令体系调用 | 通过后端命令 API 调用 | 命令注册表是唯一合法性来源 |
| 标准件模板与参数化生成 | 核心能力 | `src/core/StdPartCatalog.cpp`、`src/core/StdPartTemplate.cpp`、`data/stdpart/` | 服务端按版本加载模板并执行 | 识别意图后调用后端标准件命令 | 模板带版本，结果不得在端侧重算 |
| AI 路由与意图识别 | 核心能力 | `src/ai/NlAssistant.cpp`、`src/ai/MockProvider.cpp`、`src/ai/OpenAiProvider.cpp` | AI 编排服务调用统一命令体系 | AI 辅助入口调用后端 | 标准件意图优先，不得拆成通用绘图步骤 |
| 文档模型 | 核心能力 | `src/core/Element*.h`、`src/core/CadFormats.cpp` | 服务端正式图纸模型 | 服务端正式图纸预览 | 待确认变更与正式图纸分离 |
| 桌面 UI / 命令面板 | 客户端能力 | `src/ui/MainWindow.cpp`、`src/ui/CommandLine.cpp`、`src/ui/CommandPalette.cpp` | 浏览器工作台独立实现 | Android 页面独立实现 | UI 不承载核心业务规则 |
| 登录、权限与会话展示 | 客户端能力 | 协同开关关闭时不存在；适配层启用后接入 | Web 前端展示服务端鉴权结果 | Android 展示服务端鉴权结果 | 服务端校验为权威，客户端只展示 |
| 协同会话与用户身份 | 协同适配能力 | 新增 `ICollabAdapter` 接口 | 复用同一接口语义 | 复用同一接口语义 | 放入独立适配层，不侵入核心 |
| 图纸版本与待确认变更 | 协同适配能力 | 接口字段覆盖 `DrawingVersion`、`PendingChange` | 服务端仲裁 | 服务端仲裁 | 客户端不得写正式图纸 |
| 专属待确认图层 | 协同适配能力 | 接口字段覆盖 `PendingLayer` | WebGL 图层渲染 | OpenGL ES 图层渲染 | 图层来源标识跨端一致 |
| 主客户端确认 / 拒绝 / 移交 | 协同适配能力 | 接口字段覆盖 `MainClientInfo` | Web 前端交互 | Android 前端交互 | 只有主客户端确认后才合并正式版本 |
| 审计记录 | 协同适配能力 | 接口字段覆盖 `AuditRecord` | 服务端查询与展示 | 服务端查询与展示 | 只追加不修改 |
| 导出触发 | 协同适配能力 | 接口字段覆盖 `ExportRequest` | 导出 API | 导出 API | 只能导出服务端正式版本 |
| Qt / WebGL / OpenGL ES 渲染 | 平台渲染能力 | Qt 画布 | WebGL 画布 | OpenGL ES 预览 | 统一几何数据，像素差异外的语义必须一致 |

## 3. 非侵入式边界原则

1. 适配层接口独立放在 `src/collab/`，不引用现有业务源码类型，不修改 `CMakeLists.txt` 主工程目标。
2. 默认配置 `config/collab_adapter.json` 中 `enabled=false`；主程序不加载该适配层。
3. 骨架方法全部返回 `CollabStatus::NotImplemented`，不接入网络、数据库或服务端的真实合并逻辑。
4. 契约测试在 `tests/collab/` 独立 CMake 工程中运行，使用本地假实现验证接口，不产生外部依赖。
5. 若后续接入真实协同服务，必须先通过 P9-03 的服务端契约与 P9-06 的三端协同验证。

## 4. 本次修改文件清单与状态

| 文件 | 类型 | 状态 |
| --- | --- | --- |
| `src/collab/CollabTypes.h` | 新增接口数据类型 | `PASS` |
| `src/collab/ICollabAdapter.h` | 新增适配层接口 | `PASS` |
| `src/collab/CollabFeatureSwitch.h` / `.cpp` | 新增运行时开关 | `PASS` |
| `src/collab/CollabAdapterSkeleton.h` / `.cpp` | 新增适配层骨架 | `PASS` |
| `config/collab_adapter.json` | 新增默认关闭配置 | `PASS` |
| `tests/collab/CMakeLists.txt` | 新增独立测试工程 | `PASS` |
| `tests/collab/adapter_contract_test.cpp` | 新增契约测试 | `PASS` |
| `docs/capability_boundary.md` | 新增能力边界文档 | `PASS` |
| `docs/adapter_contract.md` | 新增适配契约文档 | `PASS` |
| `docs/prompt_entry_map.md` | 新增提示词入口映射 | `PASS` |

未修改任何已跟踪的业务源码或主工程 `CMakeLists.txt`；未执行提交或推送。
