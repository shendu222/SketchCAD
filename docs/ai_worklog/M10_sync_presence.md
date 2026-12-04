# M10 实时同步（SSE）与操作可见性 — 工作记录

> 任务：将 1200ms 轮询升级为可验证的实时推送（SSE/WebSocket 二选一）并完善操作可见性。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`
> 选择：**SSE（Server-Sent Events）**，轮询保留为降级路径。

## 1. 轮询与推送的取舍依据

- **轮询证据**：`web/src/config.ts:6` 定义 `POLL_INTERVAL_MS=1200`，`ui.ts` 的 `window.setInterval(() => refresh(), POLL_INTERVAL_MS)` 每 1.2s 重拉 session/version/pending/role/presence；`backend/src/HttpServer.cpp` 的 `sendResponse` 固定 `Connection: close`，无长连接能力。
- **缺口**：A 提交后 B 最坏要等 1.2s 才看到 pending 图层；A 绘制临时线完全没有跨端通道（前端 `api.ts` 已定义 `getPresence/publishPresence/publishDraft` 契约，但后端无路由）。
- **SSE vs WebSocket 决策**：
  - 本场景数据流是**单向**的：服务端写操作（提交/确认/拒绝/移交/版本/导出/presence）→ 多客户端；客户端→服务端仍走既有 HTTP POST（`Bearer` token 契约不变）。SSE 单向足够。
  - SSE 基于 HTTP/1.1，可直接复用 `HttpServer` 的 QTcpServer 实现与既有 CORS 头；WebSocket 需实现握手、帧解析、心跳与分片，工作量大且无收益。
  - 原生 `EventSource` 自带断线重连与 `Last-Event-ID` 语义；WebSocket 要自行实现重连退避。
  - HTTP API 契约完全兼容：仅新增 `GET /v1/sessions/{id}/events` 与 presence 端点，既有路由/载荷/错误码不变。

## 2. 事件通道协议与兼容性设计

- **新增 `backend/src/CollabEventBus.h/.cpp`**（QObject 信号广播）：
  - 事件类型常量：`ready / pending / confirm / reject / transfer / version / export / presence`，与前端 `SSE_EVENTS` 数组逐字对齐。
  - `publish(sessionId, type, payload)` 发 `eventPublished` 信号；sessionId 为空 = 广播给所有订阅者（如 `saveDocument` 的正式版本变更）。
  - 后端所有写操作成功后才 publish，失败不广播：submit→pending、confirm→confirm+version、reject→reject、transfer→transfer、save→version、export→export。
- **`HttpServer`**：构造时 `connect(bus.eventPublished → broadcastEvent)`；新增 `GET /v1/sessions/{id}/events?token=…`：
  - `startSse()` 写 `Content-Type: text/event-stream`、`Cache-Control: no-cache`、`Connection: keep-alive`、`X-Accel-Buffering: no`，首帧 `event: ready`；socket 加入 `sseClients_` 保持不关闭；`onDisconnected` 移除。
  - `broadcastEvent()` 按 sessionId 过滤，写 `event: <type>\ndata: <json>\n\n` 帧。
  - `EventSource` 不支持自定义 Authorization 头 → token 走 query；Bearer 头仍优先，既有 HTTP API 契约不变。
- **HTTP API 保持兼容**：`sendResponse` 的 `Connection: close` 对所有普通请求不变；轮询 `refresh()` 保留，作为 SSE 不可用时的降级路径。

## 3. presence 数据契约

- **前端 `web/src/state.ts`**（既有契约，本轮接通后端）：
  - `RemoteCursor {userId, clientId, username, x, y}`（世界坐标）
  - `RemoteSelection {userId, clientId, ids:number[]}`
  - `RemoteDraft {clientId, elements: GeometryElement[]}`（正在绘制的临时图元）
  - `PresenceState {members: string[], cursors, selections, drafts}`
- **后端端点**：
  - `GET /v1/sessions/{id}/presence` → 合并后的 `PresenceState` + `status/sessionId/memberCount`
  - `POST /v1/sessions/{id}/presence` → 按 clientId 存储，TTL 30s 过期剔除
  - `POST /v1/sessions/{id}/drafts` `{clientId, elements}` → 更新该 client 的临时图元；空数组 = 清空
  - 防伪造：`setPresence` 只接受载荷中 clientId 与路径 key 一致的 cursor/selection/draft（契约测试断言 `no cursor spoofing`）
- **发布节奏**：光标 500ms 节流；绘制预览期缩短为 100ms（保证临时图元及时可见）；取消/提交时立即发布空 draft 清空。
- **渲染**：`WebGLRenderer.setPresence()`（既有入口）消费合并后的 presence；`ui.ts` 收到 `presence` 事件直接 `store.patch`，不触发正式版本刷新。

## 4. 重连追平算法

1. `EventSource` 断线 → `onerror` 置 `sseStatus='reconnecting'`，浏览器自动重连（退避由 EventSource 实现）。
2. `onopen(reconnected=true)` → 调 `refresh()`：依次拉 `getSession`（**以 repository 正式版本 revision 为权威**，见下方修复）、`getVersion`、`listPendingChanges`、`sessionRole`；本地 `revision` 更新为服务端值。
3. 本地未提交绘制**不参与覆盖**：`refresh()` 内部对 `localGeometryDirty` 的保护保持（拉取的正式几何不覆盖本地草稿）；本地草稿只经 M9 的 pending 提交路径进入正式版本。
4. 版本冲突（expectedRevision 不匹配）交由 M9 的 `ConflictState` 流程（重新加载/放弃二选一），SSE 不静默重试、不覆盖。
5. **本轮修复的权威 revision 缺陷**：`getSession` 原返回 `session.version.revision` 缓存，`saveDocument` 推进正式版本后该缓存不更新 → 客户端重新拉取得到旧 revision，用过期 `expectedRevision` 提交误报 Conflict。现改为从 `repository_.getLatestFormalVersion()` 读权威值；`confirmChange` 的事件 revision 同样改用仓库最新值。

## 5. 修改文件清单

- `backend/src/CollabEventBus.h/.cpp`（新增）：事件总线 + presence TTL 合并。
- `backend/src/BackendServices.h/.cpp`：`events_` 成员、6 类写操作广播、3 个 presence 方法、`getSession` 权威 revision 修复、confirm 事件 revision 修复。
- `backend/src/HttpServer.h/.cpp`：`sseClients_`、`startSse`、`broadcastEvent`、SSE 与 presence 路由、断连清理。
- `backend/CMakeLists.txt`：编入 `CollabEventBus.cpp`。
- `backend/tests/backend_contract_test.cpp`：事件发布、双客户端 presence 合并、伪造 clientId 过滤、draft 发布/清空。
- `web/src/config.ts`：`SSE_RECONNECT_BASE_MS/MAX_MS` 常量。
- `web/src/api.ts`：`SSE_EVENTS`、`SseHandlers`、`subscribeEvents()`；presence 端点契约既有。
- `web/src/state.ts`：`sseStatus/lastEventAt/lastEventType`。
- `web/src/ui.ts`：`connectEvents()` 订阅/重连、事件驱动 refresh、presence patch、SSE 状态显示、draft 清空、绘制期节流优化。
- `web/tests/sse.test.ts`（新增）：事件类型契约、EventSource 订阅/取消、presence 端点路径。
- `web/tests/e2e/dual-client.e2e.mjs`：SSE live、pending 事件 <2s、图层可见、临时线可见、重连追平。
- `docs/ai_worklog/M10_sync_presence.md`：本文件（7 节）。

## 6. 测试命令与结果

| 命令 | 结果 |
| --- | --- |
| `cmake --build build-backend` | 退出码 0 |
| `ctest --test-dir build-backend --output-on-failure` | **1/1 Passed**（含 M10 事件/presence 断言） |
| `cd web && npm test` | **18 文件 / 159 项全 PASS**（含 `sse.test.ts`） |
| `cd web && npm run build` | 退出码 0（108.79 kB，gzip 36.74 kB） |
| `cd web && npm run e2e` | **failures=0** |

关键 E2E 输出：
- `pending event received on B within 2s via SSE (88ms)`
- `pending layer visible on B after SSE-driven refresh`
- `A sees B's in-progress draft through presence SSE`
- `reconnect rebased revision without loss (13 -> 13)`
- 既有三端断言仍全 PASS：`three clients are on the same official revision (11/11/11)`

手动 HTTP 冒烟：`GET /v1/sessions/s1/events?token=…` 返回 `event: ready` 首帧；提交变更后同一连接收到 `event: pending` 帧，确认后端广播链路真实可用。

## 7. 遗留问题

- SSE 使用 query 参数传 token（EventSource 限制），URL 可能进入代理/访问日志；生产环境建议改短时效票据或 WebSocket + Authorization 头。
- presence 存于进程内存，后端重启即丢失；多后端实例部署时需共享存储（如 Redis）或粘性会话。
- `sseStatus` 目前仅展示连接态，未做指数退避可视化；EventSource 自带重连但不可配置间隔。
- 轮询仍每 1.2s 运行（即便 SSE live），存在冗余请求；可后续改为 SSE live 时降频/暂停。
- 临时图元只传 `GeometryElement[]`，未附服务端 `render` 参数（草稿为本地预览，正式提交仍经 M7 的服务端几何）。
