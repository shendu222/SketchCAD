# M9 并发冲突、版本与合并 — 工作记录

> 任务：实现可验证的乐观并发冲突处理、真实事务与用户可恢复的冲突流程。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`

## 1. 现有并发控制证据与缺口

- 服务端采用**乐观并发 + 版本号**：`src/server/CollabServerService.cpp` 的 `submitChange` 用 `change.expectedRevision != current.revision` 拒绝（返回 `Conflict`）；`confirmChange` 在合并前再次校验 `change.expectedRevision == current.revision`，不符则 `Conflict`。这是"先确认者胜、后者显式失败"模型，没有 OT/CRDT/实体锁。
- 幂等：`src/server/InMemoryCollabRepository.cpp:121-132` 的 `insertPendingChange` 用 `sessionId|idempotencyKey` 去重，重复键返回 false → 上层映射为 `Conflict`。
- **缺口 1（伪回滚）**：`InMemoryCollabRepository::rollback()`（原 35-42 行）只把 `inTransaction_ = false`，不撤销事务内已写入的数据。意味着 `confirmChange` 中途失败时，已 `insertFormalVersion`/`updateDrawingCurrentRevision`/`setPendingStatus` 的写入不会被回退，事务语义是假的。
- **缺口 2（无并发互斥）**：`beginTransaction` 仅靠 `inTransaction_` 布尔值判重，没有线程级互斥；并发请求可交错读改写，理论上两个确认可能同时推进版本。
- **缺口 3（字段校验不完整）**：`submitChange` 只校验 `changeId`/`idempotencyKey` 非空，未校验 `contentHash`，空哈希载荷可被静默接受。
- **缺口 4（前端无恢复流程）**：`web/src/ui.ts` 的提交/确认失败只写 `statusMessage`，没有针对 `Conflict(4)` 的可恢复提示、重载与重提交流程。

## 2. 为何选择乐观并发 + 主客户端仲裁，而非直接引入 CRDT

- 现状模型是"提交待确认变更 → 主客户端确认 → revision+1"，单写者（主客户端）串行化确认，天然具备版本总序；乐观并发只需在提交/确认时用 `expectedRevision` 比对即可判定冲突。
- CRDT 需要重新设计图元合并语义（线/圆/矩形/标准件、删除、图层归属）并改动 `SketchModel`/`Element` 的核心数据模型，成本高且无法保证与 PC 单机引擎"逐点一致"的验收约束（M1 已确立核心输出必须与 PC 同源）。
- 因此保留乐观并发，补强两点使其可验证：**真实事务回滚** 与 **提交/确认的显式冲突与 rebase 流程**。实体级并发边界见第 7 节遗留。

## 3. 真实事务与伪回滚的修复方式

- `InMemoryCollabRepository` 增加 `Snapshot`（捕获全部容器：`sessions_/versions_/pending_/idempotencyKeys_/currentRevisions_/audits_/exports_`）：
  - `beginTransaction()`：获取 `txMutex_`（事务级互斥），`capture()` 快照，`inTransaction_=true`。
  - `commit()`：丢弃快照，`commitCount_++`，释放 `txMutex_`。
  - `rollback()`：`restore(snapshot_)` 整段恢复，`rollbackCount_++`，释放 `txMutex_`。
- 效果：`confirmChange` 中"正式版本写入 + 当前版本指针推进 + pending 状态置 confirmed + 审计追加"在事务内原子提交；任一步失败则整体回滚，不再留下半写状态。`txMutex_` 串行化并发请求的读改写序列，两个并发确认同一变更只有一个成功、另一个 `Conflict`。
- `submitChange` 补 `contentHash` 非空校验；`BackendServices::submitChange` 显式校验 `changeId/idempotencyKey/expectedRevision/contentHash` 四字段存在性，缺失返回 `InvalidArgument(2)`。

## 4. 冲突恢复 UI 的状态机

- 新增 `web/src/conflict.ts`：`isConflictError(error)`（`ApiError.code === 4`）与 `conflictFromError(error, changeId, fromRevision, toRevision) → ConflictState`。
- `web/src/state.ts` 新增 `ConflictState { message, changeId, fromRevision, toRevision }` 与 `AppState.conflict`。
- `web/src/ui.ts` 的 `submitPending/confirmChange/rejectChange` 捕获 `Conflict(4)` 后：先 `refresh()` 拉取服务端新 revision，再把冲突写入 `store.conflict` 并显示冲突面板；冲突面板提供"重新加载版本并重试"按钮，点击后再次 `refresh()` 并清除冲突，用户即可基于新 revision 重新提交。非冲突错误仍只写 `statusMessage`。
- 服务端仍是唯一权威：前端不本地合并几何，只是把"版本不符"翻译成可操作的 rebase 提示，杜绝静默覆盖。

## 5. 修改文件清单

- `src/server/InMemoryCollabRepository.h`、`.cpp`：真实事务（快照 + 恢复）与 `std::mutex` 事务互斥。
- `src/server/CollabServerService.cpp`：`submitChange` 补 `contentHash` 四字段校验。
- `backend/src/BackendServices.cpp`：`submitChange` 补四字段存在性校验，缺失返回 `InvalidArgument(2)`。
- `web/src/conflict.ts`（新增）：冲突分类与 `ConflictState` 构造。
- `web/src/state.ts`：`ConflictState` + `AppState.conflict`。
- `web/src/ui.ts`：冲突面板、`submitPending/confirmChange/rejectChange` 的 Conflict 捕获与可恢复流程、重载按钮。
- `backend/tests/backend_contract_test.cpp`：四字段校验、A/B 冲突与 rebase、幂等、拒绝不改版本、三端 revision 一致。
- `tests/server/server_contract_test.cpp`：真实回滚、并发确认只产生一个版本。
- `web/tests/conflict.test.ts`（新增）：冲突分类/映射与冲突面板渲染。

## 6. 测试命令与结果

```bash
cmake --build build-backend && ctest --test-dir build-backend --output-on-failure
# 1/1 Passed；backend_contract_test 新增 M9 断言全 PASS

cmake --build build-tests-server && ctest --test-dir build-tests-server --output-on-failure
# 1/1 Passed；server_contract_test 新增真实回滚 + 并发确认断言全 PASS

cd web && npm run build && npm test && npm run e2e
```

- `npm run build`（`tsc --noEmit && vite build`）：退出码 0。
- `npm test`：9 个文件 37 项测试全部 PASS（新增 `conflict.test.ts` 4 项）。运行期仍出现一次 Vitest 写临时文件 `EPERM`（`resolveConfig.RxKrDli4.js`），为仓库既有 IDE safe-delete shim 环境问题，非断言失败，退出码 0。
- `npm run e2e`：23 项全 PASS、`failures=0`、退出码 0。
- 关键断言输出：
  - `submit without contentHash returns InvalidArgument`
  - `client B confirm returns Conflict after A wins`、`client B rebases on new revision`
  - `duplicate idempotency key does not create a second pending change`
  - `reject does not change revision`、`three ends read identical revision`
  - `rollback truly undoes inserted version`、`exactly one concurrent confirm succeeds`、`concurrent confirm advances revision exactly once`

## 7. 未解决的实体级并发边界

- 本次实现的是"版本级"冲突：两个变更基于不同 `expectedRevision` 时，后确认者收到 `Conflict` 并可 rebase；但**同一图元的并发编辑**（例如 A/B 各画一条线、各自 `expectedRevision` 相同、两者 payload 都含对同一条线的不同修改）在"版本级"下是整体冲突（后确认者 rebase），没有做实体级细粒度合并或实体锁/租约。
- 当前无法在无提示的情况下"覆盖彼此的同一图元修改"——后确认者必然收到 `Conflict`，符合 M9 最低验收（两个客户端不能无提示地覆盖彼此同一图元）；但尚未提供"仅冲突图元"的提示粒度或实体租约。
- `InMemoryCollabRepository` 仍是内存实现；`sql/mysql/001+002` 的真事务由 M11 落地（当前 MySQL 实测仍 BLOCKED，无凭据）。
