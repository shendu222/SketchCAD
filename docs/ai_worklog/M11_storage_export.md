# M11 服务端 MySQL 持久化、不可变历史版本与严格正式版本导出 — 工作记录

> 任务：落地 MySQL 仓库、不可变历史版本与只引用正式版本的导出。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`
> 环境：本机 MySQL Server 9.6 可用（root/123456），但**无 `SKETCHCAD_DB_*` 环境变量**，
> 集成测试按契约标记 `BLOCKED`（退出码 2），不写 PASS。

## 1. 内存仓库与 MySQL 迁移的现状证据

- **仓库**：`src/server/InMemoryCollabRepository.{h,cpp}` 是唯一实现；`ICollabRepository.h:30-31` 明确
  "正式版本只追加：不提供 update/delete 接口"。
- **迁移脚本**：`sql/mysql/001_init_collab_schema.sql`（12 张表 + 外键）与
  `002_enhance_history_audit.sql`（BEFORE UPDATE/DELETE 触发器禁止修改 drawing_versions /
  formal_geometry / audit_records）已存在且幂等。
- **测试状态**：`docs/final_integration_acceptance_report.md:191` 标记 MySQL 真实迁移为
  `BLOCKED`（缺 `SKETCHCAD_DB_HOST/NAME/USER/PASSWORD`）；`tests/server/mysql_integration_test.py`
  以退出码 2 表达 BLOCKED，缺凭据时不连接数据库。
- **缺口**：无任何 C++ 仓库实现消费这些表；`BackendServices` 硬编码内存仓库；Web `api.ts:165-173`
  把 `format:0` 写死。

## 2. 仓库实现方案与事务边界

- **新增 `backend/src/MySQLCollabRepository.{h,.cpp}`**：完整实现 `ICollabRepository` 全部方法，
  复用 `MySQLClient`（运行时加载 `libmysql.dll`，无需 Qt SQL 插件）。
  - 会话 → `collab_sessions`（+ 运行期补充 revision/content_hash/granted_at/role 列）
  - 正式版本 → `drawing_versions` + `formal_geometry`（两表同事务写入）
  - 待确认变更 → `pending_changes`（+ `content_hash` 列）+ `pending_layers`（图层信息持久化）
  - 审计 → `audit_records`（action 存数字枚举、detail_json 存详情）
  - 导出 → `export_records`（含 user/time/version/hash/source）
  - 幂等：`SELECT COUNT(*) WHERE session_id=? AND idempotency_key=?` 去重，与内存仓库同语义。
- **事务边界**：`beginTransaction()` 发 `START TRANSACTION`，`commit()`/`rollback()` 成对；
  `insertFormalVersion` + `updateDrawingCurrentRevision` + `setPendingStatus` + 审计写入
  在同一事务内，任一步失败整体回滚（与内存仓库快照语义一致）。
- **仓库选择**：`BackendServices` 持有 `memoryRepository_` / `mysqlRepository_` 两个实现，
  `activeRepository_` 指向其一；`SKETCHCAD_COLLAB_REPOSITORY=mysql` 且 MySQL 连接与
  `ensureSchema()` 成功时切换到 MySQL，否则保持内存仓库（既有行为不变）。`health` 返回
  `repositoryKind` 字段供验证。
- **`ICollabRepository::listAudits(sessionId)`** 新增虚方法（默认空实现保持既有实现兼容），
  InMemory 与 MySQL 各自覆写；`BackendServices::queryAudit` 改走接口方法。

## 3. 历史不可变的双重保证

1. **数据库层**：002 迁移的 4 个触发器
   `trg_drawing_versions_no_update/delete`、`trg_formal_geometry_no_update/delete`
   对任何 UPDATE/DELETE 抛 `SQLSTATE '45000' HISTORY_IMMUTABLE`；另有
   `UNIQUE KEY (drawing_id, revision)` 保证同版本号不重复。
2. **仓库层**：`insertFormalVersion` 用确定性主键
   `ver-<drawingId>-<revision>` / `geo-<drawingId>-<revision>`，重复插入必然失败；
   `updateDrawingCurrentRevision` 比较 `current_revision >= revision` 时返回 false（版本号只前进），
   接口本身不提供 update/delete 版本的方法。
3. 两层独立生效：即便绕过仓库直接写库，触发器仍拒绝；即便触发器缺失，仓库层仍拒绝重复版本。

## 4. 导出来源与审计字段设计

- `CollabServerService::exportFormalVersion` 先 `getFormalVersion(drawingId, revision)`，
  内容取 `version.geometryJson`、哈希取 `version.contentHash`（严格来自服务端正式版本）；
  **不读取任何 pending 图层**，待确认图层无法进入导出。
- `ExportRecord` 新增 `source`（固定 `"formal_version"`）与 `exportedAt`（UTC ISO8601，
  与审计时间戳同源），连同既有 `requestedBy` / `revision` / `contentHash` 完整落库。
- 每次导出同时追加 `AuditAction::Export` 审计（actor=请求者、target=exportId），
  与版本写入/审计写入在同一事务提交。
- `MySQLCollabRepository::insertExportRecord` 确保 `(drawing_id, revision)` 在
  `drawing_versions` 中存在（外键约束），进一步阻止幽灵版本导出。
- **Web**：`api.ts` 新增 `ExportFormat` 枚举（0=Json/1=Dxf/2=Dwg/3=Step/4=Pdf，与
  `src/collab/CollabTypes.h::ExportFormat` 及 PC `cadfmt::CadFormat` 对齐），
  `exportVersion()` 接 format 参数；UI 增加 `#export-format` 下拉，按扩展名命名文件，
  状态栏显示服务端返回的 `source`。

## 5. 修改文件清单

- `src/server/ICollabRepository.h`：新增 `listAudits()` 虚方法。
- `src/server/InMemoryCollabRepository.h/.cpp`：覆写 `listAudits()`。
- `src/server/CollabServerTypes.h`：`ExportRecord` 增 `source/exportedAt`。
- `src/server/CollabServerService.cpp`：导出记录填来源/时间、审计同源。
- `backend/src/MySQLCollabRepository.h/.cpp`（新增）：MySQL 仓库全部语义 + 事务 + 不可变。
- `backend/src/BackendServices.h/.cpp`：仓库按配置切换、health 暴露 repositoryKind、
  审计改走接口、导出响应带 source/requestedBy/exportedAt。
- `backend/CMakeLists.txt`：编入 MySQLCollabRepository.cpp。
- `backend/tests/backend_contract_test.cpp` / `tests/server/server_contract_test.cpp`：
  导出来源/时间/用户断言。
- `web/src/api.ts`：`ExportFormat` 枚举 + `exportVersion(format)`。
- `web/src/ui.ts`：导出格式下拉 + 状态栏显示 source。
- `web/tests/api.test.ts`：断言 format/destination 透传。
- `docs/ai_worklog/M11_storage_export.md`：本文件（7 节）。

## 6. 测试命令、退出码与 BLOCKED 项

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cmake --build build-backend` | 0 | MySQL 仓库与后端全部链接成功 |
| `ctest --test-dir build-backend --output-on-failure` | 0 | **1/1 Passed** |
| `cmake --build build-tests-server && ctest --test-dir build-tests-server --output-on-failure` | 0 | **1/1 Passed**（含导出来源断言） |
| `python tests/server/mysql_integration_test.py` | **2** | **BLOCKED**：`missing database credentials: SKETCHCAD_DB_HOST, SKETCHCAD_DB_NAME, SKETCHCAD_DB_USER, SKETCHCAD_DB_PASSWORD` |
| `cd web && npm test` | 0 | **18 文件 / 159 项全 PASS** |
| `cd web && npm run build` | 0 | 产物 109.22 kB |

**BLOCKED 恢复条件**：设置 `SKETCHCAD_DB_HOST=127.0.0.1`、`SKETCHCAD_DB_PORT=3306`、
`SKETCHCAD_DB_NAME=sketchcad`、`SKETCHCAD_DB_USER=root`、`SKETCHCAD_DB_PASSWORD=123456`
（或等价有效凭据），安装 `pymysql`，确保 MySQL 运行且目标库可建表，然后重跑：
`python tests/server/mysql_integration_test.py`（应输出 PASS、退出码 0）。
在本环境中未设置这些变量，因此**未验证真实迁移与真实库读写**，不得将 MySQL 集成标记为 PASS。

## 7. 未解决问题

- MySQL 仓库的真实库读写与 001/002 迁移执行尚未验证（BLOCKED，见第 6 节恢复条件）。
- 现有 `mysql_integration_test.py` 只执行 001 迁移并检查 12 张表存在；未覆盖 002 触发器与仓库 CRUD。
- `ensureSchema()` 使用 `information_schema` 判断后 `ALTER TABLE ADD COLUMN` 补列；
  在真实库上的并发首次迁移需要部署侧串行化。
- 导出格式 `format=1/2/3/4`（DXF/DWG/STEP/PDF）后端目前仍写出正式版本 JSON 文本
  （`exportFormalVersion` 以 `geometryJson` 写盘），与 PC `CadFormats` 的真实二进制转换尚未接通；
  数值契约已对齐，真实格式转换属后续工作。
- Web 导出文件名使用本地 revision，若服务端 revision 在导出前刚推进，可能导出后状态显示旧号；
  以响应中的 `revision` 为准更严谨（当前状态栏已显示服务端 source）。

## 8. 解锁验证（2026-12-05）：真实 MySQL 迁移与触发器实测

> 承接第 6 节恢复条件；验收矩阵 D4 已由 BLOCKED 转 PASS（`tests/acceptance_matrix.py`：PASS:17 / FAIL:0 / SKIPPED:4 / BLOCKED:1）。
> 历史快照文档（本文件第 7 节、M13 日志第 7 节、P9 最终报告第 7 章）保持其日期状态不改写；实时状态以 `tests/acceptance_matrix.py` 为准。

### 8.1 环境与执行

- 本机 MySQL 9.6 监听 3306（`netstat` 确认），`pymysql 2.2.8` 已装；凭据为第 6 节所列本机开发库凭据。
- **遗留库冲突（新发现）**：现有 `sketchcad` 库内为旧版原型 schema——`drawings` 列为 `id/name/json/created_at/updated_at`（001 要求 `drawing_id/title/current_revision/content_hash`），另有 `templates` 表；`schema_migrations` 已有 `001_init_collab_schema` 行但表结构不匹配。在其上执行 001 报 `ERROR 3734: Failed to add the foreign key constraint. Missing column 'drawing_id' for constraint 'fk_versions_drawing'`（`CREATE TABLE IF NOT EXISTS` 跳过遗留 `drawings` 后外键落空）。
- 处置：不改动遗留数据（DROP 属破坏性操作，待用户决策），改用全新临时库 `sketchcad_test` 验证（`CREATE DATABASE IF NOT EXISTS`）；与第 6 节恢复条件的差异仅在库名，验证内容一致。

### 8.2 验证结果（库 `sketchcad_test`）

| 项 | 结果 |
| --- | --- |
| `mysql_integration_test.py` 连续两次 | 退出码 0 ×2；`required tables present: 12`——001 幂等实测通过 |
| 002 迁移应用 | `schema_migrations` 含 `001_init_collab_schema` + `002_enhance_history_audit`；`drawing_versions.immutable` 默认 1；6 个触发器就位 |
| `drawing_versions` UPDATE/DELETE | 被 `HISTORY_IMMUTABLE` 触发器拦截（SQLSTATE 45000）；INSERT 允许 |
| `formal_geometry` UPDATE/DELETE | 被 `HISTORY_IMMUTABLE` 触发器拦截；INSERT 允许 |
| `audit_records` UPDATE/DELETE | 被 `AUDIT_APPEND_ONLY` 触发器拦截；INSERT 允许 |
| 002 重复执行 | **失败**：`ERROR 1060 Duplicate column name 'immutable'`——ALTER 段（ADD COLUMN/ADD KEY）不可重复执行（MySQL 无 `ADD COLUMN IF NOT EXISTS`）；仅触发器段（`DROP TRIGGER IF EXISTS` + CREATE）与 `INSERT ... WHERE NOT EXISTS` 段幂等 |

验证残留行（`it-verify-1/v-it-1/d-it/s-it/u-it/a-it-1/g-it-1`）留在临时库中，不影响任何业务库。

### 8.3 仍未闭环的项（不得视为已验证）

- **C++ `MySQLCollabRepository` 真实库 CRUD 未验证**：`mysql_integration_test.py` 仍只覆盖 001 + 12 表存在性；仓库级验证需以 `SKETCHCAD_COLLAB_REPOSITORY=mysql` 启动后端（`BackendServices.cpp:250-262`）跑契约测试。
- **users 表双 schema 冲突（新发现，仓库级验证的前置阻塞）**：`BackendServices.cpp:279-286` 认证通道建表 `users(userId, username, password, role)`，而 001 定义 `users(user_id, display_name)`；两者均 `CREATE TABLE IF NOT EXISTS`，同库先建者生效、另一侧查询/外键落空（001 的 `collab_sessions/session_members/pending_layers/pending_changes` 均外键 `users(user_id)`；`loginFromMySQL` 查 `userId/username/password`）。`ensureSchema()` 只补 `collab_sessions/pending_changes/formal_geometry/export_records` 的列，不调解 `users`。启用 MySQL 仓库前需统一 users schema（补列或分表）。
- **遗留 `sketchcad` 库清理待用户决策**：DROP 旧表属破坏性操作，本轮未执行；正式部署应指向新库或清理后的库。
- 第 7 节所述 `ensureSchema()` 并发首次迁移需部署侧串行化的问题不变。

## 9. schema 冲突修复与仓库级 SQL 验证（2026-12-05）

> 范围：解决第 8.3 节所述 users/collab_sessions 双 schema 冲突（补列方案）。
> 产品代码改动：`backend/src/BackendServices.cpp`（规范列统一 + 守卫补列）、
> `backend/src/MySQLCollabRepository.cpp`（第 9.5 节时间戳归一化）、
> `backend/CMakeLists.txt`（第 9.2 节 Q_OBJECT 头文件列入目标源）；
> 新增测试脚本 `tests/server/mysql_repo_sql_test.py`。

### 9.1 冲突全貌与修复

认证通道历史实现用 camelCase 列名，001 迁移与 `MySQLCollabRepository` 用 snake_case 规范列；同库双 schema 按先建者生效，另一侧查询与外键落空（FK 报 3734、列名报 1054）。修复集中于以下六处（全部改用规范列，001 为唯一事实）：

| 位置 | 修复 |
| --- | --- |
| `loginFromMySQL` | `SELECT userId, role FROM users` → `SELECT user_id, role FROM users` |
| `authenticate` | `SELECT userId, username, role` → `SELECT user_id, username, role` |
| `initDatabase` 建表 | users 改为统一 schema（`user_id` 主键 + `display_name` 默认空 + `username/password/role` 认证列 + `created_at`）；collab_sessions 改为 snake_case 且类型与 001 对齐（不建外键，保证认证通道先建表时后续 001 外键不因名称/长度错位失败） |
| `initDatabase` 补列 | 对已存在的 001 式 users 表守卫 ADD COLUMN：`username NULL UNIQUE`（多 NULL 不违唯一约束）/`password`/`role`；`MODIFY display_name DEFAULT ''` 供种子 INSERT；对旧 camelCase 表为 no-op（第 8.3 节边界不变） |
| `initDatabase` 种子 | `INSERT INTO users (userId,...)` → `(user_id,...)`；userId 值与 JSON 测试用户一致（u-admin/u-editor/u-viewer/u-sketchcad），协同外键 `main_user_id → users(user_id)` 可命中 |
| `ensureSession`/`createSession` | 回源查询与 `INSERT ... ON DUPLICATE KEY UPDATE` 改 `session_id/drawing_id/main_client_id/main_user_id`；去除规范 schema 中不存在的 `status` 列 |

### 9.2 构建系统修复（既有问题，非本次改动引入）

`build-backend/build.ninja` 的源列表为更旧版 CMakeLists 的残留（缺 MySQLClient/CollabEventBus/MySQLCollabRepository/RenderGeometry 四个源），因从未触发重链接而长期未暴露；本次 BackendServices.cpp 重编译引发重链接后显形。处置：显式 `cmake -S backend -B build-backend` 重新配置。另 `CollabEventBus.h`/`HttpServer.h`（Q_OBJECT）未列入目标源列表，AUTOMOC 不编译其 moc（`mocs_compilation.cpp` 显示 "No files found that require moc"）；已将两头文件分别列入 `sketchcad_backend_core` 与 `sketchcad_backend` 源列表。修复后构建通过，`ctest backend_contract` 1/1 Passed（2.93s）。

### 9.3 仓库级 SQL 验证（新增 `tests/server/mysql_repo_sql_test.py`）

把第 8.3 节「C++ 仓库 CRUD 无测试覆盖」缺口固化为脚本：在真实 MySQL 9.6 专用库 `sketchcad_repo`（已应用 001+002）上重放 ensureSchema 7 列守卫补列、initDatabase 统一建表/补列/种子（含重复执行幂等）、loginFromMySQL/authenticate 查询（含错误密码不命中）、createSession/ensureSession snake_case 持久化 + `main_user_id → users(user_id)` 外键链、upsertSessionInfo/getSessionInfo revision 往返、insertFormalVersion/updateDrawingCurrentRevision/getLatestFormalVersion、insertPendingChange/setPendingStatus（幂等键 + 外键链 + 状态流转）、appendAudit、insertExportRecord（FK + source 列），以及 002 触发器拦截（HISTORY_IMMUTABLE / AUDIT_APPEND_ONLY）。

- 结果：**PASS 17 / FAIL 0**（退出码 0，run 214156638611）。
- 契约与 `mysql_integration_test.py` 一致：凭据只读 `SKETCHCAD_DB_*` 环境变量，缺失退出 2 BLOCKED。
- 注意：`drawing_versions`/`audit_records`/`formal_geometry` 的测试行受触发器保护不可删除，脚本必须指向专用测试库，不得指向业务库。

### 9.4 环境发现与披露

- **生产配置指向遗留库**：`~/SketchCAD/db_config.json`（DrawingDb 固定配置路径，桌面端启动连接来源）为 `driver=QMYSQL, dbName=SketchCAD`——Windows MySQL 下与第 8.1 节遗留 `sketchcad` 库不区分大小写等价。该库含 `drawings(id,name,json)`/`templates` 表与旧 camelCase `users`/`collab_sessions` 残留（种子时间 2026-12-03）；当前后端代码的规范列查询（user_id/session_id 等）在这些旧表上不可用，会优雅降级（JSON 用户/内存仓库）。要在该库真正启用 MySQL 通道，需清理或迁移旧 collab 残留表——涉及用户数据，本轮未动，待决策。
- **误写与恢复**：首次迁移测试（切用 `sketchcad_test` 前）曾在遗留库 `schema_migrations` 插入一行 `001_init_collab_schema`（applied_at 与测试时刻一致，INSERT IGNORE 语义证明该行原不存在）；已删除该行恢复原状（余 0 行），无其他写入。
- **进程级实机验证**：已按用户批准的「临时切换配置后恢复」方式完成，结果见第 9.5 节。

### 9.5 进程级实机验证（2026-12-05，用户授权临时切换配置后恢复）

- **方式**：Qt 在 Windows 的 home 解析优先 `GetUserProfileDirectoryW` API（`USERPROFILE` 等环境变量仅回退，重定向无效），故经用户批准临时把 `~/SketchCAD/db_config.json` 的 `dbName` 切到干净库 `sketchcad_live`（其余字段原样），启动带守卫（`grep -q sketchcad_live` 确认配置后才启动，杜绝误连生产库）+ `SKETCHCAD_COLLAB_REPOSITORY=mysql`；验证完自 `.mysql.bak` 恢复，md5 与原值一致（`938091167fc998de011b2e3799156264`）。
- **启动路径**：`/health` 返回 `repositoryKind=mysql`——ensureSchema 7 列守卫补列、drawing-1 种子（rev 7 / hash-7）、users 种子 4 行（user_id 规范列）均经 C++ 代码路径真实执行。
- **HTTP 全流程 8 步全部符合预期**：editor JSON 登录 ✓；sketchcad_user MySQL 通道登录（loginFromMySQL 规范列，返回 u-sketchcad/viewer）✓；重复创建会话 s-live-1（ON DUPLICATE 幂等路径）✓；提交待确认变更（expectedRevision=7）→ accepted ✓；同幂等键换 changeId 重提 → Conflict(4) 拦截 ✓；主客户端确认 → revision 8（仓库真实事务）✓；导出 rev 8 → 文件落盘 + export_records 行 + 审计 ✓；审计列表 4 条（submit/confirm/version/export）✓。
- **MySQL 行级断言 10/10 PASS**：users 种子 4 行；collab_sessions snake_case 行 + FK main_user_id=u-editor；drawing_versions rev 7+8；formal_geometry rev 8 = payload + hash-chg-live-2 + created_by=u-editor；drawings.current_revision=8；pending_changes confirmed + resolved_at + 四字段契约；幂等键恰 1 条；pending_layers owner 正确；audit_records ≥3；export_records source=formal_version。
- **新发现 bug 并修复——DATETIME 拒收 Z 后缀时间戳**：首轮实机运行提交链路在 `appendAudit` 失败（业务码 7，事务干净回滚，审计 0 条）。根因：`stampAudit` 产出 ISO 8601 带 Z 后缀（`2026-12-05T14:17:47Z`），MySQL DATETIME 严格模式拒收（错误 1292）；临时表探针证实 `...Z` 被拒、`T` 分隔与空格格式接受。该路径此前从未在真实库跑过（历轮 BLOCKED），属本次实机验证挖出的潜伏缺陷。修复：`MySQLCollabRepository.cpp` 新增 `toMysqlDateTime()` 在持久化边界去尾部 Z，应用于 `appendAudit.created_at` 与 `insertExportRecord.exported_at` 两处落库点；重建后 ctest 1/1 Passed，实机流程全绿。
- **读侧格式不对称（观察项，未修）**：MySQL 读回的审计/导出时间戳为空格格式 `2026-12-05 14:17:47`（DATETIME 文本表示），与内存仓库的 ISO-Z 不一致；仅展示层差异，未发现严格消费方。如需统一可在 `listAudits` 归一化（后续候选，本轮未动）。
- 证据产物：`build-backend/live-export-verify.json`（导出文件，15 字节 `{"elements":[]}`）；测试库 `sketchcad_live` 保留（含验证行；audit/drawing_versions 受触发器保护不可删，仅供复验）。
