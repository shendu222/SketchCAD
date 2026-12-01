# Web 端绘图功能修复报告

> 日期：2026-11-30
> 目标：分析 Web 端无法绘图的原因，复用单机版绘图语义并封装为 Web 可调用 API，验证浏览器可正常渲染。

## 1. 根因分析

Web 端“无法绘图”不是单一问题，而是三处断点叠加：

1. **后端几何是占位数据**：`backend/src/CoreEngineAdapter.cpp` 的 `StubCoreEngineAdapter::execute()` 只返回
   `{"type":"command-result","specification":"line 0,0 10,0"}`，没有任何坐标。API 调用成功但前端拿不到可绘制的几何。
2. **WebGL 渲染器不使用几何坐标**：`web/src/webgl.ts` 原 `positions()` 按 `(index % 5) * 60` 生成假想矩形网格，
   完全忽略 `geometry.elements` 的坐标；即使后端给真实坐标也画不出来。
3. **交互与缩放范围不匹配**：`scale` 默认为 0.04 且上限 0.25，而后端坐标量级为 0—10；画布无 pointer/wheel 事件，
   无法选择与平移，用户主观上认为“画不了”。

## 2. 修复方案与复用边界

- **复用单机版绘图语义**：新增 `backend/src/GeometryCommandAdapter.{h,cpp}`，按桌面 `src/core/Commands.cpp` 中
  `LineCommand`/`CircleCommand`/矩形与 `stdpart` 的图元语义解析命令参数，输出统一几何 JSON
  （`schemaVersion=1`，`engine=core-element-adapter`），图元带 `points[]` 或 `radius` + 边界框、`layerId`。
- **封装为 Web 可调用 API**：保持 `POST /v1/commands/execute` 不变（无需新增端点），`geometry` 字段从占位升级为真实几何。
  - 输入：`{"command":"line 0,0 10,0","confirmed":false}`
  - 输出：`{"status":"ok","geometry":{"schemaVersion":1,"elements":[{"type":"line","points":[{"x":0,"y":0},{"x":10,"y":0}],"layerId":"layer-line",...}]}}`
- **WebGL 真实渲染**：`positions()` 改为消费 `points[]`/`radius`，线/矩形按点连线、圆按 48 段采样；
  `scale` 默认 0.12、范围 0.01—2.0；`pick()` 用点到线段距离命中；`ui.ts` 增加 pointerdown/move/up 与 wheel 事件实现选择、平移、缩放。
- **状态类型扩展**：`web/src/state.ts` 的 `GeometryElement` 增加 `points/radius/x1/y1/x2/y2/layerId`，与后端几何字段一一对应。

## 3. 调用方式（Web 前端）

```ts
const api = new ApiClient('http://127.0.0.1:18080', token);
const result = await api.executeCommand('line 0,0 10,0');
renderer.setGeometry(result.geometry as GeometryData);  // WebGL 按真实坐标绘制
```

支持命令：`line x1,y1 x2,y2`、`circle cx,cy r`、`rect x1,y1 x2,y2`、`stdpart <参数>`；未知命令回落为 `command-result` 线段。

## 4. 验证结果

| 项目 | 状态 | 证据 |
| --- | --- | --- |
| 后端构建 | PASS | `cmake --build build-backend` exit=0，`GeometryCommandAdapter.cpp.obj` 编译链接 |
| API 真实几何探测 | PASS | `line 0,0 10,0` 返回 `points:[{x:0,y:0},{x:10,y:0}]`；`circle 5,5 3` 返回 `radius:3,x1:2,x2:8` |
| Web 构建 | PASS | `npm run build` exit=0，`✓ built in 245ms` |
| Web 单元测试 | PASS | 7 文件 / 25 项；新增 `drawing_pipeline.test.ts` 2 项验证 API 几何→WebGL 顶点 `[0,0,10,0]` 与圆采样 48 段 |
| Web 双浏览器 E2E | PASS | `npm run e2e` `failures=0`，11 项全通过 |
| 后端 CTest | PASS | `1/1 Passed`，`100% tests passed` |

## 5. 与单机版一致性

- 图元类型与坐标：直接采用桌面 `ElementType`（Line/Circle/Rect/stdpart）与 `pts` 控制点语义，几何单位为 mm。
- 图层归属：`layerId` 与桌面/Web/Android 协同图层一致，待确认图层仍显示来源客户端。
- 渲染差异：仅允许像素级差异（桌面 Qt 绘制 vs WebGL 线段），不改变图元语义、尺寸、坐标。
- 交互行为：Web 现支持选择（点击命中）、平移（拖拽）、缩放（滚轮），与桌面视图交互语义一致。

## 6. 修改文件清单

- `backend/src/GeometryCommandAdapter.h`、`backend/src/GeometryCommandAdapter.cpp`（新增）
- `backend/src/BackendServices.h`（替换适配器类型）
- `backend/CMakeLists.txt`（纳入新源文件）
- `web/src/webgl.ts`（真实坐标渲染、命中检测、缩放范围）
- `web/src/state.ts`（几何字段扩展）
- `web/src/ui.ts`（画布交互事件）
- `web/tests/webgl.test.ts`、`web/tests/drawing_pipeline.test.ts`（新增/更新）
