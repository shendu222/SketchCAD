# M7 WebGL 渲染（12 类图元 + 协同可见性）— 工作记录

> 任务：让 Web 端直接消费服务端（core）生成的世界坐标几何，覆盖 12 类图元；
> 待确认图层渲染其真实 `payloadJson` 几何；补齐协同可见性渲染入口；
> 视图操作（平移 / 缩放 / 框选 / 适配窗口 / 真实几何拾取）与 PC 语义对齐。
> 项目根目录：`d:/01-CAD/02-avticationCAD/sketch-cad-cpp`

---

## 1. PC ↔ WebGL 资产映射

PC 端的绘制路径是 `src/ui/GraphicsView.cpp` + `src/ui/ElementPath.cpp`（`QPainterPath`）。
Web 端只有 WebGL `LINES`，没有路径概念。二者原本各自推导几何，是「同一图元在 PC 与 Web 上
尺寸/位置不一致」的根源。M7 把**几何语义的唯一出口下沉到 `sketchcad_core`**：

| PC 资产 | PC 侧实现 | Web 侧实现 | 语义权威（本次新增/复用） |
| --- | --- | --- | --- |
| 直线 | `ElementPath::buildPath(Line)` | `render.kind=line` → 端点对 `a/b` | `src/core/RenderGeometry.cpp` `buildLine` |
| 圆 | `buildPath(Circle)`（`addEllipse`） | `render.kind=circle` → `center/radius` | `buildCircle` |
| 圆弧 | `buildPath(Arc)`（`arcSweepDeg` 归一） | `render.kind=arc` → `center/radius/startDeg/sweepDeg` | `buildArc`（`geo::arcSweepDeg`，`RenderGeometry.cpp:91`） |
| 矩形 | `buildPath(Rectangle)` | `render.kind=rectangle` → 4 角点 | `buildRectangle` |
| 多边形 | `buildPath(Polygon)` | `render.kind=polygon` → 点列 + `closed` | `buildPolygon`（`Element::polyClosed()`） |
| 折线 | `buildPath(Polyline)`（直线段/圆弧段/拟合/样条化） | `render.kind=polyline` → 服务端已采样点列 | `buildPolyline`（`geo::samplePolylineFit/samplePolylineSpline/samplePolyline`，`RenderGeometry.cpp:129-133`） |
| 样条 | `buildPath(Spline)`（7 种子类型） | `render.kind=spline` → 服务端已采样点列 | `buildSpline`（`spline::sampleParabola/sampleHyperbola/sampleParabola4P/sampleParabolaFD` + `geo::sampleSpline`，`RenderGeometry.cpp:147-166`） |
| 椭圆 | `buildPath(Ellipse)`（局部系 + 旋转） | `render.kind=ellipse` → `center/radiusX/radiusY/rotationDeg` | `buildEllipse` |
| 文本 | `paintText` | `render.kind=text` → `text/origin/heightMm/widthMm/frame` | `buildText`（`TextMetrics::elementBoundsMm`，`RenderGeometry.cpp:197`） |
| 尺寸标注 | `paintDimension`（`dim::build`） | `render.kind=dimension` → `extLines/dimLines/arcPoly/arrows/label` | `buildDimension`（`dim::build` + `model->dimStyleFor`，`RenderGeometry.cpp:211`） |
| 剖面区域 | `paintHatch`（`Section::generateHatchLines`） | `render.kind=section` → `points/holes/hatchLines` | `buildSection`（`hatchRegionFromElement` + `generateHatchLines`，`RenderGeometry.cpp:243-250`） |
| 块引用 | `paintBlockRef`（`model_->expandBlockRef`） | `render.kind=blockReference` → `children[]`（递归） | `buildBlockReference`（`SketchModel::expandBlockRef`，`RenderGeometry.cpp:264`） |

关键工程约束与对应处置：

- `src/ui/ElementPath.cpp` 属于 `sketchcad_gui`，而后端只链接 `sketchcad_core`
  （`backend/CMakeLists.txt`：`target_link_libraries(sketchcad_backend_core PUBLIC Qt6::Core sketchcad_core)`；
  根 `CMakeLists.txt:263` 的 `if(NOT SKETCHCAD_CORE_ONLY)` 才会编 UI 库）。
  因此服务端**无法**复用 `ElementPath`，必须在 core 层新建语义出口 `src/core/RenderGeometry.{h,cpp}`
  （已加入根 `CMakeLists.txt` 的 `CORE_SOURCES`，桌面与后端共用同一份实现）。
- JSON 契约：`src/core/RenderGeometry.h` 的注释块 + `render::toJson`（`RenderGeometry.cpp`），
  与前端 `web/src/state.ts` 的 `RenderParams` 逐字段对应。
- **`schemaVersion=2`**：`CoreEngineAdapter.cpp` 与 `GeometryCommandAdapter.cpp` 的几何输出均提升到 2；
  每个 `render` 除语义参数外，还直接携带服务端生成的 `polylines`（已离散折线）、
  `labels`（已度量标签）与 `bounds`（真实几何世界包围盒）。语义参数保留用于命中判定与旧载荷兼容。
- `buildParams` 在语义解析后调用 `augment`（`RenderGeometry.cpp`）统一补齐折线/标签/包围盒；
  块引用先递归补齐子图元，再由父级收集其权威折线。
- 下发点：`backend/src/CoreEngineAdapter.cpp` 对**每个图元**插入 `render` 对象：
  `item.insert("render", render::toJson(render::buildParams(element, &impl_->model)))`。
  前端因此只做「服务端折线 → WebGL 线段」的机械转换，不再决定采样段数、不再推导任何几何语义。

---

## 2. 元素覆盖与顶点策略

前端顶点生成集中在 `web/src/webgl.ts` 的两个纯函数（可单测、无 GL 依赖）：

- `renderPolylines(params)`（`webgl.ts:224`）：`RenderParams` → 折线集合（世界坐标）。
  **schemaVersion=2 优先消费服务端 `params.polylines`**（圆的 128 段、圆弧 3°/段、椭圆 128 段
  全部在 core 离散完毕）；下表的参数分支仅作为旧载荷（schemaVersion=1）的兼容路径保留。
- `segmentsFromPolylines(polys, dashed, dashWorld)`（`webgl.ts:342`）：折线集合 → WebGL 顶点数组。
- `elementBounds()` 优先使用服务端 `render.bounds`（圆/椭圆为解析包围盒，文本含 9 点对齐与旋转展开），
  取景与框选因此与 PC 的几何范围同源。

| kind | 服务端给出的语义 | 前端顶点策略（v1 兼容路径；v2 直接用服务端折线） | 顶点数 |
| --- | --- | --- | --- |
| `line` | `a/b` | 单段 | 4 浮点 |
| `circle` | `center/radius` | 128 段闭合折线 | 512 浮点 |
| `arc` | `center/radius/startDeg/sweepDeg`（扫掠已归一） | `ceil(|sweep|/3°)+1` 点开放折线 | 随扫掠 |
| `rectangle` | 4 角点 | 闭合折线 | 16 浮点 |
| `polygon` | 点列 + `closed` | 闭合/开放折线 | 随点数 |
| `polyline` | 服务端采样点列 | 折线 | 随点数 |
| `spline` | 服务端采样点列 | 折线 | 随点数 |
| `ellipse` | `center/radiusX/radiusY/rotationDeg` | 128 段闭合折线（局部系旋转） | 512 浮点 |
| `text` | `text/origin/heightMm/widthMm/frame` | 外框 4 点闭合折线 | 16 浮点 |
| `dimension` | `extLines/dimLines/arcPoly/arrows/label` | 界线段、尺寸线段、弧折线、箭头三角轮廓、数字外框 | 分项累加 |
| `section` | `points/holes/hatchLines` | 外环 + 内孔闭合折线 + 剖面线段 | 分项累加 |
| `blockReference` | `children[]` | 递归展开各子图元折线 | 分项累加 |

约束落实：

- **前端不推导标准件参数**：标准件（`stdpart`）参数解析在 core（`StdPartCatalog` 等），
  后端下发的已是展开后的图元 + `render`，前端不再二次解析型号/规格。
- **前端不做尺寸换算**：标注数值 `value = measured / drawingScale` 由 `dim::build` 在服务端算好，
  前端只拿到 `label.text` 与 `label.origin/rotationDeg/heightMm/widthMm`，永远不接触绘图比例。
- **无 `render` 参数即不渲染**：`committedPolylines`（`webgl.ts:695`）在缺少 `element.render` 时返回空，
  前端不会退回「按 type 猜几何」的旧路径（单测 `web/tests/drawing_pipeline.test.ts`
  的 “does not derive geometry on the frontend when the server render payload is absent” 钉住该行为）。
  已知边界：本次改动之前落库的历史正式版本（`geometryJson` 里没有 `render` 字段）在 Web 端不绘制；
  服务端任何一次命令执行都会重新生成带 `render` 的几何（`backend/src/CoreEngineAdapter.cpp:174-176`），
  种子版本为空图元（`backend/src/BackendServices.cpp` 的 `{"elements":[]}`），因此新建/确认链路不受影响。

---

## 3. 待确认图层：为什么从「占位斜杠」改为真实几何

改造前（`web/src/webgl.ts` 旧 `positions()`）：每个待确认图层只 push 一条
`shift = 0.3*(index+1)` 偏移的 2 点斜杠 —— 纯占位，既不反映作者画了什么，也无法核对。

改造后直接渲染真实几何，理由有代码依据：

1. **待确认载荷就是将来的正式版本**：`src/server/CollabServerService.cpp:141`
   `nextVersion.geometryJson = change.payloadJson;` —— 确认变更时，正式版本的 `geometryJson`
   直接取待确认变更的 `payloadJson`。因此渲染 `payloadJson` 里的真实几何，
   得到的画面与确认后的正式版本**逐点一致**，不需要「先占位、后跳变」。
2. **载荷里已经有服务端语义**：`backend/src/CoreEngineAdapter.cpp:174-176` 逐图元下发 `render`，
   前端提交待确认变更时提交的是 `JSON.stringify(store.state.geometry)`（`web/src/ui.ts` `submitPending`），
   其中天然包含 `render`，因此待确认图层与正式版本用的是同一份参数、同一套顶点生成代码。
3. **配色与线型区分「未确认」**：同一 `authorClientId` 恒定得到同一颜色
   （`layerColor`，`webgl.ts:114`，`clientHash` 稳定哈希），不同作者异色；
   待确认图层统一使用虚线线型（`segmentsFromPolylines` 的 `dashed=true`，
   虚实长度按屏幕像素恒定 6px/4px，缩放时不随世界尺度拉伸）。
4. **高亮严格隔离到层**：`highlightLayer(layerId)`（`webgl.ts:762`）只把被悬停那一层的绘制色
   换成白色高亮色，其余图层保持各自作者色不变（单测
   “悬停高亮只影响被高亮的那一层，其余图层颜色不变” 记录了两次 `uniform4f` 的颜色序列）。

---

## 4. 协同可见性渲染入口

`web/src/webgl.ts` 新增/保留的入口与 `WebGLRenderState` 字段：

| 入口 | 作用 | 状态字段 |
| --- | --- | --- |
| `setGeometry` | 正式版本图元 | `elementCount` |
| `setLayers` | 待确认图层（真实 `payloadJson` 几何） | `layerCount` |
| `setPreview` | 本地绘制中的临时图元（橡皮筋） | `previewCount` |
| `setLocalDraft` | 本地绘制中并已向协同端发布的临时图元 | `localDraftCount` |
| `setRemoteCursors` | 远端光标（十字，屏幕像素恒定尺寸） | `remoteCursorCount` |
| `setRemoteSelections` | 远端选中集（按图元 id 命中真实几何高亮） | `remoteSelectionCount` |
| `setRemoteDrafts` | 远端正在绘制的临时图元 | `remoteDraftCount` |
| `setPresence` | 一次性灌入 presence（光标/选中/草稿） | 以上三项 |
| `setMarquee` | 框选橡皮筋 | — |

接线位置：`web/src/ui.ts` 的 `render()` 统一调用
`renderer.setGeometry / setLayers / setPreview / setLocalDraft / setPresence`；
待确认列表的 `mouseenter/mouseleave` 调用 `renderer.highlightLayer(change.layerId)` / `highlightLayer(null)`。

视图操作与 PC 对齐（PC 参照：`src/ui/GraphicsView.h:145` `worldTol()`、
`src/ui/GraphicsView.h:230` `PICK_TOL_PX = 8.0`、`src/ui/GraphicsView.cpp:1040-1052` `fitWorldRect`）：

- **拾取容差**：`worldTolerance(px)`（`webgl.ts:669`）= `px / pixelsPerWorldUnit()`，
  与 PC 的 `PICK_TOL_PX / zoom` 同一换算；`web/src/interaction.ts` 新增 `toleranceWorld`
  字段接收它（原先用「像素 ÷ scale」的近似换算，已移除）。
- **真实几何距离拾取**：`pick()`（`webgl.ts:704`）走 `distanceToRenderParams`：
  圆按解析式 `|d-r|`，圆弧按角度区间判定（区间外取两端点距离），其余按折线离散距离。
- **框选**：`boxSelect()`（`webgl.ts:725`）按「几何包围盒与选框相交」判定，
  与 PC 的 `r.intersects(elementBoundsForIndex(...))` 同规则；左键拖拽出选框、右键/中键拖拽平移。
- **适配窗口**：`fitToScreen()`（`webgl.ts:808`）取景范围 = 正式版本图元 ∪ 待确认图层，
  缩放按 `min(vw/w, vh/h)` 并限幅 `0.05~500` px/mm，与 PC `fitWorldRect`（margin=1.0）一致。
- **缩放锚点**：`zoomAtNdc()`（`webgl.ts:632`）以光标位置为锚点，与 PC 滚轮缩放一致；
  `zoom()` 的限幅同样换算到 PC 的 px/mm 区间。

---

## 5. 修改文件清单

服务端 / 核心：

- `src/core/RenderGeometry.h`（新增）：12 类渲染语义分类、`Params`/`Label`/`Arrow`/`Polyline`/`Bounds` 结构、JSON 契约注释。
- `src/core/RenderGeometry.cpp`（新增）：`buildParams` 分派 + `augment`（折线/标签/包围盒补齐）+ `toJson` 序列化，
  曲线离散（圆/椭圆 128 段、圆弧 3°/段）与标注/剖面/块/文字语义全部复用 core 既有模块。
- `CMakeLists.txt`：`CORE_SOURCES` 新增 `src/core/RenderGeometry.cpp`。
- `backend/src/CoreEngineAdapter.cpp`：几何输出提升到 `schemaVersion=2`，逐图元下发 `render`。
- `backend/src/GeometryCommandAdapter.cpp`：`schemaVersion` 同步提升到 2（保持一致）。

前端：

- `web/src/state.ts`：新增 `RenderParams`/`RenderKind`/`RenderArrow`/`RenderLabel`/
  `RenderPolyline`/`RenderBounds`/`GeometryPoint`，`GeometryElement` 增加 `render` 字段；
  v2 的 `polylines`/`labels`/`bounds` 与 v1 语义参数并存。
- `web/src/webgl.ts`：重写渲染核心 —— `renderPolylines`/`previewPolylines`/`segmentsFromPolylines`/
  `polylinesBounds`/`distanceToPolylines`/`distanceToRenderParams`/`layerColor` 纯函数，
  新增协同渲染入口、图层配色与虚线、图层隔离高亮、真实几何拾取与框选、PC 语义的缩放/适配窗口。
- `web/src/ui.ts`：接线新渲染入口；`context()` 改用 `renderer.worldTolerance(8)`；
  `nearestGrip` 改用世界单位容差；`worldPoint` 统一走 `renderer.worldFromNdc`；
  左键拖拽改为框选（`setMarquee` + `boxSelect` + `selectMany`），右键/中键平移，滚轮以光标为锚点缩放。
- `web/src/interaction.ts`：`InteractionContext` 新增 `toleranceWorld`（世界单位容差入口）。

测试：

- `web/tests/fakeGL.ts`（新增）：共享的 WebGL 假实现（含 `uniform4f` 颜色记录）与渲染器桩 `createStubRenderer()`。
- `web/tests/webgl_render.test.ts`（重写）：12 类顶点生成、schemaVersion=2 服务端折线与包围盒优先、
  无 `render` 不渲染、待确认图层真实几何与配色、图层隔离高亮、虚线线型、真实几何距离拾取与框选。
- `web/tests/webgl.test.ts`：改为消费服务端 `render` 参数；补充协同状态计数用例。
- `web/tests/drawing_pipeline.test.ts`：改为消费服务端 `render` 参数，并补「缺失 render 不推导」用例。
- `web/tests/commands.test.ts`、`command_line.test.ts`、`conflict.test.ts`、`menu_ui.test.ts`、
  `ui_permissions.test.ts`：渲染器桩统一换成 `createStubRenderer()`（覆盖新增渲染入口）。
- `web/tests/e2e/dual-client.e2e.mjs`：新增三客户端「同一正式版本」断言
  （revision 一致、正式版本图元清单逐字一致、正式版本与待确认载荷均带服务端 `render` 参数、
  渲染器待确认图层计数与待确认变更数一致）。

文档：

- `docs/ai_worklog/M7_webgl_rendering.md`（新增）：本文件。

> 说明：工作区中 `.gitignore` 的 `**/build-*/` 规则变更属于上一任务遗留，未包含在 M7 范围内。

---

## 6. 测试命令与结果

```bash
# 核心 + 后端构建（新增 core 源文件后）
cmake --build build-backend --target sketchcad_backend -j 4
# 退出码 0；RenderGeometry.cpp 编译通过，sketchcad_backend.exe 链接成功

ctest --test-dir build-backend --output-on-failure
# 退出码 0；1/1 Passed（backend_contract）

# 桌面构建未被破坏（同一份 core 源文件）
cmake --build build -j 4
# 退出码 0；sketchcad_core / sketchcad_gui / SketchCAD.exe 全部链接成功

# 前端类型检查 + 生产构建
cd web && npm run build
# 退出码 0；tsc --noEmit 无错误；vite build 输出 dist/assets/index-*.js 84.36 kB（gzip 29.27 kB）

# 前端单元测试
cd web && npm test
# 退出码 0；14 个测试文件 / 102 项全部 PASS
# 注：偶发出现 vitest 自身写临时缓存文件的 EPERM（堆栈无应用帧，路径在 %TEMP%\...\web\<hash>），
#     属环境级临时目录占用，与本次改动无关；重跑即恢复。

# 三客户端 E2E
cd web && npm run e2e
# 退出码 0；failures=0
#   [PASS] three clients are on the same official revision (11/11/11)
#   [PASS] three clients render the identical official-version element list
#   [PASS] official version elements carry server-side render params (...)
#   [PASS] pending layer payload carries server-side render params (...)
#   [PASS] renderer tracks one layer per pending change (4/4)
```

观测到的偶发项（与本次改动无关，均已定位到环境/既有代码路径）：

- `npm test` 偶发报 `EPERM: operation not permitted, open '%TEMP%\...\web\<hash>'`（Vitest 自身写临时缓存文件，
  堆栈无应用帧），该次运行会少收 1~2 个测试文件并以退出码 1 结束；重跑即 14 文件 / 102 项全 PASS。
- `npm run e2e` 偶发在**既有**的 save/export 段落超时（`waitForStatus(pageA, 'synced')`，
  `dual-client.e2e.mjs:373`），该段落与 M7 新增断言无关；原样重跑 failures=0。

后端冒烟（验证 `schemaVersion=2` 与权威折线/包围盒真实下发，端口 18098）：

```bash
curl -s -X POST http://127.0.0.1:18098/v1/commands/execute \
  -H "Content-Type: application/json" -H "Authorization: Bearer $TOKEN" \
  -d '{"command":"circle 0,0 5","confirmed":false}'
# 返回：geometry.schemaVersion = 2
# 元素 render.kind = "circle"，keys = [bounds, center, kind, labels, polylines, radius, valid]
# render.polylines = 1 条闭合折线、128 个点
# render.bounds = {"minX":-5,"minY":-5,"maxX":5,"maxY":5}
# render.labels = []
```

---

## 7. 像素差异边界

**允许的差异（仅像素级）**：

- 圆/椭圆：PC 用 `QPainterPath::addEllipse` 画精确曲线；Web 消费服务端在 core 统一离散的
  128 段折线（`schemaVersion=2` 的 `render.polylines`），弦高误差上限 `r·(1−cos(π/128)) ≈ 0.03%·r`。
  段数由服务端决定，前端不再有独立的采样约定。
- 圆弧：PC 用 `arcTo` 精确弧，服务端按 3°/段离散后下发，最大弦高误差 `r·(1−cos(1.5°)) ≈ 0.03%·r`。
- 文本与标注数字：WebGL 不做字形栅格化，绘制的是服务端度量的外框
  （`TextMetrics::elementBoundsMm` 与 `dim::Geom` 的字高/字宽）；
  文字内容、字高、字宽、旋转角均以参数透传，位置与尺寸与 PC 同源。
- 尺寸箭头：PC 为实心三角，Web 以 3 边折线轮廓表示（位置、方向、长度、宽度同源）。
- 虚线：PC 用 cosmetic 虚线笔；Web 在 CPU 侧按屏幕像素恒定（实 6px / 空 4px）切分，
  因此缩放时虚线节奏与 PC 的屏幕恒定观感一致，但相位起点可能不同。
- 待确认图层：新增的作者配色与虚线是 Web 端的协同区分手段，PC 无对应概念。

**不允许的差异（必须完全一致）**：

- 图元语义与尺寸：由 `src/core/RenderGeometry.cpp` 的服务端解析保证，
  前端不得推导圆弧扫掠、样条采样、折线弧段、标注比例、剖面线、块引用展开或文本外框。
- 图层归属：图元的 `layerId` 与作者归属由服务端负载携带，Web 只按层分组与配色，
  不合并、不重排、不改写归属。
- 视图操作语义：拾取容差（8 屏幕像素换算到世界单位）、框选判定（包围盒相交）、
  适配窗口的缩放限幅（0.05~500 px/mm）与取景范围，与 PC 同规则；
  允许的只是缩放锚点与浮点精度带来的亚像素差别。

---

## 8. 第二轮闭合验证（2026-12-03）

> 背景：任务重放时逐项复核 M7 要求是否闭合。结论：**全部要求已实现，无新增差距**；
> 本轮补记一处首轮未显式列出的渲染边界（§8.3），并刷新验收数字（§8.2）。
> ⑥ 中的「14 文件 / 102 项」「JS 84.36 kB」为首轮快照，其后 M4/M5/M6 演进已扩大测试面。

### 8.1 任务要求逐项复核（代码证据行号）

| 任务要求 | 复核结论 | 证据 |
| --- | --- | --- |
| 12 类图元（线/圆/圆弧/矩形/多边形/样条/椭圆/折线/文本/尺寸标注/剖面区域/块引用） | ✅ 三方一致 | core `RenderGeometry.h:57-60` `Kind` 枚举恰 12 值；`RenderGeometry.cpp:342-355` 分派 12 个 `build*`；前端 `state.ts` `RenderKind` 与 `webgl.ts:75-77` `CadElementKind` 同 12 值；`renderPolylines`（`webgl.ts:227-306`）12 分支全覆盖（schemaVersion=2 优先消费服务端 `polylines`） |
| 几何一律来自服务端统一数据，前端不推导 | ✅ | `renderPolylines` 无 `render`/`valid=false` 即返回空（`webgl.ts:228`）；测试「没有服务端 render 参数的图元不产生顶点」（`webgl_render.test.ts:248`） |
| 待确认图层渲染真实 payloadJson 几何 + authorClientId 稳定配色 + 虚线 | ✅ | `webgl.ts` `pendingLayerElements`/`layerInfoFor`（L826-851）解析 payload；`layerColor`（L117-123）`clientHash` 稳定哈希；`segmentsFromPolylines(dashed=true)` 屏幕像素恒定 6/4px 虚线；测试「不再是占位斜杠 / 同作者同色 / 虚线线型」（`webgl_render.test.ts:288-354`） |
| hover/选中高亮只作用于对应图层 | ✅ | `highlightLayer`（`webgl.ts:804-807`）；测试「悬停高亮只影响被高亮的那一层，其余图层颜色不变」（L315-330，断言两次 `uniform4f` 颜色序列） |
| 远端光标/远端选中/正在绘制临时图元入口与状态字段 | ✅ | `setRemoteCursors/setRemoteSelections/setRemoteDrafts/setPresence`（`webgl.ts:641-688`）；`WebGLRenderState` 对应 `remoteCursorCount/remoteSelectionCount/remoteDraftCount/localDraftCount`（L30-34） |
| 视图操作（平移/缩放/框选/适配/拾取）与 PC 语义一致 | ✅ | `pan/zoom/zoomAtNdc/fitToScreen/pick/boxSelect`（`webgl.ts:659-801`）；拾取容差 8px（`PICK_TOL_PX`，PC `GraphicsView.h:230`）、框选包围盒相交、适配限幅 0.05~500 px/mm（PC `fitWorldRect`）；测试「真实几何拾取与框选（PC 语义）」（`webgl_render.test.ts:357+`） |
| Vitest：12 类顶点 + 待确认层真实几何与配色 | ✅ | `webgl_render.test.ts` 5 个 describe / 21 项（12 类顶点 13 项 + schemaVersion=2 4 项 + 不推导 1 项 + 待确认层 4 项 + 拾取框选 3 项） |
| E2E：三客户端同一正式版本画面 | ✅ | `dual-client.e2e.mjs`：L276 同 revision、L279 同元素清单、L282 正式版本 render 参数、L303 待确认载荷 render 参数、L305 渲染器层计数（本轮实测 4/4） |

### 8.2 本轮验收实测（2026-12-03）

| 命令 | 结果 |
| --- | --- |
| `cd web && npm test` | **17 文件 / 155 项全 PASS**（exit 0；首轮快照为 14 文件 / 102 项，其后 M4/M5/M6 扩大测试面） |
| `cd web && npm run build` | **通过**（exit 0；tsc 无错误；JS 106.75 kB / gzip 36.09 kB、CSS 5.67 kB） |
| E2E（`node tests/e2e/dual-client.e2e.mjs`，PATH 含 Qt6 bin） | **failures=0**，三客户端核心断言全部 PASS：`three clients are on the same official revision (11/11/11)`、`three clients render the identical official-version element list`、`official version elements carry server-side render params`、`pending layer payload carries server-side render params`、`renderer tracks one layer per pending change (4/4)` |

### 8.3 首轮未显式列出的渲染边界（本轮补记）

PC `ElementType` 实为 **20 值**（`src/core/Element.h:13`）：任务所指「12 类图元」是 core 的 12 类**渲染语义**（`Kind` 枚举），二者映射关系：

- **14 个 ElementType 值 → 12 类渲染语义**（`RenderGeometry.cpp:342-355`）：`Text/MText → text`、`Hatch/Boundary → section`，其余一对一；
- **6 个 ElementType 值无渲染语义**（`RenderGeometry.cpp:356-360` `default` 分支显式 `valid=false`）：`Constraint`（约束本身无几何）、`Xline`、`Table`、`Point`、`MLeader`、`Fcf`。前端 `renderPolylines` 对 `valid=false` 返回空（`webgl.ts:228`），即**不渲染**。
- 其中 **Xline（构造线）在 PC 有真实绘制**（`GraphicsView::paintOne` + 视图边界裁剪 `xlineClipToRect`），但 core 未提供其 render 语义——Web 端不渲染 Xline 是**有意边界**（遵循「几何只来自服务端统一数据，前端不推导」约束），不是遗漏。后续若需 Web 覆盖 Xline，应在 core `buildParams` 增加其渲染语义（按视图裁剪属视图态语义，需另议契约），再经既有 `renderPolylines` 通道自动生效。
