# PC 版绘图程序扩展 Web / 单机 / 联机协同：实现清单与验收标准

> 日期：2026-11-30
> 性质：基于现有代码审计的改造清单，供实施与验收使用。本次仅输出文档，未修改任何代码。
> 目标：保持与 PC 版功能完全一致、操作逻辑相同；充分复用现有代码与逻辑，避免重复实现；Web 同时支持鼠标、菜单、命令行三种输入，并支持多用户协同绘图。

---

## 1. 结论与基线事实

项目已存在 Web 前端、后端、协同适配层与三版本改造方案，但**当前 Web 版尚不满足“与 PC 功能完全一致、三种输入、多用户协同”目标**：

- Web 画布只有选择/平移/缩放（`web/src/ui.ts:474-506`），不能鼠标绘制；
- 没有菜单/工具栏/命令面板（`web/src/ui.ts:29-111`）；
- 命令行只是输入框+按钮（`web/src/ui.ts:59-60,459-461`），无补全/历史/分段提示；
- 后端仅 `line/circle/rect/stdpart` 产生真实几何（`backend/src/GeometryCommandAdapter.cpp:56-86`），`stdpart` 是示意线段，不是真实模板库；PC 有 223 条命令（`config/command_catalog.json`）；
- 协同已有版本号、幂等键、主客户端确认、服务端权限矩阵、待确认图层，但同步为 1200ms 轮询（`web/src/config.ts:6`、`ui.ts:509`），无实时推送、远端光标、远端选中或正在绘制的临时图元。

关键代码事实：

1. `sketchcad_core` 已是静态库（`CMakeLists.txt:234-247`），链接 Qt Core/Gui/Qml/Sql/Network，**无 QtWidgets 依赖，但不是纯 C++**；`sketchcad_gui` 才依赖 Widgets/PrintSupport（`CMakeLists.txt:255-265`）。
2. 后端**没有链接** `sketchcad_core`（`backend/CMakeLists.txt:17-42`），`GeometryCommandAdapter` 是按桌面语义重写的小子集——这是“充分复用”的首要整改点。
3. PC 存在**两条写模型路径**：
   - 一次性命令：菜单/命令行/AI → `CommandInterpreter::execute`（`src/core/CommandInterpreter.cpp:165-221`）→ `CommandRegistry` → `SketchModel`；
   - 交互绘制：菜单/工具条 `setActiveTool` → `ITool/ToolManager/GraphicsView` 状态机 → `commitElement()` 直接 `model_->addElement`（`src/ui/GraphicsView.cpp:3801-3806`），**绕过命令解释器**。
4. 已有可照搬的复用范式：`sdk/include/SketchCAD/hosting_abi.h:93-113` 定义纯 C ABI 的 `exec_command` / `set_tool` / `command_names`，`src/host/SketchCadHosting.cpp:625-668` 是已验证实现；宿主只交换 UTF-8 JSON 与命令文本。
5. `SketchModel::toDrawingJson/applyDrawingJson` 的 `formatVersion=1`（`src/core/SketchModel.cpp:3913-3986`）是跨端数据契约。
6. 协同已有服务端乐观并发：`src/server/CollabServerService.cpp:48-176` 校验 `expectedRevision`，`InMemoryCollabRepository.cpp:121-132` 幂等去重；无 OT/CRDT/实体锁，内存仓库事务为伪回滚（`InMemoryCollabRepository.cpp:18-42`）。
7. `src/collab/ICollabAdapter.h` 是纯 C++17、无 Qt，后端与移动端可直接复用；但 `docs/adapter_contract.md:11` 声称“主工程不链接适配层”，与当前 CMake 已编入 core 不一致，实施前需统一边界描述。
8. 三种模式已有开关基础：`src/collab/CollabFeatureSwitch.cpp:22-30` 默认 `enabled=false`，`src/ui/MainWindow.cpp:4453-4472` 关闭时不创建适配器。
9. 文档修正：容器部署脚本并非完全没有——`web/Dockerfile` 与 `web/docker-compose.yml` 存在，但仅托管前端静态资源；缺后端 Dockerfile 与全栈 Compose，且从未实跑（`docs/deployment_and_usage_guide.md:287`）。

---

## 2. 改造原则

- **基线不动**：单机默认行为与冻结基线一致，`CollabFeatureSwitch` 关闭时不发网络请求。
- **核心复用**：后端链接 `sketchcad_core`，命令、几何、图元、标准件、格式、约束求解全部来自 PC；不重写命令语义。
- **命令同源**：鼠标、菜单、命令行、AI 最终汇聚到同一命令执行/交互状态机；对 PC 的两条写路径要先抽象出平台无关的交互状态机，避免分叉。
- **服务端权威**：正式图纸只能由服务端事务写入；客户端只提交待确认变更；Web 浏览器缓存不得替代服务端正式图纸。
- **权限服务端裁决**：前端镜像矩阵只做即时提示，服务端为唯一权威。

---

## 3. 分模块实现清单

每个模块均说明：与 PC 版的对应关系、支持的输入方式、协同场景下的行为要求、验收标准。

### M1 核心引擎复用与服务化（P0）

- **PC 对应**：`sketchcad_core`（`CMakeLists.txt:234`）、`CommandInterpreter`、`SketchModel`、`StdPartTemplate`、`CadFormats`；替换 `GeometryCommandAdapter`。可照搬 `hosting_abi.h` + `SketchCadHosting.cpp` 的“JSON 字节 + 命令文本”接入模式。
- **输入方式**：鼠标/菜单/命令行均只产出“命令+参数”，由服务端调用同一 `CommandInterpreter::execute` 求几何；Web 端不自行推导几何。
- **协同行为**：引擎在服务端执行并输出统一 `geometryJson`；执行前经权限与危险命令确认网关；单机模式本地走同一引擎，结果必须逐点一致。
- **验收标准**：后端链接 `sketchcad_core` 构建通过；`line/circle/rect/stdpart` 与 PC 输出坐标/图层逐项一致；`stdpart` 使用真实模板库而非占位线段；223 条命令可列举且执行语义与 PC 同源；`docs/backend_mvp_report.md:15,103` 与 `docs/web_frontend_report.md:118` 的“真实核心引擎几何等价 SKIPPED”项转为 PASS。

### M2 命令执行总线与参数契约（P0）

- **PC 对应**：`CommandInterpreter.h:24-34` 的 `execute/completions/history/lastCommand/nearestCommands`、`CommandArgParser.h`、`AliasTable`、`CommandCatalog`；注意 PC 的交互绘制路径绕过命令总线，必须先统一或复刻。
- **输入方式**：三路统一进入命令总线；命令行额外支持 Tab 补全、↑↓ 历史、空输入重复、选项关键字（C/U）与点注入（`GraphicsView.h:132-133`）。
- **协同行为**：所有写操作走同一提交通道，禁止某输入路径绕过版本检查；危险命令无 `confirmed` 返回 `CONFIRMATION_REQUIRED`，Web 当前无确认入口（`ui.ts:349-351`）必须补齐。
- **验收标准**：同一命令经鼠标、菜单、命令行执行得到相同 `payloadJson/contentHash`；危险命令二次确认链路在三输入下均可用且行为一致；readonly 被服务端拒绝（业务码 3）。

### M3 鼠标绘制交互与预览（P0，依赖 M1/M2 的状态机抽象）

- **PC 对应**：`GraphicsView.cpp` 工具状态机、`src/ui/tools/ITool.h:97-121`、`ToolManager.cpp:21-41,76-204`、`ToolRegistry.h:9-24,43-59`、`Snap`、`GripOps`；Web 当前仅有 `ui.ts:474-506` 的选择/平移/缩放。
- **输入方式**：鼠标点击取点、橡皮筋预览、双击/右键结束；菜单选工具后进入同一状态机；命令行可注入坐标与选项，三者共享待定点与预览状态。
- **协同行为**：本地绘制产生差量并进入本人待确认图层；正在绘制的临时图元、光标与选中态通过 presence 通道广播；只读用户不能进入绘制工具；同一实体并发按 M9 处理。
- **验收标准**：Web 鼠标完成 `line/circle/arc/rect` 全流程并与 PC 同命令几何一致；正交/捕捉/极轴行为一致；A 绘制中的临时线 B 可见；三客户端同时绘制不同图元互不覆盖。

### M4 菜单、工具栏与命令面板（P1）

- **PC 对应**：`FeatureMenu.h:15-...` 单一数据源+准入评估、`CuiManager.h`、`MainWindow.cpp:1381-2272`、`CommandPalette.cpp`；Web 无菜单结构。
- **输入方式**：菜单激活后转命令/工具，与鼠标工具、命令行共享工具状态与禁用原因；支持快捷键与右键上下文菜单。
- **协同行为**：菜单可用性 = PC 准入条件 ∧ 会话权限；确认/拒绝/移交/导出按角色显隐；菜单可展示待确认图层来源。
- **验收标准**：菜单分组/标题/禁用原因与 PC 一致；同一功能走菜单、鼠标、命令行结果哈希一致；readonly 写菜单禁用且服务端拒绝；非主客户端看不到确认入口。

### M5 命令行与 AI 文本入口（P1）

- **PC 对应**：`src/ui/CommandLine.cpp:31-179`、`AiAssistantPanel`、`NlAssistant` 三种返回形态；Web 目前只是输入框+按钮（`ui.ts:59-60,459-461`）。
- **输入方式**：Enter 提交、Tab 补全、↑↓ 历史、空格重复、分段提示/选项、绝对/相对 `@dx,dy`/极坐标 `d<a`；AI 裸命令/JSON/工具调用同入口。
- **协同行为**：与 M2 共用权限与确认；AI 生成结果同样进入待确认图层，不得绕过主客户端。
- **验收标准**：逐项对照 PC 的补全/历史/提示/重复；三类坐标写法结果一致；AI 三种返回形态在三端执行出图一致；危险命令未经确认不执行。

### M6 文档模型、图层与序列化（P1）

- **PC 对应**：`Element`、`SketchModel`、`Layer`、`DrawingDb`、`CadFormats`、`UndoDelta`；跨端契约 `SketchModel::toDrawingJson/applyDrawingJson` 的 `formatVersion=1`（`SketchModel.cpp:3913-3986`）；Web 类型见 `state.ts:1-16`。
- **输入方式**：三输入只改模型，不直接拼 JSON；撤销/重做与模型绑定，`UndoDelta.cpp` 差量化可复用。
- **协同行为**：正式图纸与待确认变更分离存储；每用户独立图层含 `authorClientId/displayName/color/lineStyle`；撤销只作用于本地未提交变更，确认后不可单方撤销。
- **验收标准**：同一图纸 PC/Web 图元类型、尺寸、坐标、图层归属一致；A/B 图层互不混写；undo/redo 三输入行为一致；DXF/STEP/DWG 导入结果一致（或明确裁剪边界）；任何序列化改动兼容 `formatVersion=1` 版本守卫。

### M7 WebGL 渲染与视图（P1）

- **PC 对应**：`ElementItem::buildPath`（`GraphicsView.h:76`）、12 类图元；WebGL 当前只渲染 line/rect/circle（`webgl.ts:176-211`），待确认图层是占位斜线（`webgl.ts:206-209`）。
- **输入方式**：鼠标拾取/平移/缩放/框选；菜单视图命令；命令行 `zoom/fit` 等视图指令。
- **协同行为**：渲染只消费统一几何；待确认图层必须渲染其真实 `payloadJson` 并按用户配色；像素级差异允许，图元语义/尺寸/图层归属不得改变。
- **验收标准**：12 类图元在 Web 与 PC 渲染几何一致；远端图层显示真实图形与来源色；三端看到同一正式版本；三输入触发的视图操作一致。

### M8 协同会话、权限与主客户端（P0）

- **PC 对应**：`ICollabAdapter.h`（纯 C++17，可复用）、`HttpCollabAdapter.cpp`、`CollabPanel.cpp`、`MainWindow.cpp:4453-4472`；服务端 `PermissionService.h:8-56`、前端 `permissions.ts:15-43`。
- **输入方式**：菜单/按钮加入、创建、移交；命令行可增加会话管理命令；鼠标画布仅体现权限提示。
- **协同行为**：服务端权威；`main_client` 为会话级 `clientId+userId` 双匹配；readonly/editor/main_client/admin 矩阵；修复文档声称但代码缺失的 admin override 审计标记（`docs/permission_matrix.md:14` vs 实际审计文本）；统一 `docs/adapter_contract.md:11` 与当前 CMake 的链接边界描述。
- **验收标准**：三端加入同一会话得到同一 effectiveRole；readonly 三输入均被拒；非主客户端确认/拒绝/移交被拒；移交后旧主客户端确认失效；审计含覆盖标记。

### M9 并发冲突、版本与合并（P0）

- **PC/后端对应**：`CollabServerService.cpp:48-176`、`InMemoryCollabRepository.cpp:121-132`；现状为“先确认者胜、后者显式失败”，无 OT/CRDT/实体锁，内存仓库事务非真实回滚。
- **输入方式**：三输入产生的变更统一携带 `changeId/idempotencyKey/expectedRevision/contentHash` 提交，不存在绕过路径。
- **协同行为**：两人可同时提交待确认；先确认者使 revision+1，后者确认时返回 Conflict，必须重载重提交，禁止静默覆盖；同一实体并发需显式冲突提示或实体级锁；修复伪事务并落地 MySQL 真事务。
- **验收标准**：A/B 同改一条线，仅一个被确认，另一个收到冲突并可 rebase；重复幂等键不产生第二条；拒绝留审计不改版本；并发压测无重复版本；三端 revision 一致。

### M10 状态同步与操作可见性（P1）

- **对应现状**：Web 轮询 1200ms（`config.ts:6`、`ui.ts:509`）、HTTP `Connection: close`（`HttpServer.cpp:254`）、无 presence；审计见 `CollabTypes.h:81-89`。
- **输入方式**：菜单（刷新/审计面板）、命令行（`sync/audit` 类命令）、鼠标（远端光标悬停提示）。
- **协同行为**：提交/确认/拒绝/移交/版本/导出广播所有在线端；在线成员、远端光标、远端选中、正在绘制临时图元可见；断线重连按 revision 追平；正式与待确认状态不得混淆。
- **验收标准**：A 提交后 B 在约定阈值内看到图层；确认后三端 revision 同步；A 绘制临时线 B 可见；重连无丢失/重复；审计覆盖全部动作。

### M11 存储、历史版本与导出（P1）

- **PC/后端对应**：`sql/mysql/001+002`、`ICollabRepository.h:30-31`、`BackendServices.cpp:238-286,528-600`、`api.ts:97/107/111/165`；MySQL 实测仍 BLOCKED（无凭据，见 `docs/final_integration_acceptance_report.md:191`）。
- **输入方式**：菜单（保存/导出）、命令行（`save/export`）、鼠标（导出对话框）。
- **协同行为**：正式版本仅由服务端事务生成，历史不可变；导出只引用正式版本并记录版本号、哈希、用户与时间；待确认不导出；私有文档隔离。
- **验收标准**：三端导出文件与服务端 rN 哈希一致；MySQL 迁移与读写实测通过；仓库无 update/delete 版本接口；跨用户私有文档互不可见；三输入导出结果一致。

### M12 单机/联机/Web 三模式与配置（P0）

- **PC 对应**：`CollabFeatureSwitch.cpp:22-30`、`MainWindow.cpp:4453-4472`、`config/collab_adapter.json` 默认关闭；Web API 地址构建期固化（`web/src/config.ts:1-3`）。
- **输入方式**：启动参数/配置与命令行切换模式；菜单显示当前模式；鼠标无直接切换。
- **协同行为**：单机模式完全等同冻结基线；联机模式以服务端为权威；Web 模式强制服务端存储，浏览器缓存不得替代正式图纸。
- **验收标准**：关闭开关时 `python tests/baseline/baseline_snapshot.py verify` PASS 且无网络请求；开启后桌面可加入 Web 会话完成提交/确认；三模式同一命令几何一致；全栈容器部署实跑（现仅前端 Dockerfile/Compose，需补后端 Dockerfile 与全栈 Compose 并实跑）。

### M13 测试与验收矩阵（P0）

- **现有资产**：`tests/baseline/`、`tests/collab/`、`backend/tests/`、`web/tests` 7 个单测 + 双客户端 E2E；现有 E2E 只覆盖 AI 按钮提交与 confirm（`dual-client.e2e.mjs:94-120`）。
- **输入方式**：CI 命令行执行、QA 菜单手工、Playwright 鼠标事件。
- **协同行为**：矩阵需覆盖“三输入 × 三模式 × 多用户”，并纳入冲突、权限、弱网、重连、导出。
- **验收标准**：以下命令全绿；新增 E2E 覆盖鼠标绘制、菜单执行、命令行执行、拒绝/移交/导出、版本冲突、三客户端、弱网重试；补桌面 GUI 按钮点击与图层着色截图回归（`docs/desktop_collab_report.md:230-231`）、三端像素级对照工具（`docs/final_integration_acceptance_report.md:197`）、干净 CI 下 `npm ci`（当前 IDE safe-delete shim 超时）、`mysql_integration_test.py`（当前 BLOCKED）：

```bash
cmake --build build-backend && ctest --test-dir build-backend --output-on-failure
cd web && npm test && npm run build && npm run e2e
python tests/baseline/baseline_snapshot.py verify
```

---

## 4. 跨模块多用户验收场景

1. **三输入一致性**：同一 `line 0,0 50,0` 分别由鼠标取点、菜单工具、命令行输入产生，几何哈希一致。
2. **并发不同图元**：A/B 同时画不同图元 → 各自待确认图层 → 主客户端逐个确认 → revision 递增，双方均可见。
3. **并发同一实体**：A/B 同时修改同一条线 → 仅一个确认成功，另一个收到冲突并可重载重试，无静默覆盖。
4. **权限边界**：readonly 三输入均被拒；非主客户端确认/拒绝/移交被拒；移交后旧主客户端权限失效。
5. **操作可见性**：待确认图层显示真实几何与来源色；A 的光标、选中、临时图元 B 可见；审计完整。
6. **弱网与重试**：同一幂等键重试不重复提交；断线重连后 revision 追平，本地草稿不覆盖正式图纸。
7. **导出一致性**：三端导出同一正式版本，哈希一致；待确认内容不进入导出。

---

## 5. 实施顺序

P0 顺序（结构性依赖已调整）：

1. **M1**：后端链接 `sketchcad_core`，照搬 `hosting_abi.h` / `SketchCadHosting.cpp` 的 JSON+命令文本模式，消灭重造命令语义。
2. **M2 + M3**：抽出或复刻平台无关的交互状态机，统一鼠标/菜单/命令行三条写路径。
3. **M8 / M9 / M12 / M13**：权限主客户端、冲突版本、三模式配置、验收矩阵。
4. 随后推进 **M4–M7 / M10 / M11**（菜单、命令行、文档模型、渲染、同步可见性、存储导出）。

---

## 6. 关键代码证据索引

| 主题 | 证据 |
| --- | --- |
| 核心静态库分层 | `CMakeLists.txt:234-247`、`255-265` |
| 命令执行唯一入口 | `src/core/CommandInterpreter.cpp:165-221` |
| 两条写模型路径 | `src/ui/GraphicsView.cpp:3801-3806` |
| 交互工具接口 | `src/ui/tools/ITool.h:97-121`、`src/ui/tools/ToolManager.cpp:21-41,76-204` |
| 宿主复用范式 | `sdk/include/SketchCAD/hosting_abi.h:93-113`、`src/host/SketchCadHosting.cpp:625-668` |
| 跨端 JSON 契约 | `src/core/SketchModel.cpp:3913-3986` |
| 协同冲突校验 | `src/server/CollabServerService.cpp:48-176` |
| 权限矩阵 | `backend/src/PermissionService.h:8-56`、`docs/permission_matrix.md:18-38` |
| 协同接口契约 | `src/collab/ICollabAdapter.h:11-46`、`docs/adapter_contract.md:48-79` |
| Web 输入现状 | `web/src/ui.ts:29-111,346-401,456-506` |
| 后端几何适配器现状 | `backend/src/GeometryCommandAdapter.cpp:46-97` |
| Web 双客户端 E2E | `web/tests/e2e/dual-client.e2e.mjs:71-124` |
| 基线快照回归 | `tests/baseline/baseline_snapshot.py:1-37` |

---

## 7. 各模块 AI 编程工具提示词

以下 13 段提示词彼此独立，可单独复制使用。每段都包含两部分：**第一部分**是对该模块的代码修改指令，**第二部分**是要求 AI 编程工具把其推理/决策过程导出为 Markdown 文档的指令。导出内容应为基于代码证据的工作记录与决策依据，不应包含系统提示词或内部隐藏配置；若工具无法输出逐步思维链，则写明推理摘要与依据即可。

### 7.1 M1 核心引擎复用与服务化

```text
【任务】改造 SketchCAD 后端，使其真正复用 PC 核心引擎，而不是重写命令语义。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：backend/CMakeLists.txt 的 sketchcad_backend_core 未链接 sketchcad_core；backend/src/GeometryCommandAdapter.cpp:46-97 自行解析了 line/circle/rect/stdpart 四种命令，stdpart 只返回 (0,0)->(8,4) 示意线段；该实现与 PC 的 223 条命令语义分叉。
2. 修改 backend/CMakeLists.txt：让 sketchcad_backend_core 链接主工程的 sketchcad_core 静态库，传播其 include 目录与必要的 Qt 组件；保持 backend 对外 API 不变。
3. 替换 backend/src/CoreEngineAdapter.cpp 的 Stub 实现（或替换 GeometryCommandAdapter 的内部实现）：在服务端构造 SketchModel + CommandInterpreter，调用 CommandInterpreter::execute(line) 执行整行命令；把结果图元投影为既有 geometryJson（schemaVersion=1，字段 elements/points/radius/layerId），投影规则必须与 PC 的 Element/SketchModel 语义一致。禁止在 Web 后端新建第二套命令解释器或图元语义。
4. stdpart 必须走 PC 的 StdPartTemplate/StdPartCatalog 真实模板参数化，不得再返回示意线段。
5. 若核心在无 GUI 服务环境需要 QGuiApplication，请用 offscreen 平台初始化，不得改变桌面行为。
6. 保留 backend/src/CommandGateway.cpp 的危险命令校验与二次确认流程；POST /v1/commands/execute 的请求/响应契约保持不变。
7. 扩充 backend/tests/backend_contract_test.cpp：对 line/circle/rect/stdpart 断言返回几何坐标与 PC 核心输出逐项一致；断言命令目录包含 PC 的全部命令。
8. 运行：cmake --build build-backend && ctest --test-dir build-backend --output-on-failure，记录实际命令、退出码与失败输出。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M1_core_engine_reuse.md（目录不存在则创建）生成 Markdown 文档，记录：①你如何核对后端未链接 core 的事实；②为何选择链接 sketchcad_core 并照搬 sdk/include/SketchCAD/hosting_abi.h:93-113 与 src/host/SketchCadHosting.cpp:625-668 的“JSON 字节+命令文本”范式；③几何投影方案的取舍与被否决方案；④实际修改文件清单；⑤构建/测试命令、退出码与关键输出；⑥未解决问题与恢复条件。只输出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.2 M2 命令执行总线与参数契约

```text
【任务】统一 SketchCAD 的三条输入路径到同一命令/工具执行总线，并补齐 Web 端危险命令确认。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：PC 的一次性命令经 src/core/CommandInterpreter.cpp:165-221；交互绘制经 src/ui/GraphicsView.cpp:3801-3806 直接 addElement，形成两条写路径。Web 端 web/src/ui.ts:346-357 的 runCommand 只发 POST /v1/commands/execute，菜单按钮与画布点击没有统一入口。
2. 在 Web 前端建立统一命令入口（例如 web/src/commands.ts）：所有菜单点击、画布工具提交、命令行输入均调用同一个 runToken(token, context) 函数；该函数负责权限前置判断、危险命令确认协商、调用 ApiClient.executeCommand，并把结果写入 AppStore。
3. 当后端返回 code === 'CONFIRMATION_REQUIRED' 时，必须在 Web UI 提供可点击的确认控件，以 confirmed=true 重新提交；不允许只写 statusMessage 后结束。
4. 参数契约：命令字符串、点坐标、选项关键字必须与 PC 的 CommandInterpreter/AliasTable/CommandArgParser/CommandPrompt 语义一致；禁止在前端重新解析坐标语法。
5. 为统一入口补充单测：验证菜单、鼠标工具、命令行三条路径调用同一函数且产出相同 payload；验证危险命令未确认不执行、确认后执行；验证 readonly 被服务端拒绝（业务码 3）。
6. 运行 cd web && npm test && npm run build，记录命令、退出码与结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M2_command_bus.md 生成 Markdown 文档，记录：①三条输入路径在 PC 与 Web 的现状对比；②统一入口的 API 设计与为何这样设计；③危险命令确认链路的缺失点与修复方式；④修改文件清单；⑤测试命令与结果；⑥遗留问题。仅导出可公开的工作记录与基于代码证据的推理摘要，不含系统提示词或隐藏配置。
```

### 7.3 M3 鼠标绘制交互与预览

```text
【任务】为 Web 版实现与 PC 一致的鼠标绘制交互，并抽出平台无关的交互状态机。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：Web 画布事件仅在 web/src/ui.ts:474-506 实现选择/平移/缩放；PC 的交互绘制由 src/ui/tools/ITool.h:97-121、src/ui/tools/ToolManager.cpp:21-41,76-204 与 src/ui/GraphicsView.cpp 的状态机完成，最终在 GraphicsView.cpp:3801-3806 直接 addElement，绕过 CommandInterpreter。
2. 先把 PC 的交互状态机抽象为平台无关层：定义与 ITool 等价的纯数据状态（activeTool、pendingPts、previewElements、snapMode、ortho、polar、selectedIds），提供 onPress/onMove/onRelease/onOption/onPoint/onCancel 接口；桌面端保持原有行为不变，Web 端可消费同一状态定义。
3. 在 web/src/ui.ts 与 web/src/webgl.ts 中实现鼠标绘制：点击取点、橡皮筋预览、右键/Esc 取消、Enter/双击结束；支持 line/circle/arc/rect 的最小闭环，预览与提交使用同一几何生成器。
4. 对齐 PC 的正交(F8)、栅格吸附(F9)、对象捕捉、极轴追踪与夹点编辑；捕捉容差按 8px/缩放换算。
5. 在协同会话中，本地绘制提交为待确认变更；增加远端光标、远端选中与"正在绘制的临时图元"的显示数据结构与渲染入口（若后端暂无通道，先定义前端状态与 API 契约，并在文档中标注依赖）。
6. 增加 Playwright E2E：用鼠标完成一条直线的取点→预览→提交，断言 WebGL 顶点与 PC 同命令一致；增加三客户端同时绘制不同图元互不覆盖的场景。
7. 运行 cd web && npm test && npm run build && npm run e2e，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M3_mouse_interaction.md 生成 Markdown 文档，记录：①PC 两条写路径的证据与分叉风险；②平台无关状态机的接口设计与为何不直接复用 Qt 类；③鼠标事件到几何提交的完整链路；④协同可见性方案与依赖的后端契约；⑤修改文件清单；⑥测试命令与结果；⑦未实现项。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.4 M4 菜单、工具栏与命令面板

```text
【任务】为 Web 版构建与 PC 一致的菜单/工具栏/命令面板，且复用 PC 的单一数据源。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：PC 菜单由 src/core/FeatureMenu.h（featureCatalog 单一数据源 + evaluateFeature 准入）、src/core/CuiManager.h（CUI 工作空间）、src/ui/MainWindow.cpp:1381-2272 与 src/ui/CommandPalette.cpp 构成；Web 的 web/src/ui.ts:29-111 只有静态 panel 和散装 button。
2. 在 Web 前端新增菜单/工具栏组件，菜单树从 PC 的 FeatureMenu 目录与 config/command_catalog.json 生成，禁止在 Web 手工维护第二份菜单清单。
3. 菜单项可用性与禁用原因必须同时使用 PC 的准入条件与会话权限（web/src/permissions.ts 的 canUse）；禁用时显示与 PC 一致的 tooltip/statusTip。
4. 每个菜单动作调用 M2 的统一命令入口（若尚未实现，则在本模块内建立可替换的 executeToken 适配函数），与命令行/鼠标工具共享工具状态。
5. 实现命令面板：按命令名/别名/中文名模糊匹配，支持键盘上下选择与回车执行，语义与 PC CommandPalette 一致。
6. 补充快捷键与右键上下文菜单；快捷键映射与 PC 保持一致。
7. 增加 Vitest 测试：验证菜单树条目数量与 PC 目录一致、禁用原因正确、菜单动作调用统一入口；E2E 验证菜单执行与命令行执行结果一致。
8. 运行 cd web && npm test && npm run build，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M4_menu_toolbar.md 生成 Markdown 文档，记录：①PC 菜单单一数据源的证据；②Web 菜单组件的数据流与准入判定顺序；③为何由目录生成而非硬编码；④修改文件清单；⑤测试命令与结果；⑥与 PC 的差异与遗留项。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.5 M5 命令行与 AI 文本入口

```text
【任务】让 Web 命令行与 AI 文本入口达到 PC 版 CommandLine 的交互与语义。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：PC 的 src/ui/CommandLine.cpp:31-179 支持 QCompleter、Tab 补全、↑↓ 历史、空输入重复上一条、绘制期选项关键字与点注入；Web 的 web/src/ui.ts:59-60,459-461 只有点击按钮执行，无键盘交互。
2. 在 Web 命令输入框实现：Enter 提交；Tab 补全（调用后端命令目录）；↑↓ 切换历史；空输入重复上一条；绘制工具激活时优先匹配选项关键字，其次解析坐标并注入交互状态机。
3. 坐标语法必须与 PC 一致：绝对 x,y、相对 @dx,dy、极坐标 d<a，统一由核心解析，不在前端重写。
4. AI 面板保持三种返回形态（function calling / 结构化 JSON / 裸命令行）都 routed 到同一命令入口；危险命令按后端 CONFIRMATION_REQUIRED 流程二次确认。
5. 把命令历史持久化到会话存储（对齐 PC AppSettings 的 recentCommands，上限 50 条）。
6. 增加 Vitest 测试覆盖补全、历史、重复、选项注入、三类坐标；E2E 验证命令行绘制结果与鼠标绘制一致。
7. 运行 cd web && npm test && npm run build，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M5_command_line_ai.md 生成 Markdown 文档，记录：①PC 命令行能力清单与 Web 差距；②键盘事件与状态机的交互设计；③坐标解析为何放在核心；④AI 三形态如何汇聚；⑤修改文件清单；⑥测试命令与结果；⑦遗留问题。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.6 M6 文档模型、图层与序列化

```text
【任务】统一 Web 与 PC 的文档模型、图层语义、序列化契约和撤销栈行为。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：PC 的 src/core/SketchModel.cpp:3913-3986 以 formatVersion=1 序列化 elements/layers/blocks/textStyles/dimStyles/layouts/units/limits/constraints/params/properties/sheet/bom；src/core/UndoDelta.h:37-90 提供元素级差量化；Web 的 web/src/state.ts:1-16 只有简化 GeometryData。
2. 扩展 Web 状态模型，使其完整覆盖 PC 的顶层键与 Element 字段；所有端改动必须兼容 formatVersion=1 版本守卫，禁止静默丢弃未知字段。
3. 把撤销/重做绑定到差量化模型：一次鼠标绘制、一次菜单命令、一次命令行执行在 undo/redo 上行为一致；确认进入正式版本后不允许单方撤销。
4. 图层语义与协同对齐：每个用户/客户端独立待确认图层，图层对象包含 authorUserId/authorClientId/displayName/color/lineStyle；正式图纸与待确认变更分离存储与渲染。
5. 导入导出：DXF/STEP/DWG/JSON 的读写的语义复用 PC 的 CadFormats，不在 Web 重写格式解析；若功能裁剪必须显式列出边界。
6. 增加测试：同一图纸 PC 与 Web 序列化后图元类型/尺寸/坐标/图层归属一致；A/B 图层互不混写；undo/redo 三输入一致。
7. 运行 cd web && npm test && npm run build，以及后端 ctest，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M6_document_model.md 生成 Markdown 文档，记录：①PC 序列化契约证据；②Web 状态模型的扩展方案；③差量化撤销为何复用 UndoDelta 思路；④图层与协同的边界；⑤修改文件清单；⑥测试命令与结果；⑦未覆盖的格式与遗留项。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.7 M7 WebGL 渲染与视图

```text
【任务】让 WebGL 渲染器消费统一几何并覆盖 PC 的全部图元类型与协同图层标识。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：web/src/webgl.ts:176-211 只渲染 line/rect/circle；:206-209 把待确认图层画成占位斜线；:235-243 只有一个 uniform 颜色，没有 per-user 配色。PC 有 12 类图元，绘制端在 src/ui/GraphicsView.h:76 的 ElementItem::buildPath。
2. 扩展 WebGL 渲染管线：支持线、圆、圆弧、矩形、多边形、样条、椭圆、折线、文本、尺寸标注、剖面区域、块引用等 12 类图元；几何一律来自服务端/核心生成的统一数据，不在前端推导标准件参数或尺寸缩放。
3. 待确认图层必须渲染其真实 payloadJson 几何，并按 authorClientId 使用稳定配色与线型（虚线）；hover/选中高亮只作用于对应图层。
4. 增加远端光标、远端选中与正在绘制临时图元的渲染入口和状态字段。
5. 视图操作：平移、缩放、框选、适配窗口、拾取（点到真实几何距离）与 PC 语义一致；允许像素级差异，不得改变图元语义、尺寸与图层归属。
6. 增加 Vitest：覆盖 12 类图元顶点生成、待确认图层真实几何与配色；E2E 验证三客户端看到同一正式版本画面。
7. 运行 cd web && npm test && npm run build，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M7_webgl_rendering.md 生成 Markdown 文档，记录：①PC 与 WebGL 渲染资产的对应关系；②图元覆盖方案与顶点生成策略；③待确认图层从占位斜线改为真实几何的原因；④协同可见性渲染入口；⑤修改文件清单；⑥测试命令与结果；⑦像素级差异边界。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.8 M8 协同会话、权限与主客户端

```text
【任务】完善三端共用的协同会话权限、主客户端仲裁与审计一致性。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：backend/src/PermissionService.h:8-56 定义 readonly/editor/main_client/admin 矩阵；src/server/CollabServerService.cpp:41-46 以 clientId+userId 双匹配判定主客户端；web/src/permissions.ts 镜像矩阵，但 web/src/ui.ts:229,236-237 只取 role，未使用服务端返回的 canConfirm/canReject/canTransfer/canSave/canExport 字段；docs/permission_matrix.md:14 声称 admin 可覆盖确认并留 "admin override" 审计，但源码未产生该标记。
2. Web 前端改为消费 sessionRole 的全部布尔字段，与本地矩阵取交集做按钮 gating；服务端仍为唯一权威，前端禁用不得替代服务端校验。
3. 修复 admin 覆盖路径：非主客户端 admin 通过全局权限后，确认/拒绝/移交仍被 CollabServerService 的 isMainClient 二次拒绝时，应在服务端显式支持覆盖并在审计 detail 写入 "admin override"，不得伪造主客户端身份。
4. 主客户端唯一性与移交：移交后旧主客户端立即失去确认/拒绝/移交权限；移交产生新旧双方审计记录。
5. 复用 src/collab/ICollabAdapter.h（纯 C++17、无 Qt）作为桌面/后端/移动端的协同契约；统一 docs/adapter_contract.md:11 "主工程不链接适配层" 与当前 CMake 已编入 core 的描述。
6. 增加测试：三端加入同一会话得到同一 effectiveRole；readonly 三输入均被拒；非主客户端确认/拒绝/移交被拒；移交后旧主客户端失效；admin 覆盖审计正确。
7. 运行 cmake --build build-backend && ctest --test-dir build-backend --output-on-failure，以及 cd web && npm test && npm run e2e，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M8_permissions.md 生成 Markdown 文档，记录：①权限矩阵代码证据与文档不一致点；②前端布尔字段与本地矩阵的合并策略；③admin 覆盖的修复方案与审计语义；④主客户端移交的失效边界；⑤修改文件清单；⑥测试命令与结果；⑦遗留问题。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.9 M9 并发冲突、版本与合并

```text
【任务】实现可验证的乐观并发冲突处理、真实事务与用户可恢复的冲突流程。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：src/server/CollabServerService.cpp:48-176 用 expectedRevision 校验提交与确认；InMemoryCollabRepository.cpp:121-132 用幂等键去重；现状是"先确认者胜、后者确认时 Conflict"，无 OT/CRDT/实体锁；InMemoryCollabRepository.cpp:18-42 的 rollback 只改 bool，不撤销已写入数据。
2. 提交/确认/拒绝统一要求 changeId、idempotencyKey、expectedRevision、contentHash 四字段齐全；缺失返回 InvalidArgument，版本不符返回 Conflict(4)。
3. 修复仓库事务：内存仓库的 rollback 必须真实撤销本次事务内写入；为并发请求加互斥保护；正式版本写入与 pending 状态更新在同一事务内完成。
4. Web 前端在收到 Conflict 时必须展示可恢复流程：提示冲突、重新拉取正式版本、基于新 revision 重新提交或由用户选择放弃；禁止静默覆盖或只写 statusMessage。
5. 同一实体并发编辑需提供显式冲突提示或实体级锁/租约；至少保证两个客户端不能无提示地覆盖彼此的同一图元修改。
6. 增加测试：A/B 同改一条线仅一个被确认，另一个可 rebase；重复幂等键不产生第二条；拒绝留审计不改版本；并发压测无重复版本；三端 revision 一致。
7. 运行 ctest --test-dir build-backend --output-on-failure 与 cd web && npm test && npm run e2e，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M9_conflict.md 生成 Markdown 文档，记录：①现有并发控制证据与缺口；②为何选择乐观并发+主客户端仲裁而非直接引入 CRDT；③真实事务与伪回滚的修复方式；④冲突恢复 UI 的状态机；⑤修改文件清单；⑥测试命令与结果；⑦未解决的实体级并发边界。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.10 M10 状态同步与操作可见性

```text
【任务】把协同同步从轮询升级为可验证的实时同步，并补齐操作可见性。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：web/src/config.ts:6 与 ui.ts:509 使用 1200ms 轮询；backend/src/HttpServer.cpp:254 返回 Connection: close，无 WebSocket/SSE；全仓无 presence/cursor/正在绘制临时图元的实现；审计定义在 src/collab/CollabTypes.h:81-89。
2. 在后端增加事件推送通道（SSE 或 WebSocket，任选其一并说明选择理由），广播：待确认提交、确认、拒绝、主客户端移交、正式版本变更、导出；HTTP API 契约保持兼容，轮询可作为降级路径保留。
3. 定义 presence 数据契约：在线成员、userId/clientId/displayName、远端光标世界坐标、当前选中 ids、正在绘制的临时图元；Web 前端订阅并渲染。
4. 断线重连：按本地 revision 与服务端版本比对追平；不得用本地草稿覆盖正式图纸；冲突交由 M9 流程处理。
5. 审计查询保持可按 action/actorUserId/targetId 过滤；所有写操作必须产生审计记录。
6. 增加 E2E：A 提交后 B 在约定阈值内看到图层；A 确认后三端 revision 同步；A 绘制临时线 B 可见；断线重连无丢失/重复。
7. 运行 cmake --build build-backend && ctest --test-dir build-backend --output-on-failure 与 cd web && npm test && npm run e2e，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M10_sync_presence.md 生成 Markdown 文档，记录：①轮询与推送的取舍依据；②事件通道协议与兼容性设计；③presence 数据契约；④重连追平算法；⑤修改文件清单；⑥测试命令与结果；⑦遗留问题。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.11 M11 存储、历史版本与导出

```text
【任务】落地服务端 MySQL 持久化、不可变历史版本与严格来自正式版本的导出。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：当前只有 src/server/InMemoryCollabRepository.{h,cpp}；sql/mysql/001_init_collab_schema.sql 与 002_enhance_history_audit.sql 已存在但真实迁移测试 tests/server/mysql_integration_test.py 因无凭据 BLOCKED（docs/final_integration_acceptance_report.md:191）；src/server/ICollabRepository.h:30-31 不提供 update/delete 版本接口。
2. 实现 MySQL 仓库实现，保持与 ICollabRepository 完全一致的语义；正式版本、待确认变更、图层信息、用户信息、主客户端信息、审计与导出记录均持久化；服务启动时可通过配置选择内存或 MySQL 仓库。
3. 历史版本不可变：数据库触发器与仓库层双重保证；重复 (drawing_id, revision) 返回失败；版本号只能前进。
4. 导出：只引用服务端正式版本的 revision/contentHash；导出记录包含用户、时间、版本号与来源；待确认图层不得进入正式导出。
5. Web 的 api.ts:165-173 目前 format:0 硬编码，需提供格式选择并与 PC CadFormats 语义一致。
6. 若环境无数据库凭据，必须把 mysql_integration_test.py 标记为 BLOCKED 并写明恢复条件，不得写为 PASS。
7. 运行 ctest --test-dir build-backend --output-on-failure，以及有凭据时运行 python tests/server/mysql_integration_test.py，记录实际结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M11_storage_export.md 生成 Markdown 文档，记录：①内存仓库与 MySQL 迁移的现状证据；②仓库实现方案与事务边界；③历史不可变的双重保证；④导出来源与审计字段设计；⑤修改文件清单；⑥测试命令、退出码与 BLOCKED 项；⑦未解决问题。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.12 M12 单机/联机/Web 三模式与配置

```text
【任务】确保单机、联机协同、Web 三种模式行为一致且基线不被破坏。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：src/collab/CollabFeatureSwitch.cpp:22-30 默认读取 config/collab_adapter.json（enabled=false）；src/ui/MainWindow.cpp:4453-4472 仅在开关打开时创建 CollabPanel；web/src/config.ts:1-3 的 API 地址构建期固化。
2. 保持单机模式与冻结基线完全一致：开关关闭时不创建协同适配器、不发起网络请求；用 tests/baseline/baseline_snapshot.py verify 验证。
3. 联机模式：桌面端通过 HttpCollabAdapter 加入 Web 会话，提交/确认/拒绝/导出与 Web 端一致；以服务端正式图纸为权威。
4. Web 模式：图纸强制服务端存储；浏览器缓存仅作离线草稿，不得绕过主客户端确认。
5. 运行时配置：把 Web API 地址改为可运行时注入（如 global config 或启动参数），避免重新构建才能切换后端。
6. 容器化：现有 web/Dockerfile 与 web/docker-compose.yml 只托管前端静态资源；补齐后端 Dockerfile 与全栈 Compose，并实际执行构建与部署验证；若环境不允许，明确标注 SKIPPED 与恢复条件。
7. 运行 python tests/baseline/baseline_snapshot.py verify、cmake --build build-backend && ctest --test-dir build-backend --output-on-failure、cd web && npm test && npm run build，记录结果。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M12_modes_deployment.md 生成 Markdown 文档，记录：①三模式边界与开关证据；②单机基线保护方式；③联机/Web 的权威来源；④运行时配置改造方案；⑤容器化现状与补齐方案；⑥修改文件清单；⑦测试命令、退出码与 SKIPPED/BLOCKED 项。仅导出可公开的工作记录与基于代码证据的推理摘要。
```

### 7.13 M13 测试与验收矩阵

```text
【任务】建立覆盖三输入、三模式、多用户协同的测试矩阵并补齐现有覆盖缺口。
项目根目录：d:/01-CAD/02-avticationCAD/sketch-cad-cpp

【第一部分：代码修改指令】
1. 事实：web/tests/e2e/dual-client.e2e.mjs:94-120 只覆盖 AI 按钮提交与主客户端确认；docs/desktop_collab_report.md:230-232 指出桌面 GUI 截图回归、网络错误文案本地化、Web reject/transfer E2E 缺失；docs/final_integration_acceptance_report.md:197 指出三端像素对照缺失；tests/server/mysql_integration_test.py 当前 BLOCKED。
2. 扩充 web/tests：覆盖鼠标绘制、菜单执行、命令行执行三条输入路径；覆盖 reject、transfer、save、export、历史与审计面板；覆盖 Conflict、弱网重试、三客户端。
3. 扩充后端 CTest 与 Python 契约测试：覆盖危险命令确认、权限矩阵、幂等去重、版本冲突、主客户端移交、导出来源。
4. 扩充桌面协同测试：按钮点击与图层着色的截图回归；网络错误提示本地化断言。
5. 建立三端像素/几何对照流程：同一服务端正式图纸在 Qt、WebGL、Android OpenGL ES 中图元类型、尺寸、坐标、图层归属一致；像素差异只允许在约定阈值内。
6. 新增统一的验收报告生成器或脚本，输出每个验收点的 PASS/FAIL/SKIPPED/BLOCKED 与证据（文件路径、命令、测试名）；不得把未执行项写为 PASS。
7. 运行：cmake --build build-backend && ctest --test-dir build-backend --output-on-failure；cd web && npm test && npm run build && npm run e2e；python tests/baseline/baseline_snapshot.py verify。逐项记录命令、退出码与输出摘要。

【第二部分：推理过程导出指令】
请在 docs/ai_worklog/M13_test_matrix.md 生成 Markdown 文档，记录：①现有测试覆盖清单与缺口证据；②三输入×三模式×多用户矩阵的维度设计；③新增用例清单与断言依据；④验收状态判定规则；⑤修改文件清单；⑥所有验证命令、退出码与关键输出；⑦仍为 SKIPPED/BLOCKED 的项及恢复条件。仅导出可公开的工作记录与基于代码证据的推理摘要。
```
