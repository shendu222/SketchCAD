# SketchCAD Web MVP

P9-05 前端工程：Node.js + TypeScript + Vite + 原生 WebGL，所有正式数据操作通过 P9-04 `/v1` API 完成。

## 运行环境

- Node.js：`25.2.1`（见 `.nvmrc` 与 `package.json engines`）
- npm：`11.6.2`
- 浏览器：Chrome/Edge，支持 WebGL
- 后端：P9-04 `sketchcad_backend.exe`，默认 `http://127.0.0.1:18080`

## 安装与运行

```powershell
npm ci
npm run dev
```

设置后端地址：

```powershell
$env:VITE_API_BASE_URL = "http://127.0.0.1:18080"
npm run dev
```

## 构建与测试

```powershell
npm run build
npm test
npm run e2e
```

- `npm run build`：TypeScript 类型检查 + Vite 生产构建。
- `npm test`：Vitest 单元测试，覆盖 API 客户端、状态/多语言、WebGL 渲染状态。
- `npm run e2e`：启动本地后端与 Vite dev server，使用两个 Chrome 上下文验证完整协同闭环。

## 前端结构

- `src/api.ts`：严格匹配 OpenAPI 的服务端 API 客户端。
- `src/webgl.ts`：原生 WebGL 画布，支持初始化、缩放、平移、选择、统一几何渲染和图层高亮。
- `src/ui.ts`：工作台、命令面板、AI 面板、标准件参数面板、协同图层与主客户端交互。
- `src/state.ts`：服务端几何、待确认图层、会话与角色状态。
- `src/i18n.ts`：中英文界面词典。
- `tests/e2e/dual-client.e2e.mjs`：双浏览器端到端测试。

## 部署

静态构建产物位于 `web/dist/`，可由任意静态服务器托管。示例：

```powershell
npm run build
npm run preview
```

容器化示例见 `web/Dockerfile` 与 `web/docker-compose.yml`。容器中的 `VITE_RUNTIME_API_BASE_URL` 仅用于生成运行说明；当前前端 API 地址在构建时由 `VITE_API_BASE_URL` 写入。

## 已知说明

- 开发依赖审计显示 6 个漏洞告警，均来自开发/测试依赖；未执行 `npm audit fix --force`，避免破坏锁定版本。
- 当前几何数据来自后端适配器的统一几何描述；真实核心引擎几何等价仍由后端 P9-04 的 `SKIPPED` 项跟踪。
