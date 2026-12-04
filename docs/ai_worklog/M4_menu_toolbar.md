# M4 Web 菜单/工具栏/命令面板与 PC 单一数据源 — 工作记录

> 日期：2026-12-01
> 范围：Web 端从 PC 单一数据源生成菜单/命令面板，复刻 PC 的准入条件与会话权限门控、模糊匹配与键盘导航，动作统一走 M2 命令总线。
> 说明：本文只记录可公开内容与基于代码证据的推理摘要，不含系统提示词或隐藏配置。

## 1. PC 单一数据源的证据

菜单与命令在 PC 端共三处事实源，Web 端不得再维护第二份清单：

| 事实源 | 位置 | 内容 |
| --- | --- | --- |
| 命令目录 | `config/command_catalog.json` | 223 条命令，`name/zhName/category/summary/shortcut` |
| 功能菜单 | `src/core/FeatureMenu.cpp:12` `featureCatalog()` | 32 个功能入口，`FeatureId/group/title/tip` |
| 模糊匹配/过滤 | `src/core/CommandCatalog.cpp:192` `fuzzyScore`、`:220` `filter` | 面板排序语义 |

- `CommandPaletteModel::fuzzyScore`（`CommandCatalog.cpp:192-218`）三通道评分：`name` 基权 100、`title`（中文名）90、`alias` 80；完全相等 `base*2`、前缀 `round(base*1.2)`、包含 `base`、子序列间隔 `cost<=8` 时 `base-cost*5`。
- `CommandPaletteModel::filter`（`CommandCatalog.cpp:220-251`）：空查询返回原序并做“最近使用置顶”；非空查询按得分降序、同分按注册序 `stable_sort`。
- 功能准入 `evaluateFeature`（`FeatureMenu.cpp:122`）逐项判定“需选中直线/圆/矩形/闭合轮廓”等条件，禁用时给出与 `tip` 配套的 `reason` 文案。
- 快捷键/键盘：`src/ui/CommandPalette.cpp:71` 面板文案 `Enter 执行 · Ctrl+Shift+P 再次呼出 · 最近使用自动置顶`；面板 ↑↓/Enter/Esc 导航与 `recent` 置顶见 `:113/:129/:143`。

## 2. Web 端菜单数据流与准入顺序

数据流（单向、可重复执行）：

```
config/command_catalog.json  ─┐
                              ├─ web/scripts/sync-catalog.mjs ─► web/src/data/commandCatalog.json
src/core/FeatureMenu.cpp      ─┘                                  web/src/data/featureMenu.json
                                            │
                                            ▼
                          web/src/menu.ts（evaluateFeature / fuzzyScore / filterCommands / 分组）
                                            │
                                            ▼
                          web/src/ui.ts（menubar + 命令面板渲染与交互）
                                            │
                                            ▼
                          M2 命令总线 bus.runToken(name, { source })
```

- 同步脚本 `web/scripts/sync-catalog.mjs`：正则抽取 `FeatureMenu.cpp` 的 `{ FeatureId::X, "group", "title", "tip" }` 目录行；把 `command_catalog.json` 的 `parameters` 展平为 `name/zhName/category/summary/shortcut`。产物带换行、便于 diff 审查。
- `web/src/menu.ts` 仅消费生成产物，不内联任何菜单/命令名：`commandEntries`/`featureEntries` 直接来自 JSON。
- **功能菜单准入顺序**（`ui.ts:242-258`）：`evaluateFeature(model, id)`（PC 条件）∧ `canUse(permissionContext(), 'execute')`（会话权限，M8）二者皆真才启用；禁用 tooltip = `tip` + `— reason`（与 PC 文案一致）。
- **命令菜单**（`ui.ts:268-286`）：按 `category` 分组，禁用只看 `canUse(...,'execute')`，点击统一 `bus.runToken(name, { source: 'menu' })`。
- **命令面板**（`ui.ts:290-325,681-705`）：`filterCommands` 前 50 条；↑↓ 循环选中、Enter 执行（`{ source: 'command-line' }`）、Esc 关闭；`Ctrl+Shift+P` 呼出，与 PC 一致。
- 菜单模型投影：`currentMenuModel()`（`ui.ts:235-238`）取 `geometry.elements` + `machine.state.selectedIds`，`bomCount` 未提供时按默认 0 处理，使 `BomTable` 的禁用原因与 PC 一致。

## 3. 为什么由目录生成，而不是在 Web 手写第二份清单

- 单一数据源是 M4 的硬约束：菜单结构、准入规则、模糊匹配三处语义必须与 PC 一致，手写必然漂移。
- 命令与功能目录会随产品演进（新增图元、新功能、新别名），同步脚本保证 Web 端一次 `node web/scripts/sync-catalog.mjs` 即与 PC 对齐，且可通过测试锁定条数（32 功能 / 223 命令）防止静默断链。
- 复刻 PC 的纯函数语义（`evaluateFeature`/`fuzzyScore`/`filter`）而非导入 Qt 代码：`FeatureMenu.cpp`/`CommandCatalog.cpp` 依赖 `QString`/`QVector`/`SketchModel`，无法在浏览器运行；Web 端以同构纯函数镜像其判定，桌面端行为不变。
- 准入与执行分离：菜单只做“能不能点”，真正的几何/权限执行仍走 M2 命令总线，避免第二套写路径（与 M3 收敛画布提交的同一原则）。

## 4. 修改文件清单

- `web/scripts/sync-catalog.mjs`（新增）：单一数据源同步脚本（命令 223 + 功能 32）。
- `web/src/data/commandCatalog.json`、`web/src/data/featureMenu.json`（新增，生成产物）：来自 PC 数据源。
- `web/src/menu.ts`（新增）：`evaluateFeature`、`fuzzyScore`、`filterCommands`、`commandsByCategory`、`featuresByGroup`、类型定义。
- `web/src/ui.ts`：`#menubar`/`#command-palette` 容器与渲染、`Ctrl+Shift+P`、面板键盘导航、菜单点击经 `bus.runToken` 分派、`currentMenuModel` 投影。
- `web/src/styles.css`：menubar/palette 样式。
- `web/tests/menu.test.ts`（新增）：目录条数锁定、`evaluateFeature` 准入、`fuzzyScore`/`filterCommands` 评分。
- `web/tests/menu_ui.test.ts`（新增）：32+223 渲染、禁用原因、命令点击经 `runToken→api.executeCommand`。
- `web/tests/e2e/dual-client.e2e.mjs`：新增 `runCommandVia` 助手与“菜单执行 = 命令行执行”E2E 断言。
- `docs/ai_worklog/M4_menu_toolbar.md`：本记录。
- 桌面端业务代码未改动。

## 5. 测试命令与结果

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `node web/scripts/sync-catalog.mjs` | 0 | `[sync] commands=223 features=32` |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build` 通过 |
| `cd web && npm test` | 1（环境问题） | 11 文件 / 58 项测试全 PASS；退出码 1 来自 Vitest 写临时文件 `EPERM ... resolveConfig.RxKrDli4.js`，与仓库既有 IDE safe-delete 记录一致，非断言失败 |
| `cd web && npm run e2e` | 0 | 24 项全 PASS，`failures=0`（含 M4 菜单/命令行一致性） |

E2E 运行前置：后端依赖 Qt6 动态库，需把 `C:/Qt/6.10.1/mingw_64/bin` 加入 `PATH`（`PATH="/c/Qt/6.10.1/mingw_64/bin:$PATH" npm run e2e`），否则后端报 `Qt6Network.dll: cannot open shared object file`。

关键断言（`menu.test.ts` / `menu_ui.test.ts`）：

- `featureEntries` 长度 32、`commandEntries` 长度 223，首尾 `CenterLine`/`BatchSign`，锁定与 PC 目录一致。
- `evaluateFeature`：`Gear`/`FastenerBolt`/`VariableTable` 无条件可用；`CircleMark` 需选中圆且禁用原因含「圆」；`CornerCenterLine` 需两条直线；`SectionProps` 需恰一个闭合轮廓；`SplitDrawing` 需图纸非空。
- `fuzzyScore`：精确 200、前缀 120、包含 100、中文名通道 180；`filterCommands` 按得分降序。
- `menu_ui`：渲染 32 个 `[data-feature]` 与 223 个 `.command-item`；禁用项 title 含原因；命令点击后 `api.executeCommand('line')` 被调用。
- E2E（`dual-client.e2e.mjs`）：`runCommandVia` 分别经菜单点击与命令面板 `select_all` 执行同一 token，断言两条路径 `statusMessage` 完全一致（`executed select_all`），即菜单与命令行走同一 `bus.runToken`、结果一致。

## 6. 差异与遗留项

- **功能命令未接入**：功能菜单项（`FeatureMenu` 32 项）目前点击只提示“Web 端未接入该功能命令”，未映射到具体命令 token。PC 端这些 `FeatureId` 与命令的映射在本模块范围之外（对应 P1/P2/P9 各功能模块），需在各自功能落地时接入；`ui.ts:260-262` 为占位。
- **命令级快捷键未接入**：`command_catalog.json` 的 `shortcut` 已同步但 Web 仅实现 `Ctrl+Shift+P`（命令面板），未做各命令的独立快捷键注册与冲突自检（PC 有 `CommandCatalog.cpp:253` 起的快捷键冲突自检）。
- **无右键上下文菜单**：PC 选择/画布右键菜单未在 Web 实现；当前画布 `contextmenu` 仅用于取消绘制（M3）。
- **无最近使用置顶**：PC 面板 `recent_` 置顶（`CommandCatalog.cpp:227-238`）未在 Web 复刻。
- **alias 通道缺失**：PC `fuzzyScore` 有 `alias`（基权 80）通道，但 `command_catalog.json` 未提供别名数据，Web 端仅 `name`/`zhName` 两通道；待目录补充别名后同步脚本与 `fuzzyScore` 需一并扩展。
- **E2E 一致性断言仅覆盖单一零参命令**：已用 `select_all` 验证“菜单与命令行执行结果一致”；其余命令（尤其带参命令）的一致性由构造保证（同一 `bus.runToken`）并在 `menu_ui` 单测中验证分派，未逐条做端到端对比。

## 7. 第二轮补齐（2026-12-03）：全量快捷键、右键上下文菜单、alias/recent 通道

> 范围：落实第 6 节遗留项中的「命令级快捷键」「右键上下文菜单」「最近使用置顶」「alias 通道」四项，并修复 E2E 环境的后端启动问题。
> 说明：第一轮记录中的 223 命令为当时快照；PC 目录其后新增至 **224** 条，本轮同步产物与测试锁定值均为 224（`[sync] commands=224 features=32 aliases=66`）。

### 7.1 数据源扩展（保持单一数据源原则）

- `web/scripts/sync-catalog.mjs`：新增解析 `src/core/AliasTable.cpp` `defaultAliases()` 的静态映射（`d["alias"] = "command"` 行），把 66 个别名按目标命令聚合进 `commandCatalog.json` 的 `aliases` 字段（43 条命令带别名）。Web 端依旧没有第二份别名清单。
- `web/src/menu.ts`：
  - `fuzzyScore` 增加 **alias 通道**（基分 80，低于 name 100 / title 90），与 PC `CommandPaletteModel::fuzzyScore` 三通道评分完全一致；
  - `filterCommands` 增加 `recent` 参数：空查询时最近使用置顶、其余保持原序（PC `filter` 的置顶语义）；`pushRecent` 复刻 PC 去重置顶 + `maxKeep=10`；
  - 新增 `parseShortcut` / `shortcutBindings` / `matchesShortcut`：从 catalog `shortcut` 字段**动态生成**快捷键映射表（QKeySequence 形式解析；`绘图>标准件` 这类菜单路径伪快捷键返回 null），修饰键精确匹配（PC `QShortcut` 语义）；
  - 新增 `contextMenuItems(selectedCount, gridOn)` 纯函数：右键菜单**两上下文**结构与 PC `GraphicsView::showContextMenu` 逐项一致（选中：特性 | 复制 / 删除 | 反选 / 全部不选；空白：全选 / 粘贴 | 缩放范围 / 显示(隐藏)栅格），每项标注 `command`（透传 M2 总线的 token）与 `local`（Web 本地状态动作）。

### 7.2 UI 接线（`web/src/ui.ts`）

- **全局快捷键**：`keydown` 映射表 = `shortcutBindings()`（catalog 单一数据源）+ PC `MainWindow.cpp` 硬编码补充键（每条注明来源行号：Ctrl+Shift+K 全部不选 :2103、Ctrl+Shift+I 反选 :2126、Delete 删除选中（PC DeleteKeyFilter）、Ctrl+S 保存 :1429、Ctrl+0 适配 :2222、F7 栅格 :2226、F10 极轴（catalog polar=F10））。所有命令动作统一经 `runToken` / `runMenuCommand`（M2 总线），`source: 'menu'`。
  - 交互层已有本地点的命令（ortho=F8 / grid=F9 / polar=F10）保持本地交互语义、不作为 token 发后端，避免双轨状态；
  - select 态 `Esc` = `select_none`（PC catalog `select_none=Esc`）并同步本地选择集；优先级：收起下拉 → 收起右键菜单 → 收起面板 → 清除选区 → 绘制态取消；
  - 输入框聚焦时不抢键（命令行输入框保留 Tab 补全 / 历史语义）；
  - `Delete` 按 PC `DeleteCommand` 契约（每次显式一个 id）逐 id 发 `delete <id>` token；
  - 选择族命令（`select_all`/`select_none`/`invert`）后端执行成功后同步本地 `machine.state.selectedIds` 与渲染器高亮，使效果在 Web 画布立即可见。
- **右键上下文菜单**：画布 `contextmenu` 事件，仅 select 态 + 右键单击（未拖拽平移）时弹出 DOM 菜单（`#context-menu`，fixed 定位 + 视口边界钳制 + 点击外部/Esc 收起）；命令类动作受 `canUse(ctx,'execute')` 门控（只读角色禁用，纯查看类操作保持可用）。
  - **顺带对齐的 PC 语义**：绘制态右键 = 退出绘制工具、回选择状态（`GraphicsView.cpp:3558`）——原 Web 仅清 pending 点、停留在原工具，属既有缺口，本轮一并修复。
- **命令面板**：空查询显示最近使用置顶（sessionStorage `sketchcad.palette.recent`，与 PC AppSettings 持久化语义一致、容量 10）；行格式 `title [name] {shortcut}`（PC 面板行格式）；执行成功才记 recent 并关面板，失败保持打开可重试（PC `executeCurrent` 语义）；菜单命令项 tooltip 追加 `{shortcut}`。
- `web/src/styles.css`：`.context-menu` 样式（与命令面板同视觉语言，高 z-index 浮层）。

### 7.3 测试与验证（2026-12-03 实测）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `node web/scripts/sync-catalog.mjs` | 0 | `[sync] commands=224 features=32 aliases=66` |
| `cd web && npm test` | 0 | 16 文件 / **131 项测试全 PASS**（含新增 21 项） |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build` 通过（JS 100.61 kB / CSS 5.67 kB） |
| E2E（`node tests/e2e/dual-client.e2e.mjs`） | 0 | **failures=0**（含新增右键菜单一致性用例） |

新增测试：

- `web/tests/shortcuts.test.ts`（14 项）：`parseShortcut` 解析（含 `绘图>标准件` 拒绝）、映射表锁定自 catalog（undo=Ctrl+Z、select_all=Ctrl+A、copyclip=Ctrl+C、regen=F5、help=F1 等）、修饰键精确匹配；DOM 派发 Ctrl+Z → `api.executeCommand('undo')`、Ctrl+A → `select_all`、Ctrl+Shift+K 清选区、Delete 逐 id 发 `delete <id>`、输入框聚焦不抢键、F8 保持本地语义不发后端 token；alias 通道评分（`fuzzyScore('l', line)=160`，低于 name 200）、recent 置顶/去重/截尾。
- `web/tests/context_menu.test.ts`（7 项）：两上下文条目/分隔线/命令映射与 PC 逐项一致、栅格标签随状态切换；select 态右键空白弹 4 项、点击「全选」经 `runToken` 执行；选中态右键弹 5 项、点击「删除」发 `delete <id>` 并清选区；绘制态右键不弹菜单且回 select 态；只读角色命令类禁用、查看类可用。
- `web/tests/e2e/dual-client.e2e.mjs`：新增「右键上下文菜单执行 = 命令行执行」一致性用例（`select_all` 两条路径 statusMessage 完全一致，并与既有菜单路径三者同断言）。
- `web/tests/menu.test.ts`：`entry` 助手补 `aliases` 字段（类型收紧后编译修复）。

**E2E 环境问题定位（本轮修复）**：后端 `sketchcad_backend.exe` 依赖 Qt6 动态库，运行环境 `PATH` 无 `C:/Qt/6.10.1/mingw_64/bin` 时进程静默退出（`/health` 20s 不就绪），导致 E2E 首个检查即失败；把 Qt bin 加入 `PATH` 后 E2E 全绿。运行方式：

```
PATH="/c/Qt/6.10.1/mingw_64/bin:$PATH" node tests/e2e/dual-client.e2e.mjs
```

### 7.4 更新后的差异与遗留项

已在本轮解决：命令级快捷键（§6.2）、右键上下文菜单（§6.3）、最近使用置顶（§6.4）、alias 通道（§6.5）。

仍遗留（非本轮范围或需产品决策）：

- **功能命令映射**：`featureCommand` 仅映射 6 个功能到命令 token（Balloon/Fastener*/SectionProps/MassEstimate），其余 26 项点击提示未接入——对应 P1/P2/P9 功能模块落地时接入。
- **属性面板降级**：PC 右键「特性」打开属性面板，Web 无属性 dock，当前在状态栏展示选中图元信息（`#id:type`）。
- **栅格双键差异**：PC 同时有 F7（菜单 showGrid）与 F9（grid snap）两个「栅格」概念；Web 单一栅格概念 = 捕捉栅格（F9），右键「显示/隐藏栅格」与 F7 均映射到它。
- **交互层命令不走后端**：F8/F9/F10 只切本地状态，与 PC「命令作用于模型」存在细微双轨（Web 本地即模型投影，效果等价）；`copyclip`/`pasteclip` 走后端时操作的是后端选择集，与 Web 本地选择集不同步。
- **绘制态右键语义**：PC 特定工具右键可 finalize 提交当前绘制，Web 统一为「取消 + 回 select 态」（放弃未提交点）。
- **快捷键冲突自检未复刻**：PC `CommandCatalog.cpp:253` 起有 `ShortcutAudit` 自检；Web 映射表由 catalog 单源生成、无第二份清单，冲突面收敛（当前 catalog 内无同键冲突）。
- **Ctrl+N / 3D 视平面（Ctrl+1/2/3）未接入**：Web 无「新建文件」与 3D 视平面概念。
