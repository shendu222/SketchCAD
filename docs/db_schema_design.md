# P9-03 服务端权威数据模型设计

> 执行日期：2026-11-28  
> 输入：`docs/capability_boundary.md`、`docs/adapter_contract.md`、`docs/prompt_entry_map.md`、第 4.4 章、第 7.1—7.5 章、现有数据库配置入口。  
> 结果：完成 MySQL Schema、可重复迁移脚本、服务端事务化确认/拒绝/导出服务和本地契约测试；真实 MySQL 集成测试因凭据缺失标记 `BLOCKED`。

## 1. 执行状态汇总

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 迁移脚本可在当前环境重复执行，退出码为 0 | `BLOCKED` | MySQL 服务存在但 `SKETCHCAD_DB_HOST/NAME/USER/PASSWORD` 未配置；未伪造通过 |
| 正式图纸、待确认变更、图层、用户、主客户端、审计和导出记录均可持久化查询 | `BLOCKED` | Schema 与迁移脚本已定义；真实数据库持久化查询需凭据后执行 `tests/server/mysql_integration_test.py` |
| 非主客户端无法将待确认变更合并进正式图纸 | `PASS` | `server_contract_test`：`non-main client cannot confirm`、`formal revision unchanged` |
| 主客户端确认后生成新版本，拒绝后不进入正式图纸但保留审计 | `PASS` | `server_contract_test`：确认生成 revision 8；拒绝不改变 revision 9；审计断言通过 |
| 重复提交因幂等约束不会产生重复变更 | `PASS` | `server_contract_test`：重复 idempotency key 被拒绝且未持久化 |
| 导出文件只来自服务端正式版本，并包含版本和审计记录 | `PASS` | `server_contract_test`：导出文件内容等于正式版本 `geometryJson`；导出记录与审计断言通过 |
| 源码中无硬编码数据库凭据 | `PASS` | 配置模板仅含 `${SKETCHCAD_DB_*}` 占位符；服务端源码无凭据常量；检索无明文密码 |

无 `FAIL`。`BLOCKED` 项由环境凭据缺失导致，不是实现失败。

## 2. 数据库配置与凭据

- 配置模板：`config/db_server.example.json`。
- 凭据来源：仅通过环境变量注入：
  - `SKETCHCAD_DB_HOST`
  - `SKETCHCAD_DB_PORT`（可选，默认 `3306`）
  - `SKETCHCAD_DB_NAME`
  - `SKETCHCAD_DB_USER`
  - `SKETCHCAD_DB_PASSWORD`
- 源码、SQL、配置模板均未包含真实账号或密码。
- 现有桌面端配置入口 `src/ui/DbConfigDialog.cpp` 与 `src/core/DrawingDb.cpp` 未改动，避免破坏 P9-01 基线。

## 3. 数据模型

迁移脚本：`sql/mysql/001_init_collab_schema.sql`。  
全部表使用 `CREATE TABLE IF NOT EXISTS`，迁移记录使用 `INSERT IGNORE`，不使用 `DROP` 或 `DELETE`，可安全重复执行。

| 表 | 用途 | 关键约束 |
| --- | --- | --- |
| `schema_migrations` | 记录已应用迁移版本 | `version` 主键 |
| `users` | 用户身份 | `user_id` 主键 |
| `drawings` | 图纸元数据与当前版本 | `drawing_id` 主键，`current_revision` |
| `drawing_versions` | 正式版本元数据 | `UNIQUE(drawing_id, revision)`，外键到 `drawings` |
| `formal_geometry` | 统一几何数据 | `UNIQUE(drawing_id, revision)`，外键到版本表 |
| `collab_sessions` | 协同会话与主客户端 | 外键到图纸和用户 |
| `session_members` | 会话成员、角色和客户端 | 主键 `(session_id, user_id, client_id)` |
| `pending_layers` | 用户/客户端专属待确认图层 | 外键到会话和用户 |
| `pending_changes` | 待确认变更 | `UNIQUE(session_id, idempotency_key)`，`status`，外键到会话/图层/用户 |
| `audit_records` | 确认、拒绝、移交、导出、版本审计 | `idx_audit_session_time`、`idx_audit_target` |
| `export_records` | 正式版本导出记录 | 外键到 `(drawing_id, revision)`，记录 `content_hash` |
| `stdpart_template_versions` | 标准件模板版本 | 主键 `(template_id, version)` |

静态校验结果：`create_table_count=12`、`missing=[]`、`status=PASS`。

## 4. 服务端服务层

### 4.1 新增代码

| 文件 | 职责 |
| --- | --- |
| `src/server/CollabServerTypes.h` | 服务端正式版本、待确认变更记录、导出记录类型 |
| `src/server/ICollabRepository.h` | 抽象仓库接口，显式暴露事务、版本、待确认、审计和导出操作 |
| `src/server/InMemoryCollabRepository.h/.cpp` | 本地假仓库，用于事务、幂等和审计契约测试 |
| `src/server/CollabServerService.h/.cpp` | 服务端确认/拒绝/冲突/幂等/导出业务逻辑 |

### 4.2 业务规则

1. **正式图纸写入**
   - 正式版本只能通过 `CollabServerService::confirmChange()` 在事务内创建。
   - 新版本基于服务端当前版本 `current.revision + 1`，写入 `drawing_versions` 和 `formal_geometry`，并更新 `drawings.current_revision`。

2. **待确认变更**
   - `submitChange()` 校验用户身份、幂等键和 `expectedRevision`。
   - 重复 `session_id + idempotency_key` 被拒绝，不产生第二条待确认记录。
   - 待确认变更与正式版本分离存储。

3. **主客户端确认**
   - `confirmChange()` 要求 `reviewer.clientId` 与 `reviewer.userId` 同时匹配会话主客户端。
   - 事务内再次检查服务端当前版本；若与 `expectedRevision` 不一致，回滚并返回 `Conflict`，阻止静默覆盖。

4. **拒绝**
   - `rejectChange()` 同样要求主客户端权限。
   - 拒绝仅更新待确认状态并追加审计，不创建正式版本。

5. **导出**
   - `exportFormalVersion()` 只按指定 `drawingId + revision` 读取正式版本。
   - 导出文件内容写入 `version.geometryJson`。
   - 导出记录保存版本号和 `contentHash`，并追加 `AuditAction::Export` 审计。

## 5. 测试与结果

### 5.1 本地服务端契约测试

测试工程：`tests/server/CMakeLists.txt`  
测试代码：`tests/server/server_contract_test.cpp`  
构建目录：`build/server_contract`

命令：

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/server" -B "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/server_contract" -G Ninja -DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
& "C:\Qt\Tools\Ninja\ninja.exe" -C "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/server_contract"
& "C:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/server_contract" --output-on-failure
```

结果：

- `ctest`：`100% tests passed, 0 tests failed out of 1`。
- 逐项断言：27 项全部 `[PASS]`。
- 覆盖：幂等、权限、事务提交/回滚、版本冲突、拒绝、审计、正式版本导出文件内容。
- 不依赖真实网络或数据库。

### 5.2 MySQL 集成测试

测试脚本：`tests/server/mysql_integration_test.py`

当前执行结果：

```text
[BLOCKED] missing database credentials: SKETCHCAD_DB_HOST, SKETCHCAD_DB_NAME, SKETCHCAD_DB_USER, SKETCHCAD_DB_PASSWORD
exit=2
```

脚本会在凭据齐全时执行迁移两次、检查 12 张表存在并检查迁移记录；当前环境未注入凭据，因此未执行真实数据库集成，不计为 `PASS`。

## 6. 本次修改文件清单

| 文件 | 类型 | 状态 |
| --- | --- | --- |
| `docs/db_schema_design.md` | 新增设计文档 | `PASS` |
| `sql/mysql/001_init_collab_schema.sql` | 新增迁移脚本 | `PASS`（静态校验） |
| `config/db_server.example.json` | 新增配置模板 | `PASS` |
| `src/server/CollabServerTypes.h` | 新增服务端类型 | `PASS` |
| `src/server/ICollabRepository.h` | 新增仓库接口 | `PASS` |
| `src/server/InMemoryCollabRepository.h/.cpp` | 新增测试仓库 | `PASS` |
| `src/server/CollabServerService.h/.cpp` | 新增服务端业务服务 | `PASS` |
| `tests/server/CMakeLists.txt` | 新增独立测试工程 | `PASS` |
| `tests/server/server_contract_test.cpp` | 新增服务端契约测试 | `PASS` |
| `tests/server/mysql_integration_test.py` | 新增 MySQL 集成测试 | `BLOCKED`（凭据缺失） |
| `src/collab/CollabTypes.h` | 增加 `NotFound` 状态，向后兼容 | `PASS` |

未修改主工程 `CMakeLists.txt`，未修改既有桌面业务源码，未提交或推送代码。

## 7. 异常与交接

- MySQL 服务存在但未配置凭据：按提示词要求标记 `BLOCKED`，未硬编码凭据、未猜测密码。
- 版本冲突：服务端以当前版本为准回滚并拒绝，不静默覆盖。
- 迁移失败或凭据补齐后集成失败：应保留原始错误输出并修复，不得删除既有数据。

交接给 `P9-04`：

- `docs/db_schema_design.md`
- `sql/mysql/001_init_collab_schema.sql`
- `config/db_server.example.json`
- `src/server/`
- `tests/server/`

P9-04 必须复用上述数据模型、服务语义和 API 边界，不得重新设计冲突的正式图纸、待确认图层或审计语义。
