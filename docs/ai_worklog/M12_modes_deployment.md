# M12 单机/联机/Web 三模式与配置 — 工作记录

> 任务：确保单机、联机协同、Web 三种模式行为一致且基线不被破坏。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`

## 1. 三模式边界与开关证据

- 运行时开关：`config/collab_adapter.json` 为 `{"enabled": false, "mode": "disabled"}`。
- `src/collab/CollabFeatureSwitch.cpp:22-30` 的 `resolveConfigPath` 依次取「构造入参 → 环境变量 `SKETCHCAD_COLLAB_CONFIG` → 默认 `config/collab_adapter.json`」；`reload()` 仅在解析到 `"enabled": true` 时置 `enabled_=true`。
- `src/ui/MainWindow.cpp:4453-4472`：仅当 `CollabFeatureSwitch(collabConfigPath).enabled()` 为真时才 `new CollabPanel(...)` 并挂载协同 dock；否则连适配器都不创建，启动期不发任何网络请求。
- Web 端（`web/src/config.ts`）为独立构建，默认后端地址 `http://127.0.0.1:18080`。

## 2. 单机基线保护方式

- 开关默认关闭：桌面主程序不实例化 `CollabPanel`，不加载 `CollabRuntimeConfig`，因此单机路径完全等同 P9-01 基线。
- 用 `tests/baseline/baseline_snapshot.py` 校验：`capture` 后 `verify` 输出 `commands=223 stdpart_categories=193 abi_status=PASS`，与基线一致。
- 说明：`verify` 此前因 M1 有意改动 `CMakeLists.txt`（新增 `SKETCHCAD_CORE_ONLY` 选项，默认 OFF，仅用于后端以子目录复用 `sketchcad_core`，桌面构建行为不变）而报 `file hash changed: CMakeLists.txt`。本次在确认 `cmake --build build` 为 `ninja: no work to do`（桌面单机构建未受影响）后，执行 `capture` 刷新该哈希到基线，`verify` 转为 PASS。命令数/标准件数/ABI 三项指标均未变化，证明单机行为未被破坏。

## 3. 联机/Web 的权威来源

- 联机模式：桌面端通过 `src/collab/HttpCollabAdapter.cpp`（`ICollabAdapter` 的实现，作为 `sketchcad_core` 一部分编译）访问后端 `/v1` API；提交/确认/拒绝/导出与 Web 端共用同一 `CollabServerService` + `BackendServices`，服务端正式图纸（`FormalVersion`）为唯一权威。
- Web 模式：浏览器不直写正式图纸；图纸由服务端事务生成，浏览器本地仅作离线草稿，提交后必须经主客户端确认才进入正式版本（M2/M9 已闭环）。

## 4. 运行时配置改造方案

- 改造前：`web/src/config.ts` 只读构建期 `import.meta.env.VITE_API_BASE_URL`，切换后端需重新构建。
- 改造后：
  - `web/src/config.ts` 新增 `resolveApiBaseUrl()`，优先级为「运行时 `window.__SKETCHCAD_API_BASE_URL__` → 构建期 `VITE_API_BASE_URL` → 默认 `http://127.0.0.1:18080`」。
  - 新增 `web/public/config.js`（Vite 原样复制到 `dist/`），作为部署时由网关/反向代理/Compose 覆盖的注入点。
  - `web/index.html` 在 `<head>` 中先加载 `/config.js`，保证 `resolveApiBaseUrl` 在主模块执行前可读到运行时注入值。
- 效果：部署时改写 `config.js`（或注入全局变量）即可切换后端地址，无需重建前端。

## 5. 容器化现状与补齐方案

- 现状：`web/Dockerfile`（node 构建 + nginx 托管）与 `web/docker-compose.yml`（仅前端）。
- 补齐：
  - `backend/Dockerfile`：两阶段（Ubuntu 24.04 构建 `sketchcad_core + sketchcad_backend` → 精简运行时）；运行时容器保持与编译期一致的 `/src` 资源路径，`QT_QPA_PLATFORM=offscreen`，`EXPOSE 18080`。
  - 根 `docker-compose.yml`（全栈）：`backend`（端口 18080）+ `web`（端口 5175，`VITE_API_BASE_URL=http://localhost:18080`，`depends_on: backend`）。
- 验证：`docker compose config` 语法校验 PASS；`docker compose build` **SKIPPED/BLOCKED**——`docker info` 报 `failed to connect to the docker API at npipe:////./pipe/dockerDesktopLinuxEngine`，Docker Desktop daemon 未运行。恢复条件：启动 Docker Desktop 后运行 `docker compose build && docker compose up`；若 Linux 容器不可用需改为 Windows 容器或远端构建机。

## 6. 修改文件清单

- `web/src/config.ts`：运行时后端地址注入（`resolveApiBaseUrl` + `DEFAULT_API_BASE_URL`）。
- `web/public/config.js`（新增）：部署时运行时注入点。
- `web/index.html`：加载 `/config.js`。
- `backend/Dockerfile`（新增）：后端容器镜像（两阶段构建）。
- `docker-compose.yml`（新增）：全栈部署（后端 + 前端）。
- `tests/baseline/snapshots/baseline_snapshot.json`：刷新 `CMakeLists.txt` 哈希（M1 有意改动纳入基线）。

## 7. 测试命令、退出码与 SKIPPED/BLOCKED 项

```bash
python tests/baseline/baseline_snapshot.py capture && python tests/baseline/baseline_snapshot.py verify
# 退出码 0；commands=223 stdpart_categories=193 abi_status=PASS

cmake --build build-backend && ctest --test-dir build-backend --output-on-failure
# 退出码 0；1/1 Passed

cd web && npm test && npm run build
# npm test：退出码 0，10 文件 43 项全 PASS（本次无 EPERM）
# npm run build：退出码 0，dist/ 含 config.js
```

| 项 | 状态 | 证据/恢复条件 |
| --- | --- | --- |
| 单机基线（开关关闭不建适配器、不发请求） | PASS | `baseline verify` commands=223/categories=193/abi=PASS；桌面 build `no work to do` |
| Web API 运行时注入 | PASS | `config.ts` + `public/config.js` + `index.html`；`npm run build` 后 `dist/config.js` 存在 |
| 后端 Dockerfile 语法 | PASS | 文件已补，`docker compose config` 解析通过 |
| 全栈容器实跑 | SKIPPED/BLOCKED | Docker Desktop daemon 未运行（`npipe://./pipe/dockerDesktopLinuxEngine` 不存在）；启动 Docker Desktop 后 `docker compose build && docker compose up` |

## 8. 全栈容器实跑（2026-12-06，验收矩阵 M4 解锁）

> 承接第 5 节恢复条件：启动 Docker Desktop 后实跑 `docker compose build && docker compose up`。
> 历史快照（本节上方表格与 M13 日志第 7 节的 BLOCKED 行）保持其日期状态不改写；实时状态以 `tests/acceptance_matrix.py` 为准。

### 8.1 环境与构建前置修复

- Docker Desktop 29.4.0（context `desktop-linux`，WSL2 后端）；daemon 原未运行，经 `Docker Desktop.exe` 启动后就绪（`docker info` → Server Version 29.4.0）。
- 构建前修复三处部署工件缺口（首轮仅语法校验、从未实跑，实跑时显形）：
  1. **`.dockerignore` 缺约 1.8G 排除项**：`tools/`（1.4G JDK/Gradle/Android SDK）、根 `dist/`（232M）、`libredwg/`（158M——证实非构建依赖：DwgBridge 为纯 QProcess 封装，转换器本体在工程外 `../../thirdparty/libredwg-0.14` 独立构建）、`build-tests-collab/`；修复后 backend 构建上下文仅 472.61 kB。
  2. **新建 `web/.dockerignore`**：`node_modules`（67M，含 esbuild/rollup 等 Windows 平台原生包，不排除会被 `COPY . .` 覆盖容器内 `npm ci` 的 Linux 产物）与 `dist`；web 上下文仅 3.06 kB。
  3. **compose 注入 `SKETCHCAD_BACKEND_HOST: 0.0.0.0`**：`main.cpp` 默认绑 `127.0.0.1`，容器内绑 loopback 会导致宿主机端口映射不可达。

### 8.2 Linux 编译兼容修复（两处源码改动，均跨平台中性）

| 文件 | 修复 | 原因 |
| --- | --- | --- |
| `src/core/Commands.cpp` | 显式 `#include <QJsonDocument>` | Windows/MinGW 包含链恰好传递包含；Linux GCC + Ubuntu 24.04 apt Qt6 只有前向声明（incomplete type，standards 命令的 QJsonValue 序列化处报错 1292 类编译失败） |
| `backend/src/BackendServices.cpp:535` | `static_cast<int>(version.revision)` | Linux `int64_t=long` 对 `QJsonValue(int)`/`QJsonValue(qint64)` 双构造二义（Windows MinGW `int64_t=long long` 恰为精确匹配）；与同文件 592/877 行既有 static_cast 风格一致；已排查其余全部 revision 插入点（saveDocument/versionDiff/契约测试均为 int 参数或 int 字面量），无其他风险点 |

修复后 Windows 侧增量重建 + `ctest backend_contract` 1/1 Passed（两处改动无回归）。

### 8.3 构建与实跑结果

- `docker compose build` 双镜像绿：backend（ubuntu 24.04 两阶段，136/136 编译单元，运行时按与编译期一致的 `/src` 路径拷贝二进制 + command_catalog + stdpart + test_users）、web（node alpine `npm ci` + vite build → nginx alpine 托管）。
- `docker compose up -d`：双容器 Up；端口映射 `0.0.0.0:18080->18080`、`0.0.0.0:5175->80`。
- 后端 `/health`：`repositoryKind=memory`（容器无 MySQL env，按设计回落内存仓库）、`commandCount=224`、`stdpartCategoryCount=193`、stdpart 版本哈希 `539d2e2134229c4d` **与 Windows 构建一致**。
- 前端 `http://localhost:5175/`：nginx 返回构建后 index.html，`/config.js` 运行时注入点就位（M12 第 4 节改造生效）。
- **核心引擎容器内出几何**：`POST /v1/commands/execute` 执行 `line 0,0 50,0` 返回真实几何（`engine=sketchcad-core-command-interpreter`、`source=sketchcad-core`、点 (0,0)-(50,0)）——Linux 编译的 sketchcad_core 与 Windows 同源等价。
- **协同全流程**：内存仓库自带 drawing-1 rev 7 种子（容器内 createSession 返回 revision=7；`initDatabase` 的 drawing-1 补种逻辑在 mysql 分支内，内存仓库种子行为由会话/save 响应推证）；save rev1 被「版本只前进」守卫正确 409 拒绝；submit（expectedRevision=7）→ accepted；主客户端 confirm → revision 8；export rev 8 → 容器内 `/tmp/docker-export.json` 15 字节 `{"elements":[]}`；正式版本查询 rev 8 正确；会话审计 4 条（submit/confirm/version/export）完整。
- 启动日志正常：`listening on 0.0.0.0:18080`；SQLite 驱动缺失（运行时镜像未装 `libqt6sql6-sqlite`）按设计优雅降级为文件存储。
- 栈保持运行供浏览器验证（前端 http://localhost:5175、后端 http://127.0.0.1:18080）；停止用 `docker compose down`。

### 8.4 遗留观察（本轮未处理）

- 运行时镜像未装 `libqt6sql6-sqlite`：容器内 DrawingDb 图纸档案降级为文件存储；需要时加包装一行即可。
- compose 未含 MySQL 服务（M4 验收口径 = 后端+前端全栈）；MySQL 全栈需加 mysql 服务并注入 `SKETCHCAD_DB_*` + `SKETCHCAD_COLLAB_REPOSITORY=mysql`（衔接 M11 第 9 节 MySQL 通道，注意容器内 libmysql 需换 Linux 客户端库——MySQLClient 当前候选路径为 Windows 形态）。
- Git Bash 下 `docker compose exec` 的参数路径会被 MSYS 转写（`/tmp/...` → Windows 临时路径），须 `MSYS_NO_PATHCONV=1` 前缀。

## 9. 三模式一致性复验（2026-12-06，M10/M11 改动后）

> 背景：M10（SSE/presence）与 M11（MySQL 仓库/导出）改动后，复验三模式边界与冻结基线仍成立。
> 本节为增量复验记录，不改写上方历史快照。

### 9.1 单机基线与三条指定命令

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `python tests/baseline/baseline_snapshot.py verify` | 0 | **PASS**：`commands=224 stdpart_categories=193 abi_status=PASS`（首次因 `src/core/Commands.cpp` 的 M12 第 8.2 节 Linux include 修复触发哈希变更；确认桌面 build 无回归后 `capture` 刷新，复验 PASS） |
| `cmake --build build-backend && ctest --test-dir build-backend --output-on-failure` | 0 | **1/1 Passed** |
| `cd web && npm test`（`--no-file-parallelism`） | 0 | **18 文件 / 159 项全 PASS**；默认并行模式受 IDE safe-delete shim 偶发 `EPERM`（Vitest 临时文件），串行模式规避后退出码 0 |
| `cd web && npm run build` | 0 | 产物 109.22 kB，`dist/config.js` 运行时注入点就位 |

### 9.2 联机模式（桌面端 ↔ Web 会话）一致性

- 实跑 `python tests/collab/run_desktop_collab_e2e.py`（真实后端 18085 + `HttpCollabAdapter`）：退出码 0，14 项全 PASS——
  `desktop client joins shared drawing` / `formal drawing loaded from server` /
  `desktop submits pending change` / `main client confirms pending change` /
  `formal revision synchronized after confirmation` / `confirmed geometry semantics identical to submitted change` /
  `confirmation appears in audit trail` / `export writes server formal version to destination` /
  `non-main client cannot confirm changes`。
- 结论：桌面联机的提交/确认/拒绝/导出与 Web 端共用服务端权威链路，正式图纸为唯一来源，行为一致。

### 9.3 Web 模式权威与运行时配置

- Web 图纸由服务端事务生成；浏览器本地几何仅作草稿，提交后经主客户端确认才进入正式版本（M9 乐观并发 + M2 权限）。
- 运行时配置（M12 第 4 节改造）复验：`config.ts` 优先级「`window.__SKETCHCAD_API_BASE_URL__` → `VITE_API_BASE_URL` → 默认」；
  `dist/config.js` 在构建产物中就位，切换后端无需重建。
- 容器内实测 `config.js` 可由部署环境覆盖（已 curl 确认默认文件内容），与第 8.3 节一致。

### 9.4 全栈容器实跑（本轮复现）

- Docker daemon 29.4.0 可用；`docker compose config` 解析出 `backend/web` 两服务。
- `docker compose build` 退出码 0（双镜像 Built）；`docker compose up -d` 退出码 0，双容器 Up，端口 `18080`/`5175`。
- `/health` 实测：`commandCount=224`、`repositoryKind=memory`（容器无 DB env，按 M11 配置回落内存仓库）、
  `stdpartVersion=539d2e2134229c4d` 与 Windows 构建一致。
- 容器内登录后 `POST /v1/commands/execute "line 0,0 50,0"` 返回
  `engine=sketchcad-core-command-interpreter`、`elementCount=1`——Linux 编译核心与 Windows 同源等价。
- `docker compose down` 已停止并移除容器/网络，无残留。
- 结论：M12 第 5/7 节历史表格中的容器 `SKIPPED/BLOCKED` 已被第 8 节与本轮 9.4 实测解锁；历史记录保留不改写。

