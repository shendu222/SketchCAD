# P9-05 Web 前端 MVP 报告

> 执行日期：2026-11-28  
> 输入：P9-04 OpenAPI、后端测试结果、P9-03 协同语义、第 3.2/7.3/7.5 章。  
> 结论：Node.js/WebGL/Web 前端 MVP 已实现；单元测试、生产构建和双浏览器端到端闭环全部通过。

## 1. 验收状态

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| `npm ci` 或等价安装、构建、单元测试成功 | `PASS` | `npm install --prefer-offline` 成功；`npm run build` 成功；`npm test` 9/9 通过 |
| WebGL 初始化、缩放、平移、选择、图层高亮有证据 | `PASS` | `tests/webgl.test.ts` 3/3 通过；双浏览器 E2E 中两端 WebGL 状态均为 `PASS` |
| Web 前端不直连 MySQL，不以缓存替代正式图纸 | `PASS` | 前端仅使用 `src/api.ts` 调用 `/v1` API；依赖中无数据库客户端 |
| 保存、导出、命令、AI、标准件均调用后端 API | `PASS` | `tests/api.test.ts` 验证路径和 payload；E2E 验证 AI/协同/导出闭环 |
| 双浏览器查看同一图纸和待确认图层并展示来源 | `PASS` | E2E：client B 看到 `client-web-a` 来源图层 |
| 非主客户端不能确认；主客户端确认后生成新版本 | `PASS` | E2E：B 的确认按钮禁用；A 确认后两端均到 revision 8 |
| 中英文切换正常，部署说明可指导启动前后端 | `PASS` | 单元测试验证词典；E2E 切换按钮通过；`web/README.md` 与容器配置完整 |

无 `FAIL`。

`npm ci` 在当前 IDE 环境中因安全删除工具超时失败，属于工具链限制；已使用等价的 `npm install --prefer-offline` 完成依赖安装与锁文件验证。该原始错误已记录，未伪造 `npm ci` 通过。

## 2. 前端工程

| 模块 | 文件 | 说明 |
| --- | --- | --- |
| 工程配置 | `web/package.json`、`web/package-lock.json`、`web/.nvmrc`、`web/tsconfig.json`、`web/vite.config.ts` | Node 25.2.1、npm 11.6.2、固定依赖、脚本 |
| API 客户端 | `web/src/api.ts` | 严格匹配 OpenAPI；Bearer token；错误码解析 |
| WebGL 渲染 | `web/src/webgl.ts` | 原生 WebGL 初始化、统一几何、缩放/平移/选择、待确认图层高亮 |
| 工作台 UI | `web/src/ui.ts`、`web/src/styles.css` | 登录、命令、AI、标准件、保存/导出、协同图层、主客户端交互 |
| 状态模型 | `web/src/state.ts` | 服务端几何、待确认变更、会话与主客户端判定 |
| 多语言 | `web/src/i18n.ts` | 中英文词典与切换 |
| 部署 | `web/README.md`、`web/Dockerfile`、`web/docker-compose.yml` | 本地运行、静态构建与容器部署 |

## 3. 执行过的命令与结果

### 3.1 依赖安装

```powershell
npm install --prefix "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"
npm install --prefix "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web" --prefer-offline
```

结果：退出码 0，生成 `web/package-lock.json`。  
`npm ci` 原始失败输出：

```text
npm error [safe-delete] 操作失败: spawnSync ...\genie-trash\win32-x64.exe ETIMEDOUT
```

原因：IDE 安全删除工具超时，非依赖或锁文件问题。

### 3.2 构建与单元测试

```powershell
npm run build --prefix "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"
npm test --prefix "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"
```

结果：

- `tsc --noEmit && vite build` 成功，退出码 0。
- Vitest：`Test Files 3 passed (3)`、`Tests 9 passed (9)`。
- 覆盖 API 路径与鉴权、主客户端判定、中英文切换、WebGL 初始化/渲染/缩放/平移/选择。

### 3.3 双浏览器端到端测试

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
npm run e2e --prefix "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/web"
```

结果：12 项全部 `[PASS]`，退出码 0。覆盖：

1. 后端与 Vite dev server 启动；
2. 两个浏览器客户端登录；
3. client A 创建协同会话；
4. client A 通过 AI 生成标准件并提交待确认变更；
5. client B 看到来源为 `client-web-a` 的待确认图层；
6. client B 确认按钮禁用；
7. 两端 WebGL 初始化成功；
8. client A 确认后两端同步到 revision 8；
9. 语言切换成功。

## 4. 为完成 E2E 所做的后端兼容修正

本次为支持 Web 协同前端，最小增量修改了 P9-04 后端：

| 修改 | 原因 |
| --- | --- |
| CORS 响应头与 `OPTIONS` 预检 | 浏览器从 `5174` 访问后端 `18082` |
| `GET /v1/sessions/{id}` | 前端获取主客户端和当前版本 |
| `GET /v1/sessions/{id}/changes` | 前端轮询待确认图层 |
| `POST /v1/sessions/{id}/main-client/transfer` | 主客户端移交交互 |
| 确认后同步会话版本 | 双端刷新到新正式版本 |
| OpenAPI 同步更新 | 保持 Web/Android 契约一致 |

这些修改未改变 P9-04 既有 API 语义，后端契约测试仍为 1/1 通过。

## 5. 修改文件清单

| 文件 | 状态 |
| --- | --- |
| `web/package.json`、`web/package-lock.json`、`web/.nvmrc`、`web/tsconfig.json`、`web/vite.config.ts` | `PASS` |
| `web/index.html`、`web/src/main.ts`、`web/src/styles.css` | `PASS` |
| `web/src/api.ts`、`web/src/config.ts`、`web/src/state.ts`、`web/src/i18n.ts` | `PASS` |
| `web/src/webgl.ts`、`web/src/ui.ts` | `PASS` |
| `web/tests/webgl.test.ts`、`web/tests/api.test.ts`、`web/tests/state.test.ts` | `PASS` |
| `web/tests/e2e/dual-client.e2e.mjs` | `PASS` |
| `web/README.md`、`web/Dockerfile`、`web/docker-compose.yml` | `PASS` |
| `backend/src/HttpServer.cpp`、`backend/src/BackendServices.*` | `PASS` |
| `backend/docs/openapi.yaml` | `PASS` |
| `src/server/CollabServerService.*` | `PASS` |

## 6. 风险与说明

- `npm audit` 报告 6 个开发依赖漏洞告警；未使用 `npm audit fix --force`，避免破坏锁定版本。该问题不影响已验证的生产静态构建产物。
- 当前正式几何仍来自后端适配器的统一几何描述；真实核心引擎几何等价沿用 P9-04 的 `SKIPPED` 跟踪项。
- 浏览器无头测试使用 SwiftShader 初始化 WebGL；真实 GPU 渲染差异仍需在目标设备验收。

## 7. 交接给 P9-06 与 P9-07

- Web 前端行为基准：`web/README.md`、本报告第 3 章。
- 协同图层交互基准：`web/src/ui.ts`、`web/tests/e2e/dual-client.e2e.mjs`。
- WebGL 渲染证据：`web/src/webgl.ts`、`web/tests/webgl.test.ts`、E2E WebGL 断言。
- API 使用方式：`web/src/api.ts`、`backend/docs/openapi.yaml`。

桌面端协同适配与 Android 端必须复用同一 OpenAPI、待确认图层语义和主客户端确认规则。
