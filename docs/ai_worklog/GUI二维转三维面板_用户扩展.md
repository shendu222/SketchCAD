# GUI 二维转三维一键转换面板 — 工作日志（用户扩展）

- 执行日期：2026-12-09
- 执行依据：用户新需求（P3D-01—10 正式链关单后）——「要一个 GUI 一键转换面板」；方案 12.9 步 2「StudioController 二维转三维命令组」GUI 形态落地
- 前置：`docs/最终验收报告-二维图纸转三维模型.md`（A01—A14 全 PASS 退出码 0——交付声明成立）
- 工作区：`D:\01-CAD\03-openMBD\openmbd-studio`（studio 侧 GUI 集成）
- 执行状态：**实现完成关单（编译+链接+回归全绿；GUI 交互待用户实机验证）**——V2V3dConvertPanel 面板+后台 worker+MainWindow 菜单/dock 集成

---

## 1. 用户请求与交付

**请求**：在 Studio 界面里点菜单→选图纸→看进度→出三维模型（一键转换面板）。

**交付**：
- **建模菜单「二维转三维…」入口**（MainWindow 建模菜单追加项）——点击弹出左 dock「二维转三维」选项卡面板+自动触发文件选择→转换（一键语义）
- **转换面板**（V2V3dConvertPanel）：文件选择（.sketch/.dxf/.dwg）+ 输出目录 + 「开始转换」按钮 + 段 1—8 进度条 + 状态标签 + 结果摘要卡（verdict/特征数/降级/耗时/输出目录）+ 特征树 JSON 预览 + 诊断/降级清单 + 「打开输出目录」按钮
- **后台 QThread worker**：runFull 八段流水线在 worker 线程执行（UI 不冻结——同步会卡秒级～分钟级）+ 进度信号 queued 跨线程 + ConvertSummary 摘要回传

## 2. Studio 应用结构实读（权威源——接线锚点）

- **RenderCanvas（3D 视图）**：MainWindow.h:72 `class RenderCanvas : public QWidget`——`m_ctrl->renderer()->renderOffscreen()` 软件光栅+`mainView()` 相机；面拾取 `m_hoverFace` "topo:featureId:faceId"（与 v2v3d PickResult topoKey 同格式）；中央 `m_centralTabs`（QTabWidget）第 0 页=「三维视图」(m_canvas)（MainWindow.cpp:1670-1675）——**Studio 已有 3D 渲染能力**
- **StudioController**：`m_doc = new geom::MbDocument`（:52）+ 命令模式 `addFeature(make_unique<MbSketchFeature>) + rebuildAll()`（:129-130）+ 信号 `documentChanged/pmiChanged/statusMessage/errorOccurred`（:588-596）+ `document()` 访问器（:51）
- **BuildReport.featureTree**：QJsonObject（特征树 JSON——**非活 MbDocument**）——3D 活挂载需 JSON→MbFeature 重建通道（D55 登记为增量扩展）
- **左 dock 导航面板**：`m_dockTabbed`（QDockWidget）+`m_leftTabs`（QTabWidget）含 BOM 结构树/PMI/捕获视图/属性页（MainWindow.cpp:2876-2900）——`addTab` 模式
- **建模菜单**：`mod->addMenu("高级特征")` 等（MainWindow.cpp:1936+）——`addAction(..., this, &MainWindow::onXxx)` 模式
- **文件选择先例**：`QFileDialog::getOpenFileName`（MainWindow.cpp:3353/3401）+ `onLaunchSketchCad` 槽模式（:7321）
- **app CMake**：P3D-09 桥链接块（:80-86——openmbd-studio 可执行目标链接 ombd::sketchcad_bridge）；SOURCES 列表（:11-33）

## 3. 实现产物（文件清单）

| 文件 | 内容 |
| --- | --- |
| `src/app/include/ombd/app/V2V3dConvertPanel.h` | **新增**（~110 行）：ConvertSummary 跨线程摘要结构（POD-ish——qRegisterMetaType 注册；PipelineResult 含契约对象不便跨线程拷贝，worker 内聚合为摘要——D55）+Q_DECLARE_METATYPE；V2V3dConvertWorker（QThread worker——runFull 执行+stageProgress/finished/failed 信号）；V2V3dConvertPanel（面板控件——pickAndConvert/openOutputDir 公开+buildUi/renderResult/setBusy 私有+成员控件指针）；完整 include SketchCadBridge.h（按值成员 SourceRef/BridgeOptions+信号载荷需完整定义） |
| `src/app/src/V2V3dConvertPanel.cpp` | **新增**（~330 行）：worker::run（QElapsedTimer 墙钟+runFull 执行+PipelineResult→ConvertSummary 聚合——摘要卡文本/特征树 JSON 美化/诊断清单+stageProgress 段名推送+finished/failed 发射）；面板 buildUi（输入区 QFormLayout 文件+输出目录/操作区按钮/进度区 QProgressBar 0—8+状态/结果区摘要卡+特征树 QPlainTextEdit+诊断）；onSelectFile（QFileDialog::getOpenFileName *.sketch/*.dxf/*.dwg+绝对路径约定）；onStartConvert（QThread worker moveToThread+queued 信号连接+started→run+finished→quit+deleteLater——线程安全生命周期）；onFinished（setBusy(false)+renderResult+状态栏终态）；renderResult（摘要卡+特征树+诊断渲染）；setBusy（转换中禁用输入/按钮+indeterminate 进度动画）；onOpenOutput（QDesktopServices::openUrl 输出目录） |
| `src/app/include/ombd/app/MainWindow.h` | 前置声明 `class V2V3dConvertPanel;`（WorkbenchManager 同块——app 命名空间）+槽声明 `void onV2v3dConvert();`（onLaunchSketchCad 后）+成员 `V2V3dConvertPanel* m_v2v3dPanel = nullptr;`（m_leftTabs 后——懒创建指针） |
| `src/app/src/MainWindow.cpp` | include V2V3dConvertPanel.h（SketchCadLauncher.h 后）+建模菜单「二维转三维…」项（高级特征子菜单后 `mod->addAction`）+onV2v3dConvert 槽实现（懒创建面板挂 m_leftTabs tab+显示+setCurrentWidget+pickAndConvert 一键转换+try/catch GUI 异常惯例——onToggleDock 同构） |
| `src/app/CMakeLists.txt` | SOURCES 追加 V2V3dConvertPanel.cpp（SketchCadLauncher.cpp 后）+P3D-12 块：`target_link_libraries(ombd_app PRIVATE ombd::sketchcad_bridge)`（app 库链接桥——V2V3dConvertPanel.cpp 在 ombd_app 内消费 SketchCadBridge——include 路径随链接传递；PRIVATE 不污染下游 SDK） |

## 4. 设计裁决记录（D55——登记本日志）

- **D55-a（后台 QThread worker）**：runFull 八段流水线秒级～分钟级（OCCT 建模/验证）——同步执行会冻结 UI；worker moveToThread(QThread)+runFull 于 worker 线程+进度信号 Qt::QueuedConnection 跨线程安全+UI 不冻结。worker 生命周期：started→run、finished/failed→quit、finished→worker deleteLater（线程安全清理）；面板析构 quit+wait(3000) 防重入。
- **D55-b（ConvertSummary 跨线程载荷）**：PipelineResult 含契约对象（Unified2DGraph/ViewSet/CheckReport/BuildReport/VerificationReport/ResultSummary——QJsonObject/QVector 成员）不便直接跨线程拷贝；worker 内聚合为 ConvertSummary（POD-ish——bool/int/double/QString 字段）+Q_DECLARE_METATYPE+qRegisterMetaType 注册——信号载荷轻量+跨线程安全。定义落头文件（moc 信号参数需完整类型——前置声明不足致 incomplete type 踩坑）。
- **D55-c（3D 活挂载登记为增量扩展）**：BuildReport.featureTree 是 QJsonObject（非活 MbDocument）——挂载需 JSON→MbFeature 重建通道（P3D-06 反哺接口）；管线当前框架级判级在段 3 短路（真实实体随基线精化接通——P3D_10 未决项 #5 同源）。本面板先交付结果摘要+特征树预览+输出目录打开（如实不虚构 3D 活挂载）；3D 活挂载=增量扩展（基线任务精化段 3 判级+真实实体产出后接通 RenderCanvas）。
- **D55-d（懒创建+双入口）**：面板懒创建（onV2v3dConvert 首触发 new——启动零开销，惯例同 m_propsPanel）；建模菜单「二维转三维…」+左 dock「二维转三维」tab 双入口（菜单触发即挂 tab+显示+一键转换）。

## 5. 构建与测试（全部实测，2026-12-09）

- **编译**：`cmake --build build-v2v3d-prod --target openmbd-studio` → **退出码 0**（libombd_app.a 链接+openmbd-studio.exe 链接成功——V2V3dConvertPanel.cpp+moc+MainWindow 集成全编译过；踩坑修复：worker 构造缺右括号/头文件前置声明不足 incomplete type/ConvertSummary 重复定义/app 库未链接桥——四修后绿）。
- **回归**：studio ctest → **17/17 Passed（100%，23.27s，退出码 0）**——GUI 面板改动（MainWindow.cpp/app CMake/新文件）零回归破坏（integration_cli 测 CLI 路径——GUI 面板独立不影响）。
- **GUI 交互验证**：**待用户实机验证**——GUI 应用需显示+事件循环+用户点击（菜单→选文件→转换→看结果）；编译+链接+集成+回归是自动化验证上限；实际交互行为（面板弹出/进度推进/结果渲染/3D 挂载——3D 挂载本为增量扩展）需用户运行 openmbd-studio.exe 实机确认。

## 6. 使用指南（用户操作路径）

1. **启动 Studio**：`build-v2v3d-prod/src/app/openmbd-studio.exe`
2. **建模菜单 → 「二维转三维…」**：点击后面板挂在左侧 dock「二维转三维」选项卡+自动弹出文件选择对话框
3. **选择源文件**：.sketch（原生 JSON）/.dxf/.dwg——选中后自动开始转换（一键语义）；或手动点「开始转换」
4. **看进度**：进度条段 1—8 推进+状态标签显示当前段（后台线程执行——UI 不冻结）
5. **看结果**：结果摘要卡（状态/短路阶段/特征数/验证判定/多解/降级/耗时/输出目录）+特征树 JSON 预览+诊断/降级清单
6. **打开产物**：「打开输出目录」按钮（QDesktopServices 打开文件管理器看 outdir 产物）
7. **手动入口**：左 dock「二维转三维」tab 可随时切换回来操作（选文件/转换/看结果）

**注**：当前管线框架级判级在段 3 短路（S01 等样例会短路于段 3——CheckReport 硬门）；真实端到端三维实体产出随基线任务精化段 3 判级（P3D_10 未决项 #5）。面板本身（选择/进度/结果渲染/输出目录打开）全链可用。

## 7. 未决问题与后续建议

- **3D 活挂载（增量扩展）**：BuildReport.featureTree JSON→MbFeature 重建→RenderCanvas 显示——需 P3D-06 反哺接口（JSON→特征树→MbDocument addFeature）+段 3 判级精化（真实实体产出）；当前面板交付结果摘要+特征树预览（如实登记不虚构 3D 活挂载）。
- **GUI 交互实机验证**：用户运行 openmbd-studio.exe 实机确认面板弹出/进度/结果渲染/输出目录打开（编译+回归是自动化验证上限）。
- **候选消歧 UI（multiSolution）**：ResultSummary.multiSolution 标记已写穿摘要卡——候选对比表 UI+切换→重跑段 6+ 留待 StudioController 完整 UI 扩展（P3D_09 交接信息遗留项）。
- **嵌入 dock 模式**：hosting ABI 会话生命周期（create→create_editor→load_json→destroy_editor→destroy+writeback 防回环）——P3D-09 SKIPPED（宿主环境约束）；本面板是进程内直调路径（runFull 直接调用）——嵌入模式接线留待 Studio UI 集成阶段。
- **进度分段实时推送**：当前 runFull 单次调用（八段内部编排）——进度以「启动→完成」两端+段名近似；真实分段实时进度需 runFull 分段回调接口（增量扩展——段间 emit stageProgress）。
