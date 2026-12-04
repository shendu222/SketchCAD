# M9 并发冲突、版本与合并 — 工作记录

> 任务：实现可验证的乐观并发冲突处理、真实事务与用户可恢复的冲突流程。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`
> 本版为按任务 7 节要求重放核对后的终版：主体早已落地，本轮补齐「confirm/reject 四字段统一校验」、
> 「Web 放弃选项 + 实体级提示」，并刷新全部验收数字。

## 1. 现有并发控制证据与缺口

- **版本校验证据**：`src/server/CollabServerService.cpp` 的 `submitChange` 与 `confirmChange` 均以
  `change.expectedRevision != current.revision` 判定 `Conflict`（`:68-69`、`:132-135`）；提交侧用
  `sessionId|idempotencyKey` 去重（`:76-78` → `InMemoryCollabRepository.cpp:121-132`）。
  模型是「先确认者胜，后者显式 Conflict」，无 OT/CRDT/实体锁。
- **原缺口（均已修复）**：
  1. `InMemoryCollabRepository::rollback()` 旧实现只把 `inTransaction_=false`，不撤销写入 → 伪事务。
  2. `beginTransaction()` 旧实现只靠布尔标志，无线程互斥 → 并发读改写可交错。
  3. 旧 `submitChange` 只校验 `changeId/idempotencyKey`，空 `contentHash` 可静默入库。
  4. Web 侧旧 `submitPending/confirmChange/rejectChange` 失败只写 `statusMessage`，无恢复入口。
- **本轮新发现的残留缺口（本轮已修）**：
  5. `confirmChange/rejectChange` 从仓库取出历史变更后不复核四字段——若幂等键去重库中存在缺字段的
     脏记录，`confirm` 会把空 `contentHash` 提升为正式版本，`reject` 也不报错。
  6. Web 冲突面板只有「重新加载版本并重试」，没有「放弃本次变更」选项，违背指令 4 的二选一要求。
  7. 冲突提示只有版本数字，没有「哪些图元被同时编辑」的实体级信息。

## 2. 为何选择乐观并发 + 主客户端仲裁，而非直接引入 CRDT

- 现状是「提交待确认变更 → 主客户端确认 → revision+1」，确认动作由主客户端串行化，天然存在版本总序；
  乐观并发只需在提交/确认两处比对 `expectedRevision` 即可判定冲突，语义完备且可验证。
- CRDT 需要为线/圆/矩形/样条/标注/块等全部图元定义合并格与删除语义，并改动 `SketchModel/Element`
  核心数据模型；M1 已确立「核心输出必须与 PC 单机引擎逐点一致」，引入 CRDT 会破坏这一约束，
  且现有 `src/collab/ICollabAdapter.h` 三端纯 C++17 契约也不包含 CRDT 载荷。
- 因此保留乐观并发，补强三件事使其「可验证、可恢复、无静默覆盖」：真实事务、四字段统一校验、
  Web 冲突面板的 rebase/放弃二选一。实体级细粒度合并不是本次目标，见第 7 节。

## 3. 真实事务与伪回滚的修复方式

- `InMemoryCollabRepository`（`src/server/InMemoryCollabRepository.h/.cpp`）增加 `Snapshot`：
  捕获 `sessions_/versions_/pending_/idempotencyKeys_/currentRevisions_/audits_/exports_` 全部容器。
  - `beginTransaction()`：`txMutex_.lock()` 串行化并发请求，`capture()` 全量快照，`inTransaction_=true`。
  - `commit()`：丢弃快照、`commitCount_++`、释放 `txMutex_`。
  - `rollback()`：`restore(snapshot_)` 整段恢复、`rollbackCount_++`、释放 `txMutex_`。
- `CollabServerService::confirmChange` 在一个事务内完成：`insertFormalVersion` +
  `updateDrawingCurrentRevision` + `setPendingStatus("confirmed")` + 两条审计追加 + `commit`；
  任一步失败即 `rollback`，不留半写状态。`submitChange`、`rejectChange` 同样全程事务包裹。
- 四字段统一校验（指令 2）：
  - `submitChange`：`changeId/idempotencyKey/contentHash` 非空 + `expectedRevision` 版本比对，
    缺失返回 `InvalidArgument(2)`，版本不符返回 `Conflict(4)`。
  - `BackendServices::submitChange`：HTTP 入口额外校验 JSON 四字段存在性，缺失 `InvalidArgument`。
  - **本轮补齐**：`confirmChange/rejectChange` 从仓库取回变更后同样复核四字段
    （`changeId/idempotencyKey/contentHash` 非空、`expectedRevision >= 0`），不满足即回滚并返回
    `InvalidArgument`，脏记录保持 `pending` 且版本不变。

## 4. 冲突恢复 UI 的状态机

```
空闲 ──submit/confirm/reject 返回 Conflict(4)──▶ 冲突态
                                                  ├─ 先 refresh() 拉取服务端新 revision
                                                  ├─ 展示 conflict 面板（版本 r_from→r_to + 涉及图元 id）
                                                  ├─[重新加载版本并重试]→ refresh() → 清除冲突 → 用户可基于新 revision 重新提交
                                                  └─[放弃本次变更]→ 清空 pending/undo、refresh() → 回到服务端正式版本（不提交、不覆盖）
非 Conflict 错误 → 仅 statusMessage，不进入冲突态
```

- `web/src/conflict.ts`：`isConflictError`（`ApiError.code===4`）、
  `conflictFromError(error, changeId, fromRevision, toRevision, entityIds)` → `ConflictState`；
  `changedEntityIds(geometry)` 从本地几何提取图元 id 作为实体级提示。
- `web/src/state.ts`：`ConflictState` 增 `entityIds?: string[]`。
- `web/src/ui.ts`：三处冲突捕获均传入 `changedEntityIds(store.state.geometry)`；面板渲染
  「涉及图元：…（另一客户端可能正在编辑同一图元）」；新增 `discard-conflict-button` 接线——
  清 `pendingLayers`/撤销栈后 `refresh()`，明确不向服务端写任何内容。
- 服务端仍是唯一权威：前端不本地合并几何、不静默覆盖，只把版本不符翻译成可操作的二选一恢复入口。

## 5. 修改文件清单

- `src/server/InMemoryCollabRepository.h/.cpp`：`Snapshot` 快照/恢复 + `std::mutex` 事务互斥（真实回滚）。
- `src/server/CollabServerService.cpp`（本轮改动）：`confirmChange/rejectChange` 补四字段复核与回滚。
- `backend/src/BackendServices.cpp`：HTTP 入口四字段存在性校验 + 冲突码映射。
- `web/src/conflict.ts`（本轮改动）：`entityIds` 参数与 `changedEntityIds()`。
- `web/src/state.ts`（本轮改动）：`ConflictState.entityIds`。
- `web/src/ui.ts`（本轮改动）：实体级提示渲染、`discard-conflict-button` 面板与接线、三处传参。
- `web/tests/conflict.test.ts`（本轮改动）：实体 id 映射、面板实体提示与放弃按钮可见性断言。
- `tests/server/server_contract_test.cpp`（本轮改动）：脏记录 confirm/reject 均须 `InvalidArgument`、
  事务回滚后保持 `pending` 与版本不变。
- `backend/tests/backend_contract_test.cpp`：四字段校验、A/B 冲突与 rebase、幂等、拒绝不改版本、三端一致。
- `docs/ai_worklog/M9_conflict.md`：本文件（7 节终版）。

## 6. 测试命令与结果

| 命令 | 结果 |
| --- | --- |
| `cmake --build build-backend --target sketchcad_backend -j 4` | 退出码 0 |
| `ctest --test-dir build-backend --output-on-failure` | **1/1 Passed**（backend_contract，3.06 s） |
| `cmake --build build-tests-server && ctest --test-dir build-tests-server --output-on-failure` | **1/1 Passed**（server_contract，2.81 s；含新增脏记录四字段断言） |
| `cd web && npm test` | **17 文件 / 156 项全 PASS**（exit 0；`conflict.test.ts` 5 项） |
| `cd web && npm run build` | 退出码 0，产物 107.53 kB（gzip 36.29 kB） |
| `cd web && npm run e2e` | **failures=0**（exit 0） |

backend_contract 关键断言（既有，本轮复验）：
`client B confirm returns Conflict after A wins`、`client B rebases on new revision`、
`duplicate idempotency key does not create a second pending change`、
`reject does not change revision`、`three ends read identical revision from server authority`。

server_contract 关键断言：`rollback truly undoes inserted version`、`exactly one concurrent confirm succeeds`、
`concurrent confirm advances revision exactly once`、本轮新增
`confirm/reject rejects stored change missing contentHash` 与回滚后 `pending` 保持断言。

Web 单测关键断言：`carries entity ids into the conflict state`、`conflict-entities` 含 `3, 5`、
`discard-conflict-button` 存在。

## 7. 未解决的实体级并发边界

- 当前是「版本级」并发控制：两个变更基于不同 `expectedRevision` 时后确认者 `Conflict` 并可 rebase；
  **同一图元被两客户端同时编辑**时，后确认者必然整体 `Conflict`（配合第 4 节的实体 id 显式提示），
  因此不会出现「无提示互相覆盖」，满足指令 5 的最低验收。
- 尚未实现：按实体粒度的冲突提示（只列出真正冲突的图元，而非本次提交涉及的全部图元）、
  实体锁/租约（lease TTL 与自动续期）、字段级/几何级三方合并。
- `InMemoryCollabRepository` 仍为内存实现，服务重启后 pending/审计等内存态不保留；
  MySQL 侧当前仅持久化 users 与 collab_sessions（M9 新任务对接范围），正式版本/审计的落库由后续里程碑处理。
