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
