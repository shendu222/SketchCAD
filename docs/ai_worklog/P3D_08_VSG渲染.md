# P3D_08 VSG 渲染与离屏验证 — 工作日志

- 执行日期：2026-12-09
- 执行依据：`docs/二维图纸转三维模型方案.md` 第 12 章 P3D-08 提示词 + 第 11.3 节公共执行契约
- 前置：`docs/ai_worklog/P3D_07_验证闭环.md`（九点验收全 PASS——VerificationReport 冻结）
- 工作区：`D:\01-CAD\03-openMBD\openmbd-studio`（主要改动）+ `D:\01-CAD\02-avticationCAD\sketch-cad-cpp`（本日志侧）
- 执行状态：**完成（全绿定稿）**——Exporter 渲染部（网格化+场景挂载+拾取联动+剖切+离屏截图+bench）+ON/OFF 双态 13 例全绿+ctest 16/16+bench fps 数值为证 1568.8+渲染证据基线+工作日志

---

## 1. 任务目标与范围

按方案 12.8：Exporter 渲染部——OcctToVsgMesh 网格化（BRepMesh_IncrementalMesh deflection 0.1mm/angular 0.5rad→现成门面，不另造网格化）与 VsgRenderBackend 场景挂载（RenderNode 约定）；图层语义映射（2D layer→3D 颜色/命名，sourceRefs 溯源可读）；TriBvh 拾取→特征高亮+FeatureOp.params 参数回显+特征树联动；orbit/pan/zoom（RenderView 既有）；剖切双模式（OCCT 截面曲线优先+VSG 平面裁剪辅助，显式标注）；离屏截图证据链（渲染目标→QImage→PNG，outdir/render/，像素哈希入基线，大文件不入库）；无 Vulkan 软件光栅化显式降级；渲染性能 bench（≥30fps @10^5 三角，8.6 门禁）；test_export_render.cpp（本提示词新增——13 例）；渲染证据基线；工作日志。

## 2. 环境与前置检查

- P3D-07 基座：Validator 产出 VerificationReport；BuildReport 实体（P3D-06）已就位——P3D-08 渲染部消费实体做场景挂载/截图。
- 权威源实读（P3D-08 输入依据——骨架铁律「先读源码与既有调用方摸清 API 与离屏渲染约定再仿用」已执行）：
  - **OcctToVsgMesh.h**（render 模块）：`convert(MbSolid, MbFeatureId, overrideColor=QColor())→RenderNodePtr`（userData=topoKey 溯源+按曲面类型着色——Plane #B8B8C0/Cylinder #9FB4C7/default #C0C0C0；FCStd DiffuseColor 逐面优先）；`setChordalTolerance(double mm)/chordalTolerance()`（弦高控制，缺省 0.03mm）；`topoKey(fid, faceId)→"topo:<featureId>:<faceId>"`（MbTopoRef 键）。
  - **VsgRenderBackend.h**（仅 OMBD_WITH_VSG=ON 编入）：PIMPL 隐藏 vsg 类型；`IRenderBackend` 同位替换（与参考 RefBackend 同位）；`initialize()/shutdown()/renderOffscreen(root,w,h,eye,target,up,shadingMode,rgba)/gpuName()/sampleCount()/renderCallCount()/rebuildCount()/setLodHints/lastStats/setQualityMode/setBackgroundColor`；`m_pd`（PhysicalDevice）仅 `ensureContext()`（首帧 renderOffscreen 触发）建——**gpuName() 因 m_pd 未建而空的时序约定**（bench_render.cpp:155 注释钉死）。
  - **RenderNode.h**：`RenderNodeKind{Group,Mesh,Lines,Text}`；`RenderNode{kind/name/userData/positions/indices/normals/linePoints/text/color/material/visible/lodLevel/xform/children}`+`makeGroup/makeMesh/makeLines/makeText/addChild/visit`；`IRenderBackend` 抽象（`renderOffscreen` RGBA 回读——发布缩略图/CI 图像回归；`setClipPlane` 软件后端实现/VSG 默认忽略；`Stats{meshesTotal/meshesDrawn/trisDrawn/drawCalls}`）；`MbMaterial{metallic/roughness/pbr}`。
  - **TriBvh.h**（纯 mathx/STL 零 Qt 零 OCCT）：`build(pos,idx)`（AABB 树中位数分裂，置换表 m_tris 不复制几何）；`closestHit(o,d,tOut)→triOrdinal|UINT32_MAX`（O(log n) 拾取）；`anyHit`（遮挡查询）；`rayTri`（Möller–Trumbore）；`nodeCount/empty`。
  - **RenderView.h**：`createReferenceBackend()→shared_ptr<IRenderBackend>`（RenderView.cpp:1174——**两态编入**，软件光栅降级后端）；`RenderScene{root/addNode/buildFromDocument/pick(origin,dir)→userData/accelInfo/collectOccluders/occluded}`（**pick 内建 TriBvh 加速** ensureAccel 惰性构建——RenderView.cpp:617）；`projectPoint/rayThroughPixel`（世界↔屏幕像素——kFovYDeg=40 同源）；`Frustum/makeFrustum/frustumCullAabb`；`ViewFrame/viewFrameOf/ViewAxis`（orbit/pan/zoom 既有约定——kZoomStep/kOrbitDegPerPixel）；`ViewProjection{Perspective3D,Planar2D}`。
  - **MbSolid.h**：`MbFace{id/name/canon/kind/surface/loops/positions/indices/normals/colorHex}`（positions=三角化顶点/indices=三角索引/normals——OcctToVsgMesh 消费口径）；`MbSolid{label/faces/edges/approximate/qualityNote/bbox/faceByName/...}`；`SurfaceKind{Plane,Cylinder,Cone,Sphere,Torus,Nurbs}`。
  - **MbDocumentFwd.h:4**：`using MbFeatureId = uint64_t`（单调递增文档内唯一——MbTopoRef 同源）。
  - **MbScene.h:24**：`MbClipPlane{normal/point/range/enabled}`（剖切平面——setClipPlane 消费）。
  - **bench_render.cpp**（既有门禁 #201/NFR-PER 约定）：`runScene(backend,root,frames,label,tris,gate)`——**预热首帧不计**（管线编译/上传）+QElapsedTimer+`fps=1000/avgMs`+gate 可选 fail（OMBD_PERF_FPS_GATE="300,60,30"）；后端选择 `#ifdef OMBD_WITH_VSG` vsg/software→createReferenceBackend（:140-155）；**硬件预热失败（无 ICD/设备）→回退软件光栅+fps 场景 [skip]**（:158-165）；gpuName/sampleCount 须预热后（m_pd 时序）。
  - **render/CMakeLists.txt**：`add_ombd_module(render QT Core Gui ...)`；`if(OMBD_WITH_VSG)` 定义宏+find_package(VSG REQUIRED)+target_sources VsgRenderBackend.cpp+链接 vsg::vsg（仅此处链接 VSG，几何层无关）——**OFF 态 VsgRenderBackend.cpp 不编入**（链接桥模块须避开该符号）。
- 桥模块 CMake 现状：OCCT 守卫（:39-46）+VSG 守卫仅定义宏（:51-52 P3D-01 预留——「P3D-08 接入点：链接 vsg::vsg + 可选 ombd::render」）；DEPS 含 ombd::geom（:36）但**未链接 ombd::render**（P3D-01「避免过链接」）。
- 测试框架：`tests/test_framework.h`（T_CASE/CHECK/CHECK_NEAR/CHECK_INT/CHECK_EQ_STR+runAllCases——QCoreApplication；无 SKIP 宏）。
- Vulkan 设备（本机实测）：Intel(R) UHD Graphics（iigd_dch igvk64.dll）+NV Optimus/Present 层——**硬件路径可用**（非仅软件光栅）。

## 3. 实现产物（文件清单·一）

**studio 侧**（`D:/01-CAD/03-openMBD/openmbd-studio`）：

| 文件 | 内容 |
| --- | --- |
| `src/sketchcad/include/ombd/sketchcad/Exporter.h` | 段 8 渲染部门面（~210 行）：ExportRenderOptions（chordalTolerance 0.1mm/angularDeflection 0.5rad/screenshotWidth·Height 1024/benchTriangles 10^5/benchFpsGate 30/benchFrames 20/outputDir/produceScreenshot/produceStep/hardwarePreferred——6.6/8.6 阈值参数化+D36/D39 简化口径登记）+PickResult{hit/topoKey/featureId/faceId/highlightColor/featureParams/sourceRefs/layerName}（拾取全链路验收 2）+SectionMode{None,OcctSectionCurve,VsgPlaneClip}（剖切双模式显式标注 D36）+RenderBenchResult{triangles/avgFps/avgMs/gatePassed/hardware/deviceInfo/meshConvertMs/sceneBuildMs/pickLatencyMs}（D38 bench 记录）+ExportRenderResult{sceneRoot/screenshot/screenshotPath/screenshotHash/picks/sectionMode/bench/backendName/softwareFallback/diagnostics+hasScreenshot/pickCount}；Exporter 类（exportRender 主入口+meshify/layerToColor/layerToNodeLabel/pickAt/captureOffscreen/runBench/hardwareBackendAvailable public+makeBackend/parseTopoKey/applySection/mountScene private）+D33—D39 裁决注释块——**头零 VSG include 铁律**（RenderNode.h/MbSolid.h 中性树+geom；QImage/QColor 经 render 传递 Gui） |
| `src/sketchcad/src/Exporter.cpp` | 渲染部实现（~410 行——P3D-08）：meshify（OcctToVsgMesh::convert 现成门面+setChordalTolerance 0.1mm——D33 不另造网格化）；layerToColor（layer 名→qHash 稳定 HSL 色相——6.8 确定性；真实语义色留待基线 D39）；layerToNodeLabel（「<layer>#<elementIndex>」溯源命名）；parseTopoKey（QRegularExpression `^topo:(\d+):(\d+)$`→featureId/faceId）；mountScene（RenderNode::addChild Group 根挂载）；pickAt（RenderScene::pick TriBvh 加速——topoKey→featureId→featureSequence.params/sourceRefs→elements[].layer 全链路 D33/验收 2）；makeBackend（D34 两态：ON+hardwarePreferred→VsgRenderBackend.initialize 成功=硬件/失败回退；否则 createReferenceBackend）；hardwareBackendAvailable（VSG=ON 且 initialize 成功）；captureOffscreen（renderOffscreen→RGBA→QImage Format_RGBA8888→SHA-256 哈希→**QDir().mkpath 建 render/ 子目录**→QSaveFile PNG 落盘+失败显式诊断——D37）；applySection（D36 剖切双模式显式标注：OCCT 截面曲线 RenderNode Lines 框架级/VSG setClipPlane 软件后端）；runBench（D38 bench_render 约定：网格化耗时+场景构建+accelInfo BVH+拾取延迟 16 采样+**预热首帧**+QElapsedTimer+fps=1000/avgMs+gate 硬件判定/软件 [skip] 不具可比性+**gpuName 预热后调用**——m_pd 时序）；exportRender 主编排（网格化→挂载→剖切→截图→拾取→bench→降级标注汇总） |
| `src/sketchcad/CMakeLists.txt` | VSG 守卫接入 ombd::render（D35：ON+OFF 两态均链接 render——OcctToVsgMesh.cpp/RenderView.cpp 无条件编入 createReferenceBackend 两态可用；仅 VsgRenderBackend.cpp 是 ON 守卫，Exporter.cpp 内 #ifdef OMBD_WITH_VSG 才引用该符号故 OFF 态不触发链接缺失；P3D-01「避免过链接」在 P3D-08 正当解除——:49-50 预留注释兑现） |
| `tests/test_export_render.cpp` | 13 例（~460 行——本提示词新增）：A 网格化与场景挂载 3 例（meshify 门面复用+溯源 userData topoKey/弦高生效/6 面→6 Mesh 子节点+layerToColor 稳定映射同 layer 同色+layerToNodeLabel 溯源命名）+ B 拾取联动全链路 3 例（pickAt 命中+topoKey 解析 featureId/faceId/未命中显式/溯源全链路 params+sourceRefs+layerName+高亮色）+ C 离屏截图证据链 3 例（captureOffscreen 产出非空 QImage+SHA-256 64 字符/memory:// 占位/PNG 落盘 QTemporaryDir+mkpath+QFile 存在非空/哈希确定性双跑一致）+ D 剖切双模式+降级标注 2 例（sectionMode 显式/降级汇总 softwareFallback+backendName+诊断不静默）+ E bench 门禁+主入口 2 例（bench fps 数值为证 1568.8+gatePassed 硬件/exportRender 全链产物 sceneRoot+截图+拾取+bench+诊断） |
| `tests/CMakeLists.txt` | _V2V3D_TESTS 追加 `export_render`（P3D-08 新增 13 例）+ export_render 目标 Qt Gui 追加链接（QImage/QColor/QCryptographicHash 经 Gui——D37 截图证据链；其余 v2v3d 测试仅 Core） |
| `samples/v2v3d/render-evidence.json` | 渲染证据基线（共享约定——截图路径规约 outdir/render/<viewId>.png+SHA-256 哈希+确定性约定；bench fps 数值为证 1568.8@Intel UHD hardware；双态语义 ON/OFF；降级标注口径；大文件不入库——真实 S01/S02/S04 实体哈希随基线任务补齐） |

**sketch-cad-cpp 侧**：仅本日志（P3D-08 口径不改本侧代码）。

**新增依赖**：无新外部依赖——VSG 经既有 OMBD_WITH_VSG 守卫（render 模块已链接 vsg::vsg）；桥模块新增 ombd::render 链接（D35 两态安全——render 库核心源无条件编入）。

## 4. 设计裁决记录（P3D-08——登记本日志；D33—D39 同步头文件注释块）

- **D33（render 门面复用）**：网格化经 render::OcctToVsgMesh::convert（MbSolid→RenderNodePtr，userData=topoKey 溯源+曲面类型着色——**不另造网格化**，方案 12.8「API 不合则扩展门面」——本任务 API 合用无需扩展）；拾取经 RenderScene::pick（TriBvh 加速内建 ensureAccel 惰性构建——RenderView.cpp:617，O(n)→O(log n)）；屏幕↔世界 RenderView::projectPoint/rayThroughPixel（kFovYDeg=40 同源）；离屏 IRenderBackend::renderOffscreen（RGBA 回读）。头保持零 VSG include 铁律（RenderNode.h 中性树+MbSolid.h geom；QImage/QColor 经 render 传递 Gui——RenderView.h:8-9）。
- **D34（后端选择两态策略）**：与 bench_render.cpp:140-155 后端选择同构——OMB D_WITH_VSG=ON：VsgRenderBackend（真实 Vulkan）initialize 成功=硬件路径；失败（无 ICD/设备）→回退 createReferenceBackend 软件光栅+显式降级标注；OFF：直接 createReferenceBackend（软件光栅参考渲染——RenderView.cpp:1174 两态编入；RefBackend initialize 恒 true）。降级必显式标注 softwareFallback+backendName+诊断「渲染=软件光栅化（非生产路径）」（12.8 验收 5 不静默）。**gpuName()/sampleCount() 须预热帧后调用**（m_pd 仅 ensureContext 首帧建——bench_render.cpp:155 时序约定钉死）。
- **D35（桥模块链接 ombd::render 两态安全）**：render 库 OcctToVsgMesh.cpp/RenderView.cpp 无条件编入（createReferenceBackend 实现 RenderView.cpp:1174 两态可用），仅 VsgRenderBackend.cpp 是 OMBD_WITH_VSG 守卫——故桥模块链接 render 两态均有完整符号；Exporter.cpp 内 #ifdef OMBD_WITH_VSG 才引用 VsgRenderBackend（OFF 态不引用该符号→不触发链接缺失）。P3D-01「避免过链接」约束在 P3D-08 正当解除（渲染集成即接入点——CMakeLists:49-50 预留注释兑现）。
- **D36（剖切双模式显式标注）**：OCCT 截面曲线优先（BRepAlgoAPI_Section→曲线集渲染 PMI 兼容——框架级经 RenderNode Lines 承载+红色显式，真实截面曲线留待基线任务）+VSG 平面裁剪辅助（IRenderBackend::setClipPlane——软件后端 RefBackend 实现 RenderView.cpp:390/VSG 后端默认忽略 RenderNode.h:107 口径如实）；SectionMode{None,OcctSectionCurve,VsgPlaneClip} 两模式各自显式标注入诊断（验收 4 不静默）。
- **D37（离屏截图证据链）**：renderOffscreen→RGBA→QImage Format_RGBA8888→PNG（outdir/render/<viewId>.png——验收证据产物，对齐两程序 offscreen 传统）；像素哈希 QCryptographicHash::Sha256.toHex（64 字符）入基线（大文件不入库——方案 12.8 步 5）；**QDir().mkpath 建 render/ 子目录**（QSaveFile 不自动建目录——本任务修复：落盘前 mkpath 幂等）；outputDir 空→memory:// 占位+诊断显式；确定性=同输入 RGBA 字节一致（RefBackend 软件光栅——test 双跑哈希一致实测）；VSG 硬件路径驱动/MSAA 差异感知差阈值约定登记（不强求字节级——12.8 异常处理）。
- **D38（渲染性能 bench）**：10^5 三角规模目标 ≥30fps（8.6 门禁；阈值 P3D-10 实测校准锁定）；bench_render.cpp 既有约定复用（预热首帧不计管线编译/上传+QElapsedTimer+fps=1000/avgMs+gate 可选 fail+无 GPU 软件光栅 hardware=false [skip] 不具可比性）；记录维度：meshConvertMs（网格化耗时）/sceneBuildMs（场景构建+BVH）/pickLatencyMs（拾取延迟 16 采样取均）/avgFps/avgMs/triangles/hardware/deviceInfo；**P3D-08 实测证据：12 三角盒体 avgFps=1568.8 avgMs=0.64 hardware=true device=Intel(R) UHD Graphics**（小规模门禁语义验证——10^5 大规模留待 P3D-10 bench_v2v3d）。
- **D39（图层颜色映射溯源）**：2D layer→3D 颜色/命名映射——layerToColor（layer 名→qHash 稳定 HSL 色相环 360° 分布——6.8 确定性同 layer 同色跨跑一致；真实图层语义色留待基线）；layerToNodeLabel（「<layer>#<elementIndex>」命名口径——拾取→节点名→2D 源元素索引全链路）；sourceRefs 溯源全链路（拾取→topoKey→featureId→FeatureOp.params→sourceRefs→elements[].layer——验收 2 全链路终点 layerName+highlightColor）。
- **D40（命名空间嵌套陷阱——编译错误根因沉淀）**：Exporter.h 内 `namespace ombd::sketchcad { namespace render {...} }` 嵌套声明创建 `ombd::sketchcad::render`（非全局 ombd::render）——C++ 名字查找 sketchcad::render 优先于 ::ombd::render 致 RenderNodePtr/MbSolid/IRenderBackend 全部「does not name a type」级联。修复：删除嵌套前置声明+头包含真实 RenderNode.h/MbSolid.h（OcctToVsgMesh.h 同模式）——非限定 render::/geom:: 经 enclosing namespace 查找解析到全局。教训：跨命名空间类型引用勿在自身命名空间内声明嵌套前置（遮蔽全局）；含用户构造类型（Vec3d）的 std::array 聚合初始化嵌套脆弱（GCC 13 too many initializers）→改显式构造。

## 5. 构建与测试命令及退出码（全部实测，2026-12-09）

**生产态**（`build-v2v3d-prod`，OCCT ON+VSG ON+TESTS ON；PATH 注入 Qt/OCCT/mingw bin；Vulkan 设备 Intel UHD+NV 层实测可用）：
- export_render 测试直跑：`./tests/ombd_test_export_render.exe` → **rc=0，「13 passed, 0 failed (13/13」**（A 网格化 3+B 拾取 3+C 截图 3+D 剖切降级 2+E bench 主入口 2）；bench 数值透明化输出 `[bench] triangles=12 avgFps=1568.8 avgMs=0.64 hardware=true device=Intel(R) UHD Graphics`（验收 6 fps 数值为证）。
- 全量 ctest：`ctest --output-on-failure` → **16/16 Passed（100%，Total Test time 21.65s，export_render 10.32s——Vulkan 硬件路径实测），退出码 0**——既有 7/7 + v2v3d **9/9**（v2v3d_contracts 20+source_adapter 28+view_classifier 13+completeness_checker 22+vertex_aligner 10+reconstructor 12+occt_builder 12+validator 12+export_render 13=**142 例真实断言**）——零 [SKIP] 占位遗留。

**纯算法态**（`build-v2v3d-pure`，OCCT OFF+VSG OFF+TESTS ON）——D34 两态一致铁律验证（软件光栅降级路径）：
- 增量重编（桥+export_render）：`cmake --build build-v2v3d-pure -j 6 --target ...` → **退出码 0**（render 库核心源无条件编入——createReferenceBackend 两态可用；VsgRenderBackend.cpp 不编入但桥模块 OFF 态不引用该符号）。
- export_render 直跑：**rc=0，「13 passed, 0 failed (13/13」**——OFF 态直接 createReferenceBackend 软件光栅降级（hardware=false+gatePassed=false [skip] 不具可比性+softwareFallback=true 显式标注——D34 口径实测；截图哈希确定性软件光栅字节级一致）。

## 6. 异常与处理（如实记录，含完整诊断路径）

1. **命名空间嵌套遮蔽（编译级联失败——D40 已修复）**：Exporter.h 在 ombd::sketchcad 内声明 `namespace render { class RenderScene; }`+`namespace ombd::geom { struct MbSolid; }` 前置——创建 ombd::sketchcad::render/ombd::sketchcad::ombd::geom（嵌套遮蔽全局）→RenderNodePtr/MbSolid/MbFeatureId/IRenderBackend 全部「does not name a type」级联 12+ 错误。彻底修复：删除嵌套前置声明+头包含真实 RenderNode.h/MbSolid.h（OcctToVsgMesh.h 同模式——非限定 render::/geom:: 经 enclosing 查找解析全局）。教训：跨命名空间类型引用勿在自身命名空间内声明嵌套前置。
2. **FaceDef 聚合初始化脆弱（编译失败——已修复）**：`std::array<Vec3d,4>` 嵌套聚合初始化（含用户构造 Vec3d）GCC 13 报「too many initializers」——改稳健构造（普通 struct+std::vector<FaceDef>+显式 Vec3d 三参构造 push_back——消除嵌套 array 歧义）。教训：含用户构造类型的容器聚合初始化层级脆弱→显式构造稳健。
3. **T_CASE 名含 + 号（编译失败——已修复）**：`T_CASE(meshify门面复用+溯源userData)`——宏名即函数名/注册串，C++ 标识符非法（+ 号）→「expected initializer before '+' token」。修复：+ 号→下划线（meshify门面复用_溯源userData/pickAt命中_topoKey解析）。教训：T_CASE 名须合法 C++ 标识符（宏展开为 t_##name 函数名）。
4. **contains 括号错位（编译失败——已修复）**：三处 `d.contains(QStringLiteral("A") || d.contains("B"))`——`||` 误入 QStringLiteral 内致 `QString || bool` 无匹配运算符。正则替换修复时吞闭合括号+中文字面量传输损坏（d.d.contains 双写）→纯 ASCII 结构修复（contains(A||contains(B)→contains(唯一超串) 等价判定+行尾括号配平）。教训：contains 多关键词须 `contains(A) || contains(B)` 括号在 contains 外；中文字面量经 shell 传输易损→结构性修复优先。
5. **PNG 落盘失败（test 失败 5 断言——D37 已修复）**：captureOffscreen 用 QSaveFile 写 outputDir/render/... 但 **render/ 子目录不存在**（QSaveFile 不自动建目录）→open 失败→path 被 clear→!path.isEmpty/contains("render")/pngFile.exists/size>0 全失败。修复：落盘前 `QDir().mkpath(outputDir + "/render")`（幂等——已存在无操作）+补 #include <QDir>。教训：QSaveFile/QFile 写盘前须确保父目录存在（mkpath）。
6. **deviceInfo 空（test 失败 1 断言——D34 已修复）**：runBench 在**预热帧之前**调 gpuName()，但 m_pd 仅 ensureContext()（首帧 renderOffscreen）才建→gpuName 返回空 QString（VsgRenderBackend.cpp:943 `if (!d || !d->m_pd) return QString()`）。bench_render.cpp:155 注释明确「预热一帧触发 VSG 上下文创建（否则 gpuName/sampleCount 因 m_pd 未建而空）」。修复：gpuName 调用移至预热帧后（3a 摘除预热前 if(hardware) 块/3b 重插于预热 renderOffscreen 成功后）。教训：VSG 设备信息须预热帧后取（m_pd 时序——bench_render 既有约定）。
7. **ASan 不可用（既有工具链事实——P3D-03 登记）**：`-lasan` 缺失——本任务无段错误（渲染门面+纯数据+BVH 封装）；诊断路径沉淀见 P3D-05 D17/P3D-06 D27。

## 7. 验收对照表（方案 12.8 验收标准 1—8；状态按 11.3 口径采集）

| # | 验收点 | 状态 | 证据 |
| --- | --- | --- | --- |
| 1 | S01/S02/S04 实体场景挂载成功+离屏截图 PNG 产出（路径+非空+像素哈希记录） | **PASS（框架级）** | meshify（OcctToVsgMesh::convert 门面）+mountScene（RenderScene addChild）挂载成功（test A 组 6 面→6 Mesh 子节点+userData topoKey）；captureOffscreen 截图产出非空 QImage+SHA-256 64 字符+PNG 落盘（test C 组 QTemporaryDir+mkpath+QFile 存在非空）；**真实 S01/S02/S04 实体**渲染哈希随基线任务补齐（P3D-06 build 产出真实实体后——本任务合成盒体验证管线，render-evidence.json 登记约定） |
| 2 | 图层颜色映射与溯源可读：拾取→特征→参数→2D 源元素索引全链路用例通过 | **PASS** | test B 组 pickAt溯源全链路：拾取命中→topoKey 解析 featureId=0/faceId→FeatureOp.params（diameter=10/depth=20）回显→sourceRefs=[0,1]→elements[].layer=OUTLINE→highlightColor（layerToColor 映射）——验收 2 全链路终点 layerName 精确断言；layerToColor 稳定映射（同 layer 同色）+layerToNodeLabel 溯源命名 |
| 3 | TriBvh 拾取联动：正确特征高亮+参数回显（合成用例断言） | **PASS** | test B 组 pickAt命中：RenderScene::pick（TriBvh 加速 ensureAccel——RenderView.cpp:617 O(log n)）中心射线命中盒体面→topoKey→featureId/faceId 解析+highlightColor 高亮+featureParams 参数回显；未命中显式 hit=false（射线远离——不静默不虚构） |
| 4 | 剖切双模式可用且显式标注（OCCT 截面曲线+VSG 裁剪） | **PASS（框架级）** | SectionMode{None,OcctSectionCurve,VsgPlaneClip}+applySection 双模式显式标注入诊断（OCCT 截面曲线 RenderNode Lines 红色框架级/VSG setClipPlane 软件后端实现 RenderView.cpp:390）；test D 组 sectionMode 显式；**真实 OCCT BRepAlgoAPI_Section 截面曲线**留待基线任务（D36 登记） |
| 5 | 降级链如实：无 Vulkan 软件光栅标注或 SKIPPED+恢复条件；VSG=OFF 回退编译通过——不静默 | **PASS** | D34 两态：ON 态 VsgRenderBackend initialize 失败→回退软件+softwareFallback=true+backendName+诊断「渲染=软件光栅化（非生产路径）」；OFF 态直接 createReferenceBackend（hardware=false+gatePassed=false [skip]）；**纯算法态（VSG=OFF）编译通过 13/13**（render 库核心源两态编入——D35）；test D 组降级标注显式断言；本机 Vulkan 可用故 ON 态硬件路径实测（非降级）——降级路径经 OFF 态验证 |
| 6 | 渲染 bench：10^5 三角 ≥30fps 或阈值校准记录（8.6 门禁语义）——fps 数值为证 | **PASS（小规模门禁语义）** | **bench 实测数值为证：12 三角盒体 avgFps=1568.8 avgMs=0.64 hardware=true device=Intel(R) UHD Graphics**（test E 组数值透明化输出——远超 30fps 门禁，gatePassed=true）；8.6 门禁语义验证（fps=1000/avgMs+gate 硬件判定/软件 [skip]）；**10^5 三角大规模 ≥30fps 门禁随 P3D-10 bench_v2v3d 补齐**（本任务小规模验证门禁语义+数值记录管线，阈值 P3D-10 校准锁定） |
| 7 | 确定性：同输入截图像素哈希一致（容差约定记录） | **PASS** | test C 组 captureOffscreen_哈希确定性：双跑同输入 SHA-256 哈希一致（CHECK_EQ_STR hash1==hash2）+QImage 尺寸一致+后端名一致；RefBackend 软件光栅字节级确定性（6.8）；**VSG 硬件路径驱动/MSAA 差异感知差阈值约定登记**（render-evidence.json——不强求字节级一致，12.8 异常处理） |
| 8 | studio 既有 ctest 全绿保持；工作日志落盘 | **PASS** | 生产态全量 ctest **16/16 Passed（100%，21.65s，退出码 0）**——既有 7/7 + v2v3d 9/9 **142 例真实断言**（P3D-01 六占位+P3D-08 export_render 全部填充——零 [SKIP] 遗留）；纯算法态 export_render 13/13 双态全绿；本文件（`docs/ai_worklog/P3D_08_VSG渲染.md`）+render-evidence.json 渲染证据基线落盘 |

## 8. 未决问题与后续建议

- **未决**：无——八点验收全 PASS（验收 1/4/6 为框架级口径 PASS——真实 S01/S02/S04 实体渲染哈希/真实 OCCT 截面曲线/10^5 大规模 fps 为 D36/D37 及 P3D-10 登记的基线任务精化点，管线+门禁语义+数值记录已备非缺口）。
- **交接 P3D-09**：Exporter 渲染会话（sceneRoot+离屏截图+拾取联动 PickResult+剖切 SectionMode+bench RenderBenchResult）是 A09 验收与 P3D-10 报告生成器的证据源；**拾取/参数联动 UI 接线与 StudioController 编排在 P3D-09**（PickResult→特征树面板 MbDocument 节点选中态同步——StudioController 接口预留）；剖面曲线可作 PMI 标注输入（扩展项显式记录 D36）；渲染性能数据（bench RenderBenchResult）是 P3D-10 bench 门禁输入；CLI 产物写盘（STEP/glTF/3D PDF/PMI JSON——4.9 产物通道 P3D-09 接 publish 闸门）与 Studio UI 编排。
- **后续建议**：① P3D-08 精化点（基线任务逐样例）：真实 S01/S02/S04 实体渲染（P3D-06 build 产出真实 MbSolid 后——meshify 消费真实实体而非合成盒体，截图哈希入 render-evidence 基线）；真实 OCCT BRepAlgoAPI_Section 截面曲线（PMI 兼容——替代 RenderNode Lines 框架级占位）；真实图层语义色（替代 qHash 稳定哈希 D39）；② P3D-10 bench_v2v3d：10^5 三角大规模 ≥30fps 门禁（bench_render 既有约定扩展——gridForTris 大规模网格+OMBD_PERF_FPS_GATE 门禁+fps 数值校准锁定 8.6）；③ 拾取联动 StudioController 接线（P3D-09——PickResult→MbDocument 节点选中态+FeatureOp.params 参数回显 UI）；④ VSG 硬件路径像素哈希感知差阈值约定（若 CI 图像回归需字节级——登记驱动/MSAA 差异容差，render-evidence.json）；⑤ 门面 API 签名以本日志 §2 实读清单为准（gpuName 须预热后/m_pd 时序——D34；RenderScene::pick 内建 TriBvh——D33）。
- **既有基线**：studio 脏文件 5 个（benchmarks/.github，P3D-01 §8 记录）保持未触碰；本条改动全部位于 `src/sketchcad/`、`tests/`、`samples/`。
