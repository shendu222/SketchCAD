# M3 Web 鼠标绘制与平台无关交互状态机 — 工作记录

> 更新日期：2026-12-02
> 范围：Web 端鼠标绘制闭环、交互状态机抽取、协同可见性数据结构与 E2E。
> 说明：本文只记录可公开内容与基于代码证据的推理摘要，不含系统提示词或隐藏配置。

## 1. PC 两条写路径的证据与分叉风险

- **一次性命令**：`src/core/CommandInterpreter.cpp` 的 `execute` 经别名展开与命令注册表分派，
  最终由 `ICommand::execute(CommandContext)` 调 `SketchModel::addElement`。
- **交互绘制**：`src/ui/tools/ITool.h:97-121` 定义 `prompt / onPress / onMove / onRelease /
  onRightButton / onActivate / onDeactivate`；`src/ui/tools/ToolManager.cpp:21-41,76-204`
  注册与切换工具；`src/ui/GraphicsView.cpp:3801-3806` 的 `commitElement()` 直接
  `model_->addElement(el)`，**绕过 CommandInterpreter**。
- **分叉风险**：若 Web 画布直接改本地几何、命令行却经 CommandInterpreter，同一操作会产出
  两套语义与两套撤销行为。M2 已把画布提交收敛到 `runToken`；M3 进一步把
  「取点 → 预览 → 提交」的状态机抽出，按 PC 同样的三位小数规则生成命令 token。
- **后续收敛证据**：M7 后服务端 `CoreEngineAdapter` 由 core 统一解析几何并下发
  `schemaVersion=2` 的 `render`（含 `polylines/labels/bounds`）；Web 端不再从
  `points/radius` 猜几何。两条写路径因此都落到同一份 `SketchModel` 与同一套渲染参数。

## 2. 状态机接口设计，以及为何不直接复用 Qt 类

- `src/core/InteractionStateContract.h`（新增）：平台无关 C++17 契约，无 Qt、无 Widgets、
  无渲染依赖。定义 `Point`、`SnapMode`、
  `InteractionState{activeTool, pendingPts, previewElements, snapMode, ortho, polar, selectedIds}`
  与 `InteractionResult{token, cancel}`，并固定六个事件语义：
  `onPress / onMove / onRelease / onOption / onPoint / onCancel`。
- `web/src/interaction.ts` 的 `InteractionMachine` 实现同名状态与事件；
  `web/tests/interaction.test.ts` 直接读取 C++ 头文件，断言 7 个状态字段与 6 个事件名同时存在，
  防止跨语言契约漂移。
- **不直接复用 `ITool` 的代码证据**：`ITool.h:97-121` 的方法签名带 `QMouseEvent*` 与
  `ToolContext&`（内含 `GraphicsView*` / `SketchModel*`）；`GraphicsView.cpp` 的状态机还依赖
  Qt 信号与场景项。把这套 GUI 依赖编进浏览器不现实，因此采用「字段/事件名契约 + 各端实现」，
  桌面端业务代码零改动、行为不变。
- `onOption` 固定映射：`F8` 正交、`F9` 栅格、`P/POLAR` 极轴、`ENDPOINT/OSNAP` 对象捕捉、
  `ESC` 取消、`ENTER` 结束。

## 3. 鼠标事件到几何提交的完整链路

1. `web/src/ui.ts` 的 `canvas-tool` 选择或选项按钮调用 `machine.onActivate / onOption`，
   状态存入 `InteractionMachine.state`。
2. `pointerdown / pointermove` 经 `renderer.worldFromNdc` 把屏幕坐标换算成世界坐标；
   移动时 `machine.onMove` 生成橡皮筋预览。
3. `pointerup` 调用 `machine.onPoint`：对象捕捉（端点/圆心）→ 栅格（默认 10mm）→
   极轴（45° 步进）→ 正交（按主导轴约束）。捕捉容差由 `renderer.worldTolerance(8)`
   提供（8 屏幕像素 ÷ 每世界单位像素数），与 PC `GraphicsView.h:145` 的 `worldTol()`
   同源；`InteractionContext` 新增 `toleranceWorld` 字段接收它。
4. `pendingPts` 满足工具点数后 `complete()` 生成 PC 命令 token：
   `line x1,y1 x2,y2`、`circle cx,cy r`、`rect x1,y1 x2,y2`、`arc cx,cy r a0 a1`（均三位小数）。
5. token 交给 `createCommandBus().runToken(token, {source:'canvas'})` →
   `POST /v1/commands/execute` → 服务端 `CommandInterpreter` → 统一几何写回 `AppStore`。
6. **预览与提交共用同一几何生成器**：交互状态机给预览元素附带与服务端同构的 `render`
   参数（`interaction.ts` 的 `circleElement` 与 `buildPreview`），`webgl.ts` 的
   `previewPolylines` 与正式几何都调用 `renderPolylines → segmentsFromPolylines`。
   旧预览（无 `render`）先转成同构参数，仍走同一生成器。E2E 已断言预览顶点与提交顶点一致。
7. 右键点击触发 `contextmenu` → `machine.onCancel()`；右键/中键拖拽走平移；
   `Esc` 取消；`Enter` 或双击结束。
8. 夹点：选择工具点击图元端点（`worldTolerance(8)`）进入热态，拖拽生成
   `select_entity <id>` + `move <dx> <dy>` 两个 token；`id` 来自后端投影的 `GeometryElement.id`。

## 4. 协同可见性方案与所依赖的后端契约

- 新增状态（`web/src/state.ts`）：`RemoteCursor`、`RemoteSelection`、`RemoteDraft`、
  `PresenceState`，字段 `members / cursors / selections / drafts`。
- 新增 API 契约（`web/src/api.ts`）：
  - `GET  /v1/sessions/{id}/presence`
  - `POST /v1/sessions/{id}/presence`
  - `POST /v1/sessions/{id}/drafts`
- 前端在鼠标移动时节流（500ms）发布自身光标、选中集与临时预览图元；`refresh()` 尝试拉取
  presence，失败时保留现有前端状态，不影响正式图纸同步。
- `web/src/webgl.ts` 渲染入口：`setRemoteCursors`、`setRemoteSelections`、
  `setRemoteDrafts`、`setLocalDraft`、`setPreview`、`setPresence`；状态快照含
  `remoteCursorCount / remoteSelectionCount / remoteDraftCount / localDraftCount / layerCount`。
- **后端依赖**：上述 presence 端点尚未在 `backend/src/HttpServer.cpp` 实现；当前交付的是
  前端状态与 API 契约，跨浏览器广播仍依赖后续事件通道。
- 提交语义：鼠标绘制完成后仍需用户点击「提交待确认变更」，由主客户端确认后才进入正式版本；
  端上不能直接写正式图纸。

## 5. 修改文件清单

平台无关契约与桌面端：

- `src/core/InteractionStateContract.h`（新增）：纯 C++ 状态契约，桌面端业务代码未改动。
- `src/ui/tools/ITool.h`、`src/ui/tools/ToolManager.cpp`、`src/ui/GraphicsView.cpp`：
  仅作为证据核对，未改动，PC 行为保持不变。
- `backend/src/CoreEngineAdapter.cpp`：投影补 `id` 字段（夹点寻址）；M7 起下发 `schemaVersion=2` 的 `render`。

前端实现：

- `web/src/interaction.ts`（新增）：平台无关状态机；本轮为预览元素补齐与服务端同构的
  `render` 参数（`rectCorners` / `arcSweep` / `circleElement` / `buildPreview`）。
- `web/src/ui.ts`：接入状态机、工具与 F8/F9/P/Esc/Enter/双击/右键取消、夹点拖拽、
  以光标为锚点的缩放与左键框选、presence 发布；补齐 `clientId` 与 `localGeometryDirty`；
  容差改用 `renderer.worldTolerance(8)`。
- `web/src/webgl.ts`：`previewPolylines` 改为复用 `renderPolylines`（旧预览先转同构参数）；
  新增只读调试入口 `geometryVertices`；协同渲染入口与图层配色（M7）。
- `web/src/state.ts`：`GeometryElement.render` / `RenderParams`（含 v2 的
  `polylines/labels/bounds`）、presence 类型、`PendingChange.clientId`、`lastCommandGeometry`。
- `web/src/api.ts`：presence/draft API 契约；错误响应保留顶层业务码（M2）。
- `web/src/main.ts`：`__sketchcadDebug` 只读出口新增 `geometryVertices`。

测试：

- `web/tests/interaction.test.ts`（新增）：契约一致性、line/circle/arc/rect 最小闭环、
  正交/栅格/端点捕捉、取消；本轮新增「预览与提交共用同一生成器」与
  「rect/circle/arc 预览携带服务端形态 render 参数」两项。
- `web/tests/webgl_render.test.ts`：本轮新增「预览元素与正式图元共用同一顶点生成器」。
- `web/tests/webgl.test.ts`、`drawing_pipeline.test.ts`、`fakeGL.ts`：渲染器桩与服务端几何契约。
- `web/tests/e2e/dual-client.e2e.mjs`：三客户端鼠标绘制、橡皮筋预览、逐客户端 rebase、
  不同图元互不覆盖；本轮新增两条断言：预览与提交 WebGL 顶点一致、
  提交顶点与 PC 同命令 token 的预期顶点一致（容差 0.01）。
- `docs/ai_worklog/M3_mouse_interaction.md`：本记录。

## 6. 测试命令与结果

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cd web && npm test` | 0 | 14 个测试文件 / 105 项全部 PASS |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build` 通过 |
| `cd web && npm run e2e` | 0 | `failures=0`；含三客户端鼠标绘制、WebGL 顶点一致性与 revision 9→10→11 |

关键 E2E 断言（实际输出节选）：

- `rubber-band preview shares WebGL vertices with the committed element`
  —— 预览与提交顶点同为 `[0.9999997,0.9999997,2.9999991,0.9999997]`（浮点误差来自屏幕→世界换算）。
- `WebGL vertices match the PC command line 1,1 3,1` —— 提交顶点 `[1,1,3,1]`，与 PC 命令一致。
- `three clients are on the same official revision (11/11/11)`、`lines=3` —— 三端不同图元互不覆盖。

注：Vitest 偶发写临时缓存文件报 `EPERM ... %TEMP%\...\web\<hash>`（堆栈无应用帧），
该次运行会少收 1~2 个测试文件并以退出码 1 结束；原样重跑即恢复，与断言无关。

## 7. 未实现项

- 真正的「同一 revision 下并发提交」由 M9 的 `expectedRevision` 冲突拒绝处理；
  E2E 验证的是「rebase 后多端绘制不同图元互不覆盖」，不做静默合并。
- presence 后端端点未实现，远端光标/临时图元只完成前端状态与渲染入口，未做跨浏览器实测。
- 对象捕捉目前仅端点/圆心；PC 的交点、垂足、切点、最近点等其它捕捉类型尚未覆盖。
- 极轴追踪只做 45° 步进，未实现 PC 的追踪角继承与极轴虚线辅助显示。
- 夹点热态仅支持端点移动（`select_entity` + `move`），拉伸/旋转/缩放/镜像未实现；
  服务端选择集依赖连续两条命令，尚无原子操作。
- `line/circle/arc/rect` 之外的高级绘制工具（样条、椭圆、填充、标注）未纳入鼠标最小闭环；
  它们仍通过命令行/菜单 token 提交。
- 预览顶点与提交顶点在 E2E 中以 0.01 容差比较（屏幕→世界换算的浮点误差），
  不是逐字节相等；如需逐字节一致，需要在取点阶段统一量化精度。
