# M2 统一命令总线与危险命令确认 — 工作记录

> 日期：2026-11-30
> 范围：Web 端菜单、画布工具、命令行三条输入路径统一到 `runToken`，并补齐危险命令二次确认。
> 说明：本文是基于代码证据的公开工作记录与决策摘要，不包含系统提示词或内部隐藏配置。

## 1. 三条输入路径在 PC 与 Web 的现状对比

| 路径 | PC 现状 | Web 改造前 | Web 改造后 |
| --- | --- | --- | --- |
| 一次性命令 | 菜单/工具条/命令面板/命令行/AI → `CommandInterpreter::execute`（`src/core/CommandInterpreter.cpp:165-221`）→ `CommandRegistry` → `SketchModel` | `web/src/ui.ts:346-357` 的 `runCommand` 直接调 `ApiClient.executeCommand`，其他按钮各自处理 | 全部经 `createCommandBus().runToken(token, {source})` |
| 交互绘制 | 菜单/工具条 `setActiveTool` → `ITool/ToolManager/GraphicsView` 状态机 → `commitElement()` 直接 `addElement`（`src/ui/GraphicsView.cpp:3801-3806`），绕过命令解释器 | 画布仅选择/平移/缩放（`web/src/ui.ts:474-506`），无绘制路径 | 画布工具选择后两次点击组装 PC 命令 token，仍走 `runToken`，不再新增第二条写模型路径 |
| 菜单动作 | `MainWindow::runToken`（`src/ui/MainWindow.cpp:6932-6936`）先查 `ToolRegistry`，否则转 `CommandInterpreter` | 标准件按钮走 AI 接口（`runAi()`），与命令行不同源 | 标准件按钮直接拼 `stdpart <品名> <规格>` token，走 `runToken({source:'menu'})` |

关键证据：PC 存在两条写模型路径；若 Web 继续让画布直接改本地几何，会与命令行产生语义分叉。本次把画布提交也收敛到命令 token，从根本上避免分叉。

## 2. 统一入口的 API 设计及设计理由

- 新增 `web/src/commands.ts`：
  - `createCommandBus(api, store)` 返回 `{ runToken, confirmPending }`；
  - `runToken(token: string, context: RunContext)` 固定两参数，符合“所有路径调用同一函数”的要求；
  - `RunContext.source` 取 `'menu' | 'canvas' | 'command-line'`，仅用于审计/确认上下文，不改变命令语义；
  - `runToken` 负责：权限前置判断 → 调 `api.executeCommand(token, confirmed)` → 写 `AppStore.geometry/statusMessage`；异常时保留服务端业务码。
- `confirmPending()` 从 `AppStore.pendingConfirmation` 取回原 token 与 source，以 `confirmed=true` 重新调用 `runToken`。
- 设计理由：
  - 参数契约不重复实现：前端只透传 token 字符串，不解析坐标、别名或选项；坐标语法仍由 PC `CommandInterpreter`/`CommandArgParser`/`CommandPrompt` 处理。
  - 画布工具只做“点 → `x,y` 字符串”的规范化格式输出（`toFixed(3)`），生成 `line x1,y1 x2,y2` 与 `circle cx,cy r`，与 PC 命令语法一致。
  - 权限前置用 `canUse(store.permissionContext(), 'execute')`，与 `backend/src/PermissionService.h` 的矩阵镜像一致；服务端仍是唯一权威。

## 3. 危险命令确认链路的缺失点与修复方式

- 缺失点 1：`api.ts` 的 `request()` 原先只读 `payload.error`；后端 `collabResultObject` 风格响应把 `CONFIRMATION_REQUIRED` 直接放在顶层 `code`，导致前端拿到的是 HTTP 200 而非业务码，确认分支永远不可达。
- 缺失点 2：`ui.ts` 原 `runCommand` 收到确认需求时只写 `statusMessage`，没有可点击入口。
- 修复：
  - `api.ts`：`const error = payload.error ?? payload`，保留顶层 `code`（同时兼容原嵌套 error 与权限码 3）。
  - `state.ts`：新增 `PendingConfirmation` 与 `AppState.pendingConfirmation`。
  - `commands.ts`：捕获 `CONFIRMATION_REQUIRED` 后写入 `pendingConfirmation`，不静默结束。
  - `ui.ts`：新增 `#confirmation-panel` / `#confirm-danger-button`；`render()` 根据状态显示按钮，点击调用 `bus.confirmPending()`，以 `confirmed=true` 重新提交。
- 保持：`backend/src/CommandGateway.cpp` 的危险命令集合与二次确认语义未改动，`POST /v1/commands/execute` 契约未改动。

## 4. 修改文件清单

- `web/src/commands.ts`（新增）：统一命令总线、权限前置、确认协商、几何写入。
- `web/src/api.ts`：错误响应保留顶层业务码。
- `web/src/state.ts`：新增 `PendingConfirmation` 与 `pendingConfirmation` 状态。
- `web/src/ui.ts`：接入 `createCommandBus`；命令按钮、标准件菜单按钮、画布工具均走 `runToken`；新增确认面板与按钮；画布工具选择状态与 token 组装。
- `web/tests/commands.test.ts`（新增）：三路径同载荷、危险命令确认、readonly 权限、UI 接线、确认按钮可见性。
- `docs/ai_worklog/M2_command_bus.md`：本记录。
- 未修改 PC 核心与后端业务代码；危险命令确认的服务端规则保持原样。

## 5. 测试命令与结果

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cd web && npm test` | 1（环境问题） | 所有已调度测试通过：一次为 7 文件/28 项全 PASS，最终复跑为 7 文件/27 项全 PASS；进程退出码 1 来自 Vitest 写临时文件 `EPERM: operation not permitted ... resolveConfig.RxKrDli4.js`，与仓库已记录的 IDE safe-delete shim 问题一致，非断言失败 |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build` 通过，`✓ built in 5.20s` |

关键新增断言：

- `routes menu, canvas and command-line sources through one runToken payload`：三种 source 对 `api.executeCommand` 的调用均为 `['line 0,0 10,0', false]`。
- `surfaces CONFIRMATION_REQUIRED and resubmits with confirmed=true`：首次返回 `confirmationRequired=true` 并写入 pending；`confirmPending()` 第二次调用为 `['delete all', true]`。
- `blocks readonly locally and surfaces server PermissionDenied code 3`：viewer 不触达 API；服务端返回业务码 3 时前端原样保留。
- `wires command input, menu action and canvas tool to the same endpoint`：DOM 点击命令按钮、标准件按钮、画布两次点击均命中同一端点。

## 6. 遗留问题

- `npm test` 在当前 IDE 环境会因 Vitest 写临时文件触发 `EPERM`，使进程退出码为 1（断言全部通过）。干净 CI 中重跑确认；不要把它误判为功能失败。
- Web 仍无真正的菜单栏与完整绘制工具箱（属于 M3/M4 范围）。本次画布工具只提供 line/circle 的最小 token 组装，预览、捕捉、夹点与 undo/redo 仍未实现。
- AI 按钮仍直接调用 `api.aiComplete`（服务端已执行命令并返回几何），未改走 `runToken`；若要让 AI 也进入统一总线，需在后端拆分“生成命令”和“执行命令”两个端点（M5 范围）。
- 确认状态目前只在前端内存中保存，刷新页面会丢失；如需持久化应纳入 M6/M10 的会话状态设计。
