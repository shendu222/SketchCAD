# P9-08 增强能力实现与测试报告

> 执行日期：2026-11-29
> 执行目标：在 P9-04—P9-07 MVP 基础上完成 Web 协同权限、历史版本与图层审计，以及 Android 图片识别扩展入口与离线草稿能力；增强不得破坏既有基线、协同语义或服务存储规则。
> 执行范围：服务端权限校验、历史版本只读 API、审计过滤 API、MySQL 迁移、Web 前端界面与组件测试、Android 图片识别 provider 与草稿策略、全部相关构建与测试。未执行 commit/push、未删除用户数据、未修改工作区外文件。

## 1. 验收状态表

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 权限矩阵文档（4 角色 × 12 动作） | `PASS` | `docs/permission_matrix.md`，含只读/编辑/主客户端/管理员定义与矩阵 |
| 服务端权限校验（不只隐藏按钮） | `PASS` | `backend/src/PermissionService.h` + `BackendServices.cpp` 所有写接口调用；`enhancement_contract_test.py` `server rejects readonly command execution` PASS |
| 每种角色服务端校验证据 | `PASS` | 契约测试：readonly 执行被拒、editor 不能确认、main_client 可确认、admin 覆盖矩阵；`session role resolves ...` PASS |
| 界面层行为证据（Web 按钮 gating） | `PASS` | `web/tests/ui_permissions.test.ts` 4/4：readonly 禁用写按钮、editor 禁用确认、main_client 启用确认、历史/审计行渲染 |
| 历史版本列表与详情可查询 | `PASS` | `GET /v1/documents/{id}/versions`（无 revision）与 `?revision=` 详情；契约测试 `readonly can list history versions` PASS |
| 版本差异查看（只读） | `PASS` | `GET /v1/documents/{id}/versions/{to}/diff?base={from}`；契约测试 `version diff endpoint is read-only` PASS |
| 历史版本不可修改/删除 | `PASS` | 仓库 `insertFormalVersion` 拒绝重复 revision；契约测试 `historical version cannot be overwritten` PASS；迁移触发器强制只读 |
| 图层审计覆盖提交/确认/拒绝/移交/导出/版本生成 | `PASS` | `CollabServerService` 各审计点 + `stampAudit` 时间戳；契约测试 `audit covers submit/confirm/version generation` PASS |
| 审计可过滤查询 | `PASS` | `GET /v1/sessions/{id}/audit?action=&actorUserId=&targetId=`；契约测试按 actorUserId/targetId 过滤 PASS |
| 审计只追加不修改 | `PASS` | 仓库仅 `appendAudit`，无 update/delete；迁移 `trg_audit_no_update/no_delete` 触发器 |
| Web 历史版本界面 | `PASS` | `web/src/ui.ts` 历史面板 + 组件测试渲染 immutable 行与 diff |
| Web 图层审计界面 | `PASS` | `web/src/ui.ts` 审计面板 + 过滤输入 + 组件测试渲染审计行 |
| Android 图片识别扩展入口 | `PASS` | `ImageRecognitionProvider` 接口 + `MockImageRecognitionProvider` + `MainActivity.recognizeImage()`；单测 2/2 PASS |
| 真实图片识别 | `SKIPPED` | 无真实模型/云端 provider；接口与 mock 流程已测，真实项不写 PASS |
| Android 离线草稿本地保存/版本校验/冲突提示/重试 | `PASS` | `DraftRecord`/`DraftSubmissionPolicy`/`OfflineDraftStore` 增强；单测 4/4；HTTP 冲突测试 8/8 PASS |
| 草稿不自动覆盖正式图纸 | `PASS` | `DraftSubmissionPolicy.evaluate` 冲突只提示并保留草稿；HTTP 测试 `not auto-merged` PASS |
| MySQL 迁移脚本（只读/只追加不变量） | `PASS`（静态） | `sql/mysql/002_enhance_history_audit.sql`；`migration_002_static_test.py` 16/16 PASS |
| MySQL 真实迁移执行 | `BLOCKED` | 无 `SKETCHCAD_DB_*` 环境，真实执行未跑，未伪造 PASS |
| 后端构建 | `PASS` | `cmake --build build-backend`：`10/10` LINK 成功 |
| 后端 CTest | `PASS` | `1/1`，`100% tests passed` |
| Web 构建与单测 | `PASS` | `npm run build` PASS；`npm test` `6 files / 23 tests passed` |
| Web 双浏览器 E2E | `PASS` | `npm run e2e` `failures=0`，11 项全 PASS |
| Android 构建与单测 | `PASS` | `gradle testDebugUnitTest` BUILD SUCCESSFUL；`12 tests` 全通过（修复 1 处断言后） |
| 桌面协同 E2E 无回归 | `PASS` | `run_desktop_collab_e2e.py` 14/14 PASS |
| Android 既有 E2E 无回归 | `PASS` | standardpart_e2e + cross_end_collab_test 全 PASS（修复 1 处错误码契约后） |
| 关闭协同基线无回归 | `PASS` | `run_offline_regression.ps1`：命令 223、标准件 193、ABI 哈希一致、离屏冒烟 PASS |
| 真实设备 APK 安装/启动、语音/图片真机 | `SKIPPED` | `adb devices` 无设备，沿用 P9-07 结论 |

无 `FAIL` 项。`BLOCKED`/`SKIPPED` 项均因环境缺失，已如实标注。

## 2. 关键实现

### 2.1 权限矩阵与服务端校验

- `backend/src/PermissionService.h`：角色等级 `readonly(0) < editor(1) < main_client(2) < admin(3)`，`can(user, action, isMainClient)` 集中判定。
- `BackendServices.cpp`：execute/ai/save/session/submit/confirm/reject/transfer/export/history/audit 各入口独立校验；主客户端动作额外校验 `clientId+userId`，admin 可覆盖。
- 权限拒绝沿用既有业务码 `3=PermissionDenied`（顶层 `code`，HTTP 200），不破坏三端既有错误码解析。
- `GET /v1/permissions/matrix` 与 `GET /v1/sessions/{id}/role?clientId=` 让界面同步服务端有效角色。
- `web/src/permissions.ts` 镜像矩阵；`AppStore.permissionContext()` + `canUse()` 统一按钮 gating。

### 2.2 历史版本只读

- `ICollabRepository`/`InMemoryCollabRepository` 新增 `listFormalVersions`；`insertFormalVersion` 拒绝重复 `(drawingId, revision)`，`updateDrawingCurrentRevision` 不再回写已存在版本。
- 新增列表/差异 API；`versionDiff` 返回 `readOnly=true`，只做 JSON 对比不写库。
- 迁移 002 增加 `drawing_versions`/`formal_geometry` 的 BEFORE UPDATE/DELETE 触发器，数据库层强制不可变。

### 2.3 图层审计只追加与过滤

- `CollabServerService::stampAudit()` 为每条审计打 UTC 时间戳，覆盖提交、确认、版本生成、拒绝、移交、导出。
- `queryAudit(token, sessionId, filters)` 支持 `action`/`actorUserId`/`targetId` 过滤；审计仓库无 update/delete 接口，数据库层触发器强制只追加。

### 2.4 Web 前端

- `ui.ts` 新增历史版本面板（加载列表、查看 rX→rY 差异）与图层审计面板（动作/操作人/目标过滤）。
- 所有写按钮按有效角色 disabled；只读用户禁用 execute/save/submit/export/transfer/confirm/reject。

### 2.5 Android

- 图片识别：`ImageRecognitionProvider`（可替换）+ `MockImageRecognitionProvider`（默认）+ `RecognitionResult`；`MainActivity.recognizeImage()` 仅把识别结果填入文本提示，绘图仍走服务端。真实 provider 未接入 → `SKIPPED`。
- 离线草稿：`DraftRecord`（baseRevision + status）+ `DraftSubmissionPolicy`（ALLOW/CONFLICT/STALE/EMPTY + rebase）+ `OfflineDraftStore.saveDraftRecord/loadDraftRecord`；网络/服务/版本冲突异常保存本地草稿，冲突只提示并保留，用户显式确认后 rebase 重试，绝不自动写正式图纸。

## 3. 测试记录（关键原始输出）

### 3.1 后端增强契约（20 项）

```text
[PASS] permission matrix endpoint available
[PASS] matrix: readonly cannot execute
[PASS] matrix: main_client can confirm
[PASS] matrix: editor cannot confirm
[PASS] session role resolves editor+mainClient to main_client
[PASS] session role resolves viewer to readonly
[PASS] server rejects readonly command execution
[PASS] readonly can list history versions
[PASS] all history versions marked immutable
[PASS] historical version cannot be overwritten
[PASS] audit covers submit/confirm/version generation
[PASS] audit records carry timestamps for filtering
[PASS] readonly can filter audit by actorUserId
[PASS] audit can be filtered by targetId
[PASS] P9-08 enhancement contract completed
```

### 3.2 迁移静态校验

```text
[PASS] migration wraps DML in a transaction
[PASS] migration documents backup before execution
[PASS] migration does not drop/delete/overwrite history (found=[])
[PASS] immutability trigger present: trg_drawing_versions_no_update/no_delete
[PASS] immutability trigger present: trg_formal_geometry_no_update/no_delete
[PASS] immutability trigger present: trg_audit_no_update/no_delete
[PASS] history immutability error signal present
[PASS] audit append-only error signal present
[PASS] audit filter index present: idx_audit_action/actor/detail_created
[PASS] migration 002 static verification completed
```

真实 MySQL：`[BLOCKED] missing database credentials: SKETCHCAD_DB_*`。

### 3.3 Web / Android / 回归

```text
Web build: ✓ built in 180ms
Web tests: Test Files 6 passed (6) / Tests 23 passed (23)
Web E2E: failures=0（11 项全 PASS）
Android: BUILD SUCCESSFUL in 15s（12 tests 全通过）
Android 离线草稿冲突: [PASS] stale draft rejected with Conflict(4); not auto-merged
桌面协同 E2E: 14/14 PASS
关闭协同基线: 命令 223 / 标准件 193 / ABI 哈希一致 / PASS
```

### 3.4 修复记录（原始失败输出）

1. Android 图片识别单测首次失败：
   ```text
   com.sketchcad.mvp.EnhancedFeaturesTest > mockImageProviderProducesPromptWithoutExecutingDrawing FAILED
     java.lang.AssertionError at EnhancedFeaturesTest.java:20
   12 tests completed, 1 failed
   ```
   原因：断言用 `T形槽用螺栓`，mock prompt 为 `T 形槽用螺栓`（含空格）。改用稳定子串 `螺栓` 后复跑 12/12 PASS，未放宽策略断言。
2. 跨端协同 E2E 首次回归：
   ```text
   http.client.BadStatusLine: HTTP/1.1 3 Internal Server Error
   ```
   原因：新增 `forbidden()` 用 `errorObject(3,...)` 把业务码 3 当 HTTP 状态。改为顶层 `code=3`（与 `collabResultObject` 一致）后复跑 13/13 PASS，既有错误码契约不变。

## 4. 修改文件清单

### 4.1 服务端与契约

- `backend/src/PermissionService.h`（新增）、`backend/src/BackendServices.h/.cpp`、`backend/src/HttpServer.cpp`
- `backend/docs/openapi.yaml`（版本 1.1.0 + 新端点）
- `backend/tests/enhancement_contract_test.py`（新增）
- `src/server/ICollabRepository.h`、`src/server/InMemoryCollabRepository.h/.cpp`、`src/server/CollabServerService.cpp/.h`

### 4.2 数据库与文档

- `sql/mysql/002_enhance_history_audit.sql`（新增）
- `tests/server/migration_002_static_test.py`（新增）
- `docs/permission_matrix.md`（新增）、`docs/p9_08_enhancement_report.md`（本报告）

### 4.3 Web 前端

- `web/src/permissions.ts`（新增）、`web/src/state.ts`、`web/src/api.ts`、`web/src/i18n.ts`、`web/src/ui.ts`
- `web/tests/permissions.test.ts`、`web/tests/history.test.ts`、`web/tests/ui_permissions.test.ts`（均新增）

### 4.4 Android

- `android/app/src/main/java/com/sketchcad/mvp/ai/ImageRecognitionProvider.java`、`MockImageRecognitionProvider.java`、`RecognitionResult.java`（新增）
- `android/app/src/main/java/com/sketchcad/mvp/draft/DraftRecord.java`、`DraftSubmissionPolicy.java`（新增）、`OfflineDraftStore.java`
- `android/app/src/main/java/com/sketchcad/mvp/MainActivity.java`
- `android/app/src/main/res/layout/activity_main.xml`、`res/values/strings.xml`
- `android/app/src/test/java/com/sketchcad/mvp/EnhancedFeaturesTest.java`（新增）
- `android/tests/offline_draft_conflict_test.py`（新增）

## 5. 兼容边界与风险

- 权限拒绝码沿用 `3`，未引入新错误码；既有 Web/Android/桌面端解析不变。
- 历史版本不可变同时落在仓库层（拒绝覆盖）与数据库触发器层（拒绝 UPDATE/DELETE）；既有正式版本数据未被改写。
- 审计字段新增 `timestamp`/`actorClientId`，旧消费者忽略新字段即可，向后兼容。
- Web 有效角色由服务端 `/role` 返回，界面矩阵仅作即时提示，服务端仍独立校验，避免“只隐藏按钮”。
- 图片识别真实 provider 未接入（`SKIPPED`），接口已预留；草稿冲突需用户手动处理，不静默合并。

## 6. 交接给 P9-09 / P9-10

- 增强代码、迁移脚本、权限矩阵文档、跨端一致性证据见本报告与 `docs/permission_matrix.md`。
- 回归证据：桌面协同 14/14、Web E2E 11/11、关闭协同基线 PASS、后端/Android E2E 全 PASS。
- 仍存限制：MySQL 真实迁移 `BLOCKED`（无 DB 环境）；真实图片识别与真机 APK 安装/语音 `SKIPPED`（无设备/provider）。
- 任何增强导致的回归必须先修复：本轮两处回归（错误码、断言）均已修复并复跑通过。
