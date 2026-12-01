# M3 Web 鼠标绘制与平台无关交互状态机 — 工作记录

> 日期：2026-11-30
> 范围：Web 端鼠标绘制闭环、交互状态机抽取、协同可见性数据结构与 E2E。
> 说明：本文只记录可公开内容与基于代码证据的推理摘要，不含系统提示词或隐藏配置。

## 1. PC 两条写路径的证据与分叉风险

- 一次性命令：`src/core/CommandInterpreter.cpp:165-221` 经别名展开、命令注册表分派，最终由 `ICommand::execute(CommandContext)` 调 `SketchModel::addElement`。
- 交互绘制：`src/ui/tools/ITool.h:97-121` 定义 `prompt/onPress/onMove/onRelease/onRightButton/onActivate/onDeactivate`；`src/ui/tools/ToolManager.cpp:21-41,76-204` 注册工具；`src/ui/GraphicsView.cpp:3801-3806` 的 `commitElement()` 直接 `model_->addElement`，绕过命令解释器。
- 风险：如果 Web 端画布直接改本地几何，而命令行经 `CommandInterpreter`，同一操作会产生两套语义和两套撤销行为。M2 已把画布提交收敛到 `runToken`；M3 进一步把“取点→预览→提交”的状态机抽出，确保 token 由统一几何生成器产出。

## 2. 状态机接口设计及不复用 Qt 类的原因

- 新增 `src/core/InteractionStateContract.h`：纯 C++17 文本契约，定义字段 `activeTool / pendingPts / previewElements / snapMode / ortho / polar / selectedIds` 与事件名 `onPress / onMove / onRelease / onOption / onPoint / onCancel`。无 Qt、无 Widgets、无渲染依赖。
- 新增 `web/src/interaction.ts`：`InteractionMachine` 实现同名状态与事件；`web/tests/interaction.test.ts` 直接读取 C++ 头文件，断言所有字段与事件名一致，防止两端契约漂移。
- 不直接复用 `ITool` 的原因：`ITool` 依赖 `QMouseEvent`、`GraphicsView*`、`SketchModel*` 与 Qt 信号，无法在浏览器运行；把整套 Qt GUI 编到 Web 端不现实。采用“字段/事件名契约 + 各端实现”的方式，桌面端行为保持不变，Web 端消费同一套语义。
- `onOption` 固定映射：`F8` 正交、`F9` 栅格、`P/POLAR` 极轴、`ENDPOINT/OSNAP` 对象捕捉、`ESC` 取消、`ENTER` 结束。

## 3. 鼠标事件到几何提交的完整链路

1. `web/src/ui.ts` 的 `canvas-tool` 选择或选项按钮调用 `machine.onActivate/onOption`，状态存入 `InteractionMachine.state`。
2. `pointerdown`/`pointermove` 把屏幕坐标换算为世界坐标：`world = ((screenNDC - renderer.offset) / renderer.scale)`；移动时调用 `machine.onMove` 生成橡皮筋预览。
3. `pointerup` 调用 `machine.onPress`，`onPoint` 依次执行：对象捕捉（端点/圆心，容差 `8px / scale`）→ 栅格（默认 10）→ 极轴（45° 步进）→ 正交（按主导轴约束）。
4. `pendingPts` 满足工具点数后，`complete()` 生成 PC 命令 token：
   - `line x1,y1 x2,y2`
   - `circle cx,cy r`
   - `rect x1,y1 x2,y2`
   - `arc cx,cy r a0 a1`
5. token 交给 `createCommandBus().runToken(token, {source:'canvas'})`，服务端 `CommandInterpreter` 执行并把统一几何写回 `AppStore`。
6. 预览与提交共用 `webgl.ts` 的 `positionsOf()` 生成器：`setPreview()` 用橙色单独 draw call，正式几何用蓝色，远端临时图元用绿色。
7. 右键/`Esc` 调 `onCancel` 清空待定点；双击/`Enter` 调 `onOption('ENTER')` 结束。
8. 夹点：选择工具点击图元端点（`8px/scale`）进入热态，拖拽生成 `select_entity <id>` + `move <dx> <dy>` 两个 token；`id` 来自 M1 后端投影新增的 `GeometryElement.id`。

修复的附带缺陷：`submitPending` 原先只发 `authorClientId`，后端 `BackendServices::submitChange` 读取的是 `change.clientId`，导致服务端身份校验失败；已在 `PendingChange` 与 UI 中补齐 `clientId`。同时启用原先未使用的 `localGeometryDirty`：本地未提交绘制不被 1200ms 轮询的正式版本覆盖，提交成功后再恢复服务端权威。

## 4. 协同可见性方案与后端契约依赖

- 新增状态：`RemoteCursor`、`RemoteSelection`、`RemoteDraft`、`PresenceState`（`web/src/state.ts`），字段 `members/cursors/selections/drafts`。
- 新增 API 契约（`web/src/api.ts`）：
  - `GET  /v1/sessions/{id}/presence`
  - `POST /v1/sessions/{id}/presence`
  - `POST /v1/sessions/{id}/drafts`
- 前端在鼠标移动时节流（500ms）发布自身光标、选中集与临时预览图元；`refresh()` 尝试拉取 presence，失败时保留现有前端状态，不影响正式图纸同步。
- `WebGLRenderer.setPresence()` 渲染远端光标十字与远端临时图元，独立于正式几何与待确认图层。
- **后端依赖**：上述 presence 端点尚未在 `backend/src/HttpServer.cpp` 实现，当前调用会返回错误并被前端静默降级。真正的广播/订阅仍依赖 M10 的事件通道。
- 提交语义：鼠标绘制完成后仍需用户点击“提交待确认变更”，由服务端主客户端确认后才进入正式版本；端上不能直接写正式图纸。

## 5. 修改文件清单

- `src/core/InteractionStateContract.h`（新增）：纯 C++ 状态契约。
- `backend/src/CoreEngineAdapter.cpp`：几何投影补 `id` 字段，供夹点编辑寻址。
- `web/src/interaction.ts`（新增）：平台无关状态机与几何生成器。
- `web/src/ui.ts`：接入状态机；工具选择、正交/栅格/极轴/对象捕捉按钮、键盘 F8/F9/P/Esc/Enter、右键取消、双击结束、夹点拖拽、presence 发布；补齐 `clientId` 与 `localGeometryDirty`。
- `web/src/webgl.ts`：`setPreview` / `setPresence`、`positionsOf` 共用生成器、三批次 draw call、快照新增计数。
- `web/src/state.ts`：`GeometryElement.id`、`PendingChange.clientId`、`lastCommandGeometry`、presence 类型。
- `web/src/api.ts`：presence/draft API 契约；错误响应保留顶层业务码（M2）。
- `web/src/main.ts`：E2E 只读调试出口 `__sketchcadDebug`。
- `web/tests/interaction.test.ts`（新增）：契约一致性、line/circle/arc/rect、正交/栅格/端点捕捉、取消。
- `web/tests/commands.test.ts`、`web/tests/ui_permissions.test.ts`、`web/tests/webgl.test.ts`：补齐 renderer 桩与 `clientId`。
- `web/tests/e2e/dual-client.e2e.mjs`：三客户端、鼠标绘制预览与提交、逐客户端 rebase 提交、不同图元互不覆盖。
- `docs/ai_worklog/M3_mouse_interaction.md`：本记录。
- 桌面端业务代码未改动，行为保持不变。

## 6. 测试命令与结果

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cmake --build build-backend` | 0 | 后端重建完成（含 `id` 投影） |
| `ctest --test-dir build-backend --output-on-failure` | 0 | 1/1 Passed |
| `cd web && npm test` | 1（环境问题） | 8 文件全部 PASS，测试项 31/34 全 PASS（不同调度批次）；退出码 1 来自 Vitest 写临时文件 `EPERM ... resolveConfig.RxKrDli4.js`，与仓库既有 IDE safe-delete 记录一致，非断言失败 |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build` 通过，`✓ built in 1.53s` |
| `cd web && npm run e2e` | 0 | 23 项全 PASS，`failures=0`；含三客户端鼠标绘制、橡皮筋预览、revision 9→10→11 与“lines=3”互不覆盖断言 |

E2E 关键断言：

- `rubber-band preview is produced before commit`：`machine.state.previewElements.length > 0`。
- `mouse drawing committed line 1,1 3,1` 等三条：用 `lastCommandGeometry` 校验后端返回的真实顶点。
- 三客户端分别在最新版本 rebase 后提交，主客户端确认到 r9/r10/r11；正式版本最终含三条不同直线。

## 7. 未实现项

- 真正的“同一 revision 下并发提交”仍由 M9 的 `expectedRevision` 冲突拒绝处理；E2E 验证的是“rebase 后多端绘制不同图元互不覆盖”，不做静默合并。
- presence 后端端点未实现，远端光标/临时图元只完成前端状态与渲染入口，未做跨浏览器实测。
- 对象捕捉目前仅端点/圆心；PC 的交点、垂足、切点、最近点等 12 类捕捉尚未覆盖。
- 极轴追踪只做 45° 步进，未实现 PC 的追踪角继承与极轴虚线辅助显示。
- 夹点热态仅支持端点移动（`select_entity` + `move`），拉伸/旋转/缩放/镜像未实现；服务端选择集依赖连续两条命令，尚无原子操作。
- `arc/rect/circle/line` 之外的高级绘制工具（样条、椭圆、填充、标注）未纳入本次最小闭环。
