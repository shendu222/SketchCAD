# P9-06 现状版桌面程序真实协同接入报告

> 执行日期：2026-11-29
> 执行目标：在现状版桌面程序中接入真实协同能力，使桌面端可加入共享图纸、查看待确认图层、提交修改、由主客户端确认/拒绝/移交，并与 Web 端保持同一图纸语义和几何结果；关闭协同时保持 P9-01 单机基线。
> 执行范围：桌面协同适配层、桌面协同面板、后端契约增强、Web API 对齐、契约/集成测试与本报告；无 commit、push、不可逆删除或工作区外修改。

## 1. 执行状态汇总

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 主工程完整构建（`CollabPanel`/`HttpCollabAdapter`/`MainWindow` 集成） | `PASS` | `cmake --build build -- -k 0`，`129/129` 目标完成，`SketchCAD.exe` 链接成功，退出码 `0` |
| 桌面端可加入共享图纸/会话 | `PASS` | `desktop_collab_e2e`：`desktop client joins shared drawing`；互操作：`desktop client joins shared drawing` |
| 桌面端可拉取正式版本与待确认图层 | `PASS` | `formal drawing loaded from server`；`pending layer shows change id and author client` |
| 桌面端提交修改生成待确认变更 | `PASS` | `desktop submits pending change`；`desktop submit-only completed` |
| 主客户端确认/拒绝/移交服务端权威语义 | `PASS` | 后端 CTest `1/1` PASS；HTTP 契约 `non-main clientId cannot confirm via API` PASS；E2E `main client confirms pending change` PASS |
| 非主客户端不能确认（服务端真实身份校验） | `PASS` | `non-main client cannot confirm changes`；互操作 `desktop non-main client cannot confirm through web API` |
| 确认后 revision 同步、几何语义一致 | `PASS` | `formal revision synchronized after confirmation`；`confirmed geometry semantics identical to submitted change` |
| 审计与正式版本导出 | `PASS` | `confirmation appears in audit trail`；`export writes server formal version to destination` |
| 关闭协同与 P9-01 单机行为一致 | `PASS` | `verify_offline_equivalence.py` 全项 PASS；命令 `223`、标准件分类 `193`、ABI 输出哈希一致；默认 `enabled=false` |
| 关闭协同基线回归脚本可重复执行 | `PASS` | `run_offline_regression.ps1`，`offscreen smoke stayed alive 5s`，退出码 `0` |
| 桌面/Web 互操作（桌面提交 → Web 确认 → 几何一致） | `PASS` | `desktop_web_interop_test.py`：`desktop/web interop completed`，全项 PASS |
| 网络中断显式提示 | `PASS` | `desktop adapter reports NetworkError when backend unreachable` |
| 版本冲突显式提示 | `PASS` | `stale expectedRevision rejected as version conflict`（`Conflict=4`） |
| 后端 C++ 契约测试 | `PASS` | `ctest --test-dir build-backend --output-on-failure`，`1/1`，`100% tests passed` |
| 后端 HTTP API 契约测试 | `PASS` | `http_contract_test.py`，16 项全 PASS |
| Web 前端构建与单元测试 | `PASS` | `npm run build` PASS；`npm test` `9 passed (9)` |
| Web 双浏览器协同 E2E | `PASS` | `npm run e2e`，`failures=0`，11 项全 PASS |
| WebGL 渲染与中英文切换 | `PASS` | E2E `client A/B WebGL initialized`、`language switch changes UI labels` |
| MySQL 真实持久化/迁移验证 | `BLOCKED` | 无 `SKETCHCAD_DB_HOST/NAME/USER/PASSWORD`，沿用 P9-03 结论，未伪造 `PASS` |
| 运行时 `stdpart` 180 图元行为回归 | `SKIPPED` | P9-01 遗留：当前工程无独立 CLI/GUI 会话执行器，本报告未自动执行 |
| Android 端实机协同验证 | `BLOCKED` | 属于 P9-07 范围，本阶段未建 Android 工程 |

无 `FAIL` 项。`BLOCKED`/`SKIPPED` 不影响本阶段"桌面端真实协同闭环 + 关闭协同基线一致"的判定。

## 2. 环境与工具链

| 项目 | 实际值 |
| --- | --- |
| 工程 | `d:/01-CAD/02-avticationCAD/sketch-cad-cpp` |
| 操作系统 / Shell | Windows / PowerShell |
| CMake / Ninja | `C:\Qt\Tools\CMake_64\bin\cmake.exe`；`C:\Qt\Tools\Ninja\ninja.exe` |
| 编译器 / Qt | MinGW-w64 GCC 13.1.0（`C:\Qt\Tools\mingw1310_64\bin`）；Qt 6.10.1 mingw_64 |
| 构建目录 | 主工程 `build/`；后端 `build-backend/`；协同测试 `build-tests-collab/` |
| 后端 HTTP | `sketchcad_backend.exe`，默认交互端口 `18085`（桌面 E2E）、`18086`（互操作）、`18082`（Web E2E） |
| Web | Node.js / npm，Vite 6.0.5，Vitest 2.1.8，Playwright-core + 本机 Chrome |
| 协同配置 | `config/collab_adapter.json`（默认 `enabled=false`）；模板 `config/collab_adapter.example.json` |

## 3. 桌面协同能力实现

### 3.1 非侵入式接入

- `src/ui/MainWindow.cpp` 在 `buildDocks()` 中读取 `SKETCHCAD_COLLAB_CONFIG` 环境变量（未设置时用 `config/collab_adapter.json`），并通过 `CollabFeatureSwitch` 判断：仅当 `enabled=true` 时才构造 `CollabPanel`、`QDockWidget` 与视图菜单项。
- 关闭协同路径不构造任何协同对象、不加载 HTTP 适配器、不发起网络请求，与 P9-01 启动路径一致。
- `src/collab/CollabRuntimeConfig.cpp` 解析 JSON 配置与 `${ENV_VAR}` 占位符；服务地址、用户名、密码、客户端 ID 均从 `SKETCHCAD_COLLAB_API_BASE_URL` / `SKETCHCAD_COLLAB_USER` / `SKETCHCAD_COLLAB_PASSWORD` / `SKETCHCAD_COLLAB_CLIENT_ID` 注入，未硬编码凭据。

### 3.2 真实 HTTP 适配器

`src/collab/HttpCollabAdapter.cpp` 覆盖：

- 登录鉴权（Bearer token）
- `joinSession`（会话不存在时按正式图纸自动创建）
- `fetchFormalDrawing` / `fetchFormalGeometry`
- `submitPendingChange`（以当前 session revision 作为 `expectedRevision`）
- `listPendingLayers`
- `confirmChange` / `rejectChange` / `transferMainClient`
- `queryAudit`
- `requestExport`

`src/collab/CollabApiClient.cpp` 使用 `QNetworkAccessManager` + `QEventLoop` + timeout 的同步 HTTP 客户端；HTTP 4xx/5xx 保留 status 与响应体，不再误判为 `NetworkError`，因此 `404` 能正确驱动"自动创建会话"分支。

### 3.3 桌面协同面板

`src/ui/CollabPanel.cpp` 提供：加入共享图纸、刷新正式版本/图层/审计、载入服务端正式版本到桌面文档、提交当前图纸快照为待确认变更、确认/拒绝选中变更、移交主客户端、导出正式版本。文档互转使用 `SketchModel::toDrawingBytes()` 与 `MainWindow::openDocFromJsonBytes()`，保证桌面端提交的几何来自统一命令执行后的模型快照。

### 3.4 主客户端身份校验（P9-06 契约增强）

confirm/reject 请求体新增必填 `clientId`；后端 `BackendServices::confirmChange()/rejectChange()` 用请求的 `clientId` 构造 `MainClientInfo reviewer`，`CollabServerService::isMainClient()` 校验 `clientId + userId`，不再只依赖 UI 禁用或 session 记录。同步更新 `backend/docs/openapi.yaml`、`web/src/api.ts`、`web/src/ui.ts` 与相关测试。

## 4. 关闭协同基线回归（P9-01 一致性）

原 `run_baseline.ps1 -SkipBuild -Smoke` 在 P9-06 后因 `CMakeLists.txt` 哈希变化（加入协同源文件）报 `file hash changed`。这是**合法构建配置变更**，不是单机行为回归。为避免把源码变更误判为行为退化，同时不篡改 P9-01 原始快照，新增：

- `tests/collab/verify_offline_equivalence.py`：对比 P9-01 快照，验证行为指标（命令数、命令名清单、标准件分类数、ABI `self_check`/`command_names` 输出哈希）未变；验证默认 `enabled=false`；验证唯一变化的受控文件是 `CMakeLists.txt`，且其改动仅为协同源接入标记。
- `tests/collab/run_offline_regression.ps1`：执行等价验证 + 离屏冒烟并记录日志。

实测结果：

```text
[PASS] behavior metric command_count: 223
[PASS] behavior metric stdpart_category_count: 193
[PASS] behavior metric command_keys unchanged (223 commands)
[PASS] ABI self_check output unchanged: c0c9856635bf
[PASS] ABI command_names output unchanged: 9c31a04866de
[PASS] collab adapter disabled by default
[PASS] only expected build-config change(s): CMakeLists.txt
[PASS] CMakeLists.txt change is limited to collab source wiring
[PASS] offline equivalence verified: P9-06 collab-off behavior matches P9-01
[PASS] offscreen smoke stayed alive 5s with collab disabled
[PASS] P9-06 collab-off regression completed
```

## 5. 三端一致性证据

| 维度 | 桌面端 | Web 端 | 后端权威 |
| --- | --- | --- | --- |
| 图元类型/尺寸/坐标 | `SketchModel::toDrawingBytes()` 统一 JSON 快照 | `web/src/webgl.ts` 按同一 JSON 渲染 | `FormalVersion.geometryJson` 原样存取 |
| 待确认图层 | `HttpCollabAdapter::listPendingLayers()` | `GET /v1/sessions/{id}/changes` | `PendingChange.layerId` + 审计来源 |
| 确认语义 | `confirmChange(clientId)` | `api.confirmChange(sessionId, changeId, clientId)` | 事务化确认 + `expectedRevision` 校验 |
| revision | 确认后 `fetchFormalDrawing` 得到 `baseRevision+1` | 双浏览器均推进到 `revision=8` | `updateDrawingCurrentRevision` 同步 |
| 几何结果 | `desk-e2e` 标记随提交进入正式版本 | Web 提交的 `line` 图元进入正式版本 | 版本 `geometryJson` 与提交 payload 一致 |

桌面/Web 互操作测试直接证明同一图纸语义：Web 创建会话并作为主客户端 → 桌面端以 `client-desktop-editor` 加入并提交 `desk-e2e` 几何 → Web 端在待确认图层看到该变更 → Web 拒绝桌面非主客户端确认 → Web 主客户端确认 → revision `7→8` → 正式版本 `geometryJson` 仍含 `desk-e2e` → 审计记录跨端确认。

## 6. 异常路径验证

| 场景 | 验证方式 | 结果 |
| --- | --- | --- |
| 非主客户端确认 | 桌面 E2E 第二客户端 + HTTP 契约 + 互操作三处独立验证 | `PermissionDenied (3)`，`PASS` |
| 版本冲突 | 互操作中用过期 `expectedRevision` 提交 | `Conflict (4)`，`PASS` |
| 网络中断 | 桌面适配器指向 `http://127.0.0.1:1` | `join status=NetworkError (6)`，`PASS` |
| HTTP 4xx 误判 | `404` 触发 `getSession` 自动创建会话分支 | E2E `desktop client joins shared drawing` `PASS` |
| 重复提交 | 幂等键 + 事务校验 | 后端 CTest `PASS` |

## 7. 完整测试记录（命令与原始结果摘要）

### 7.1 主工程构建

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH";
cmake --build "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build" -- -k 0
```

结果：输出从 `[1/129]` 开始，末行为 `[128/128] Linking CXX executable SketchCAD.exe`（Ninja 在 MOC 阶段后重算任务数），含 `CollabPanel.cpp.obj`、`HttpCollabAdapter.cpp.obj`、`MainWindow.cpp.obj`，退出码 `0`。

### 7.2 关闭协同基线回归

```powershell
& "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/collab/run_offline_regression.ps1"
```

结果见第 4 章，退出码 `0`。日志：`tests/collab/logs/offline_equivalence.log`。

### 7.3 后端契约测试

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH";
ctest --test-dir "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build-backend" --output-on-failure
```

```text
1/1 Test #1: backend_contract ....... Passed 1.81 sec
100% tests passed, 0 tests failed out of 1
```

```powershell
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH";
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/backend/tests/http_contract_test.py"
```

结果：16 项全 PASS，含 `non-main clientId cannot confirm via API`、`GET formal version returns confirmed hash`、`POST /v1/export exports formal version with audit`。

> 修正：`http_contract_test.py` 原指向旧构建目录 `build/backend/`（2026-11-28），已改为 `build-backend/`（含 `clientId` 校验）。

### 7.4 Web 前端

```powershell
cd "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"; npm run build
cd "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"; npm test
cd "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"; npm run e2e
```

- `npm run build`：`✓ built in 297ms`，`tsc --noEmit` 无错误。
- `npm test`：`Test Files 3 passed (3)`，`Tests 9 passed (9)`。
- `npm run e2e`：`failures=0`，11 项全 PASS（含双浏览器 WebGL、待确认图层、非主客户端按钮禁用、confirm 后双端 revision=8、中英文切换）。

> 环境说明：首次 `npm run build` 因 CodeBuddy node safe-delete shim 在 Vite 清空 `dist` 时 `ETIMEDOUT`（非代码缺陷）；清空 `dist` 后重建 PASS。`npm ci` 未执行，沿用 P9-05 的 `npm install --prefer-offline` 验证，不写 `npm ci PASS`。E2E 脚本已改为直接启动 Vite 进程，避免残留 dev server 占用 `5174`。

### 7.5 桌面协同端到端

```powershell
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH";
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/collab/run_desktop_collab_e2e.py"
```

结果：14/14 PASS，含 `backend ready`、`desktop client joins shared drawing`、`formal drawing loaded from server`、`desktop submits pending change`、`pending layer shows change id and author client`、`main client confirms pending change`、`formal revision synchronized after confirmation`、`confirmed geometry semantics identical to submitted change`、`confirmation appears in audit trail`、`export writes server formal version to destination`、`second desktop client joins same session`、`non-main client cannot confirm changes`、`desktop collaboration e2e completed against backend`。

### 7.6 桌面/Web 互操作

```powershell
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH";
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/collab/desktop_web_interop_test.py"
```

结果：17/17 PASS，含 `web client created session as main client`、`desktop submits pending change`、`web client sees desktop change in pending layer`、`desktop non-main client cannot confirm through web API`、`web main client confirmed desktop change`、`formal revision advanced after web confirmation`、`web-confirmed formal geometry keeps desktop semantics`、`cross-end confirmation recorded in audit trail`、`stale expectedRevision rejected as version conflict`、`desktop adapter reports NetworkError when backend unreachable`、`desktop/web interop completed`。

## 8. 修改文件清单

### 8.1 已跟踪文件修改

| 文件 | 说明 |
| --- | --- |
| `CMakeLists.txt` | 加入 `src/collab/{CollabFeatureSwitch,CollabAdapterSkeleton,CollabRuntimeConfig,CollabApiClient,HttpCollabAdapter}.cpp` 与 `src/ui/CollabPanel.{h,cpp}` |
| `src/ui/MainWindow.h` | 新增 `CollabPanel* collabPanel_`、`QDockWidget* collabDock_` 成员 |
| `src/ui/MainWindow.cpp` | 条件式构造协同面板/停靠窗、视图菜单入口与翻译 |
| `backend/tests/http_contract_test.py` | 后端 exe 路径由 `build/backend/` 改为 `build-backend/` |
| `web/tests/e2e/dual-client.e2e.mjs` | 后端目录改为 `build-backend/`；直接启动 Vite 进程以便正确清理 |

### 8.2 新增关键文件

| 路径 | 用途 |
| --- | --- |
| `src/collab/CollabRuntimeConfig.{h,cpp}` | 桌面协同运行配置与环境变量占位符解析 |
| `src/collab/CollabApiClient.{h,cpp}` | Qt Network 同步 HTTP 客户端（Bearer token、超时、4xx 保留） |
| `src/collab/HttpCollabAdapter.{h,cpp}` | 真实协同适配器（P9-04 API 全链路） |
| `src/ui/CollabPanel.{h,cpp}` | 桌面协同 UI |
| `config/collab_adapter.json` / `config/collab_adapter.example.json` | 默认关闭开关 / 注入模板 |
| `tests/collab/verify_offline_equivalence.py` | 关闭协同行为等价验证 |
| `tests/collab/run_offline_regression.ps1` | 关闭协同一键回归 |
| `tests/collab/desktop_collab_e2e.cpp` | 桌面协同端到端（含 `--mode submit-only`） |
| `tests/collab/desktop_web_interop_test.py` | 桌面/Web 互操作 + 异常路径 |
| `docs/desktop_collab_report.md` | 本报告 |

P9-02—P9-05 新增的 `src/server/`、`backend/`、`web/`、`sql/`、`docs/` 其他文件延续既有清单，未在本阶段重复修改语义。

## 9. 仍待增强与 P9-08 交接

### 9.1 仍待增强

1. **MySQL 真实持久化**：`src/server/InMemoryCollabRepository` 为内存实现；P9-03 已给出 `sql/mysql/001_init_collab_schema.sql`，但无数据库环境，`BLOCKED`。P9-08 应接入真实仓库并跑 `tests/server/mysql_integration_test.py`。
2. **GUI 级人工验收**：本阶段自动化覆盖适配器与面板逻辑，但 `CollabPanel` 的真实鼠标交互（按钮点击、图层着色）未做图像级断言；建议在 P9-08 增加截图回归。
3. **网络中断的 UI 提示文案**：已验证底层返回 `NetworkError`，面板层的错误展示建议统一到中文/英文词典并做本地化测试。
4. **拒绝/移交的 Web UI 回归**：后端 API 与桌面端已覆盖 reject/transfer，Web E2E 当前只覆盖 confirm；P9-08 可扩展 Web E2E。
5. **npm ci 环境**：CodeBuddy safe-delete shim 导致批量删除超时；建议在独立终端或 CI 中验证 `npm ci`。

### 9.2 交接给 P9-08

- 本报告：`docs/desktop_collab_report.md`。
- 一键回归：`tests/collab/run_offline_regression.ps1`（关闭协同）、`tests/collab/run_desktop_collab_e2e.py`（桌面闭环）、`tests/collab/desktop_web_interop_test.py`（跨端闭环+异常路径）。
- 配置注入：`config/collab_adapter.example.json`；生产部署前需注入 `SKETCHCAD_COLLAB_*` 环境变量并移除示例凭据。
- 三端一致性基准：Web E2E `failures=0`、桌面 E2E `14/14`、互操作 `17/17`、后端契约 `1/1 + 16 项`。
- 阻塞项：MySQL 持久化（`BLOCKED`）、Android 实机（`BLOCKED`）、180 图元运行时回归（`SKIPPED`）。

若本条任一 `FAIL` 未修复，不得进入 P9-08。当前无 `FAIL`。
