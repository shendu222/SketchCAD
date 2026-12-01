# M5 命令行与 AI 文本入口对齐工作记录

## ① PC 命令行能力清单与 Web 差距

基准：`src/ui/CommandLine.cpp:31-179`（构造 QCompleter、returnPressed、keyPressEvent）与 `src/core/CommandPrompt.h`（选项关键字匹配）。

| PC 能力 | 位置 | 改造前 Web 状态 |
| --- | --- | --- |
| QCompleter 命令名补全 | `CommandLine.cpp:31-33` | 无 Tab 补全 |
| Tab 补全（唯一候选补空格、多候选补最长公共前缀） | `CommandLine.cpp:166-177` | 无 |
| ↑ 历史回退 / ↓ 前进 | `CommandLine.cpp:154-165` | 无 |
| 空输入（含空格）重复上一条成功命令 | `CommandLine.cpp:82-90, 95-101, 145-152` | 无 |
| 分段提示 + 选项关键字 `[C/闭合 U/放弃]` | `CommandLine.cpp:39-45, 68-75` | 无 |
| 绘制期选项关键字拦截（U=放弃上一点、C=闭合） | `CommandLine.cpp:108-116`；`GraphicsView.cpp:3602-3629` | 无 |
| 绘制期坐标注入（绝对 / 相对 / 极坐标 / 相对极坐标） | `CommandLine.cpp:117-125`；`GraphicsView.cpp:2822-2843` | 无 |
| 历史持久化 recentCommands（上限 50） | `CommandInterpreter.cpp:90-119` | 无 |
| 整行命令与参数交给核心解释器 | `CommandLine.cpp:128-133` | 已有 `runToken`，但未覆盖键盘路径 |

改造前 Web 仅有 `#command-input` 的 Enter 提交与按钮点击（`web/src/ui.ts`），AI 面板直接把后端返回的 `geometry` patch 到 store，未走统一命令总线，危险命令也无法进入 `CONFIRMATION_REQUIRED` 二次确认流程。

## ② 键盘事件与状态机交互设计

新增纯逻辑层 `web/src/commandLine.ts`：

- `CommandHistory`：会话存储键 `sketchcad.recentCommands`，上限 50 条；游标初始为 `size()`；`previous()` / `next()` 语义与 PC `histIdx_` 完全一致（`next()` 越过末尾返回空串）。
- `matchOption(input, options)`：复刻 `CommandPrompt::matchOption`，英文键或中文标签大小写不敏感命中。
- `completePrefix(candidates, prefix)`：唯一候选补尾随空格，多候选补最长公共前缀。
- `DRAW_OPTIONS` 与 `formatOptionPrompt`：绘制期 `[U/放弃 C/闭合 ENTER/结束 ESC/取消]` 提示。

`web/src/ui.ts` 的 `#command-input` keydown 处理：

- `Enter` → `submitCommandLine()`：
  1. 空输入 → 重复 `commandHistory.last`；
  2. 绘制工具激活时先 `matchOption`，命中则 `applyDrawOption()` 并拦截；
  3. 否则调 `injectCoordinate()`（异步请求后端核心解析），成功即注入 `machine.onPoint()`；
  4. 都不命中 → `runToken(raw, 'command-line')` 整行执行。
- `Tab` → `api.listCommands()` 缓存补全；`↑/↓` → 历史游标；空输入 `Space` → 同 Enter。
- 每次绘制工具切换重置 `lastInputPoint`，对齐 PC `setLastInputPointWorld` 的相对坐标基准语义。

## ③ 坐标解析置于核心的理由

PC 的 `SketchModel::parsePointToWorld`（`src/core/SketchModel.cpp:1409-1455`）同时处理 `x,y`、`@dx,dy`、`d<a`、`@d<a`，并在末尾统一经 `toWorld()` 做 UCS→世界换算；这是项目内唯一的坐标语义入口。

若在 Web 端用正则重写这四种语法，会产生两套基准点 / 角度 / UCS 规则，鼠标绘制与键盘注入必然漂移。因此：

- 新增后端 `POST /v1/commands/parse-point`，`CoreEngineAdapter::parsePoint` 直接调用核心 `parsePointToWorld`；
- Web `api.parsePoint(text, baseX, baseY)` 只透传字符串与基准点，不解析；
- 注入成功后调用 `machine.onPoint()`，与鼠标点击走同一状态机分支，保证几何来源一致。

## ④ AI 三形态汇聚方式

后端 `AiOrchestrationService` 已能归一 function calling / structured JSON / 裸命令行，原 `run()` 直接执行。本次拆出 `resolve(prompt)` 只做形态归一；`BackendServices::aiComplete(..., resolveOnly)` 在 `resolveOnly=true` 时返回 `{source, command}` 而不执行。

Web `runAi()`：先 `api.aiComplete(prompt, false, true)` 取归一化命令行，再统一 `runToken(command, 'ai')`。因此：

- 三条输入路径（菜单 / 命令行 / AI）共用 `createCommandBus` 的 `runToken`；
- 危险命令由后端返回 `CONFIRMATION_REQUIRED`，前端共用 `pendingConfirmation` 面板与 `confirmPending()` 二次提交；
- AI 来源标注（`tool_call` / `structured_json` / `bare_command`）仍保留在状态提示中，便于验收。

## ⑤ 修改文件清单

| 文件 | 改动 |
| --- | --- |
| `web/src/commandLine.ts` | 新增：选项匹配、补全前缀、50 条会话历史 |
| `web/src/api.ts` | 新增 `parsePoint`；`aiComplete` 增加 `resolveOnly` |
| `web/src/commands.ts` | `CommandSource` 增加 `'ai'` |
| `web/src/ui.ts` | 命令行键盘交互、选项/坐标注入、AI 统一路由、绘制期提示 |
| `backend/src/CoreEngineAdapter.h/.cpp` | 新增核心坐标解析透传 |
| `backend/src/BackendServices.h/.cpp` | 新增 `parsePoint`；`aiComplete` 支持 `resolveOnly` |
| `backend/src/AiOrchestrationService.h/.cpp` | 拆出 `resolve()` 与 `run()` |
| `backend/src/HttpServer.cpp` | 新增 `/v1/commands/parse-point`；透传 `resolveOnly` |
| `web/tests/command_line.test.ts` | 新增 9 项：补全/历史/重复/选项/三类坐标/AI 三形态/危险确认 |
| `web/tests/e2e/dual-client.e2e.mjs` | 新增命令行绘制与鼠标绘制一致性断言 |

## ⑥ 测试命令与结果

| 命令 | 结果 |
| --- | --- |
| `cd web && npx vitest run tests/command_line.test.ts` | 9 passed |
| `cd web && npm test` | 13 files / 76 tests passed |
| `cd web && npm run build` | exit 0，`tsc --noEmit && vite build` 通过 |
| `cd build-backend && cmake --build . --target sketchcad_backend` | exit 0 |
| `cd web && npm run e2e` | `failures=0`，含新增「command-line drawing produces the same core geometry as mouse drawing」 |

## ⑦ 遗留问题

1. Web 交互状态机当前只有 `select/line/circle/arc/rect` 五种工具；PC 的多段线 `C/闭合` 在 Web 上退化为「补齐起点并结束当前图元」，不等价于 PC 的多段线闭合。
2. AI 后端仍为 `MockAiProvider`，三形态覆盖依赖 prompt 中的 `tool` / `json` 关键字；接入真实模型时需保证返回结构符合 `runSketchCommand` 或 `{"command": ...}` 约定。
3. 历史持久化使用 `sessionStorage`（关闭标签页即清空），与 PC 的 `AppSettings` 磁盘持久化不同；如需跨会话保留应改为 `localStorage`。
4. 坐标解析端点目前只返回 x/y，未返回 UCS 标识；若后续 Web 引入多 UCS 切换，需要扩展返回结构。
