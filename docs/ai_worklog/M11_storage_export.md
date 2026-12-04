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
