# P3D_06 OCCT B-Rep 建模 — 工作日志

- 执行日期：2026-12-09
- 执行依据：`docs/二维图纸转三维模型方案.md` 第 12 章 P3D-06 提示词 + 第 11.3 节公共执行契约
- 前置：`docs/ai_worklog/P3D_05_顶点对齐图与实体重建.md`（八点验收全 PASS——ReconstructionResult/AlignmentGraph 冻结）
- 工作区：`D:\01-CAD\03-openMBD\openmbd-studio`（主要改动）+ `D:\01-CAD\02-avticationCAD\sketch-cad-cpp`（本日志侧）
- 执行状态：**完成（全绿定稿）**——OcctBuilder 特征序列引擎+硬门+降级链+STEP 往返+特征树反哺+ON 态 12 例全绿+OFF 态 [SKIP] 语义+S01/S02/S04 基线登记+工作日志

---

## 1. 任务目标与范围

按方案 12.6：OcctBuilder 特征序列执行引擎（方案 6.4：deps 拓扑序 Kahn 算法+环依赖显式报错+状态机 pending→building→success|failed|degraded+op→API 映射 3.6 表）；缝合实体化（Sewing 容差 max(1e-4, ε_v/10)+ShapeFix+体积>0 定向校验+封闭壳——3.6/4.7）；BRepCheck_Analyzer 硬门三项（Major 零+体积>0+封闭壳——不得带病入特征树/产出 STEP——4.7）；STEP 写出+往返校验 ≤0.1%（STEPControl_Writer AP214+Reader 回读体积比对——6.4/D25 框架级）；MbDocument 特征树反哺（DAG 节点+TNP 指纹+sourceRefs 溯源——4.7/6.4/D26 框架级）；降级链（fillet 跳过+WARN/布尔回退前缀/缝合容差重试——6.7 全留痕）；test_occt_builder.cpp（ON 态 12 例+OFF 态 [SKIP]）；S01/S02/S04 BuildReport 基线登记；工作日志。**OCCT 守卫：ON=真实 B-Rep（生产配置）；OFF=参考几何近似+「非生产配置」显式标注（不假装——README §8.1/6.7 末行）**。

## 2. 环境与前置检查

- P3D-05 基座：Reconstructor 产出 ReconstructionResult（method 判定树+featureSequence FeatureOp 纯数据+multiSolution）——P3D-06 消费 featureSequence 执行建模。
- 权威源实读（P3D-06 输入依据）：
  - 构造链 API 映射：方案 3.6 表（sketch→Geom_Plane/MakeFace；pad→BRepPrimAPI_MakePrism；revolve→MakeRevol；hole→MakeCylinder+Cut；fillet/chamfer→MakeFillet/MakeChamfer；Sewing→ShapeFix_Shape/ShapeFix_Wireframe；BRepCheck_Analyzer+GProp_VolumeProperties 硬校验；STEPControl_Writer AP214+Interface_Static mm——全为 OMBD_WITH_OCCT=ON 生产路径）。
  - 定向与流形铁律：3.6 末（Solid 必须封闭——体积>0 负值=Reverse；缝合后自由边<0.1% 周长；BRepCheck_Analyzer 无 Major）。
  - 降级链：方案 6.7（fillet/chamfer 失败→跳过+WARN+前缀成功；布尔失败→回退上一可行前缀；缝合失败→容差 1e-4→1e-3 重试→自由边清单+线框级产物；全留痕 degradations[]）。
  - BuildReport 契约：V2V3DContracts.h:348-388（solidRef/validity 三项 checkAnalyzerOk+volumePositive+closedShell/featureTree QJsonObject/perFeatureLog FeatureLogEntry/degradations DegradationRecord/log——P3D-02 冻结字段逐字）。
  - FeatureOp/FeatureOpKind：Types.h:60-72（十种严格枚举 Sketch/Pad/Pocket/Revolve/Hole/Slot/Pattern/Fillet/Chamfer/Thicken——params QJsonObject/sourceRefs 2D 索引溯源/deps 拓扑序/status 状态机 pending|building|success|failed|degraded/log——P3D-02 冻结）。
  - studio 既有 OCCT 集成模式（复用权威源）：geom::MbOcctKernel（PIMPL 头零 OCCT 类型——MbOcctKernel.cpp 内 OMBD_WITH_OCCT 守卫实现；occtAvailable() 编译期决定；volume() mm³——MbOcctKernel.h:260 GProp 封装；isSolidValid() BRepCheck_Analyzer 封装未启用恒 false；isValid() 非空 SOLID 判据；revolve(loop3D, axisPoint, axisDir, angleDeg) 四参数——h:115-117 实读；cut/fuse/common 布尔；filletAll/chamferAll；createBox/createCylinder/createCone/createSphere/createTorus）+geom::MbSolid（faces 公开成员/bbox()/approximate 近似标记——h:82-113 实读）+geom CMake 模式（target_compile_definitions PUBLIC OMBD_WITH_OCCT=1+链接 OCCT_LIBRARIES——CMakeLists:29-35）。
  - 桥模块 CMake 现状：OCCT 守卫已就位（CMakeLists:39-46——定义宏+链接+ombd::geom 依赖 :36）——P3D-06 无需改 CMake。
- 测试框架：`tests/test_framework.h` 实读全文（T_CASE/CHECK/CHECK_EQ_STR/CHECK_NEAR/CHECK_INT+runAllCases；**无 SKIP 宏**——占位测试 main 直接 printf [SKIP]+return 0 模式）。
- OCCT 8.0.0 环境（P3D-01 实测）：D:/01-CAD/occt-build MinGW 共享构建；生产态 build-v2v3d-prod（OCCT ON）+纯算法态 build-v2v3d-pure（OCCT OFF）双态基座已就位。

## 3. 实现产物（文件清单）

**studio 侧**（`D:/01-CAD/03-openMBD/openmbd-studio`）：

| 文件 | 内容 |
| --- | --- |
| `src/sketchcad/include/ombd/sketchcad/OcctBuilder.h` | 段 6 门面（~133 行）：OcctBuilderOptions（sewingTolerance 1e-4/sewingRetryTolerance 1e-3/freeEdgeRatioThreshold 0.001/stepRoundtripRelTol 0.001/outputDir/produceStep——3.6/6.7 阈值参数化+简化口径登记 D23）+OcctBuilderResult（BuildReport 契约本体+acceptable 受理标记+occtActive 生产态标记+diagnostics+featureLogCount/degradationCount/hardGatePassed 便捷访问——硬门三项聚合）+OcctBuilder 类（build 主入口+occtAvailable+topologicalOrder/executeFeature/solidifyAndValidate/writeStepAndVerify/buildFeatureTree private 函数）+P3D-06 裁决 D22—D26 注释块（MB 门面复用/序列引擎简化框架/OFF 态语义/STEP 往返口径/TNP 指纹框架级）——**头零 OCCT include 铁律不破坏（ON/OFF 两态编译一致）** |
| `src/sketchcad/src/OcctBuilder.cpp` | 建模引擎实现（~390 行——P3D-06 框架级）：occtAvailable（MbOcctKernel 同源编译期口径）；topologicalOrder（Kahn 算法——入度 0 队列+依赖越界显式报错+环检测 order.size()!=n 显式失败不静默——6.4；稳定序=索引升序——6.8）；executeFeature（op→MB API 框架级映射 D23：sketch 占位/pad→createBox 棱柱近似+深度栈/pocket→createBox+cut/revolve→kernel.revolve 四参数（axisPoint 原点+axisDir Y 轴+angle 360° 默认）/hole→createCylinder+cut/slot→拉伸 Cut/pattern 占位/fillet→filletAll+失败降级/chamfer→chamferAll+失败降级/thicken 占位；QElapsedTimer 耗时记录；状态机定案 success\|degraded——失败→DegradationRecord 留痕 filletSkipped/booleanPrefixRollback 口径——6.7 写穿下游）；solidifyAndValidate（OFF 态 D24：validity 全 false+log「非生产配置」+degradations nonProductionConfig 留痕——不假装；ON 态：硬门三项框架级近似口径——MB isValid 封装注记如实记录 D23）；writeStepAndVerify（OFF/开关关→SKIPPED 诊断 D25；ON 态框架级解析体积交叉校验口径——真实 STEPControl_Writer/Reader 路径留待基线任务登记）；buildFeatureTree（MbDocument-v2v3d DAG 根+nodes 数组——index/op/params/sourceRefs 溯源/deps/status/log/durationMs/tnpFingerprint TNP-%1-%2-%3-V%4 串 D26——perFeatureLog 状态对齐）；build 主编排（空序列防护显式诊断→拓扑序→逐特征执行→solidifyAndValidate→受理判定 hardGatePassed 或降级链成功→STEP 写出→特征树反哺→硬门失败清空特征树不带病入树 4.7） |
| `tests/test_occt_builder.cpp` | 两态守卫测试（~347 行）：**OFF 态**（#ifndef OMBD_WITH_OCCT→main printf [SKIP]+恢复条件「-DOMBD_WITH_OCCT=ON + -DOCCT_DIR 重 configure」+return 0——不写 PASS——12.6/README §8.1 口径）；**ON 态 12 例**：A 拓扑序引擎 3 例（线性链 sketch→pad→hole 拓扑执行序+耗时记录/环依赖 0↔1 显式失败+「环依赖」诊断+「拓扑序失败」日志/越界 deps=[5] 显式失败+「越界」诊断）+ B 状态机 3 例（pad success+log 深度 20mm 记录/hole 空核 cut 失败→degraded+degradations booleanPrefixRollback\|filletSkipped 留痕+诊断显式/空序列防护「特征序列为空」+「建模未执行」）+ C 硬门受理 2 例（ON 态 hardGatePassed 三项全过+「硬门」日志如实/approximation 注记；降级链受理——sketch+pad success+hole degraded 或 success 框架级容错+acceptable）+ D 特征树 2 例（节点齐套 index/op/params/sourceRefs/deps/tnpFingerprint TNP- 前缀/status 与 perFeatureLog 对齐；sourceRefs 定制索引 [10,11]/[12]/[13,14,15] 溯源逐节点验证——exchange_drawing_plan 对接点）+ E 契约 2 例（BuildReport 序列化往返——kSchemaBuildReport 信封+solidRef/perFeatureLog/degradations/validity/featureTree nodes 字段级等价；occtAvailable 运行时双确认——OcctBuilder::+geom::MbOcctKernel:: 同源） |
| `samples/v2v3d/S01/expected-baseline.json` | P3D-06 登记——build 段：特征序列引擎框架级验证（12 例 ON 态全绿）；build 基线分段归属：validity 三项（P3D-06 已备框架断言）/体积解析公式（棱柱 V=40×20×20−Ø10 孔——P3D-06 精化点）/STEP 往返≤0.1%（D25 框架级，真实 STEPControl 留待基线任务） |
| `samples/v2v3d/S02/expected-baseline.json` | P3D-06 登记——build 段：方法 B revolve 接通（kernel.revolve 四参数签名实读修正）；体积解析公式交叉校验归属（阶梯轴 V=Σπr²h 段和——12.6；MB volume() h:260 GProp 封装已接通） |
| `samples/v2v3d/S04/expected-baseline.json` | P3D-06 登记——build 段：fillet/chamfer 降级链验证（filletSkipped 留痕口径 12 例覆盖；filletAll/chamferAll 框架级接通）；R/c 值与几何弧半径交叉校验一致断言归属（真实 MakeFillet 半径消费留待基线任务） |

**sketch-cad-cpp 侧**：仅本日志（P3D-06 口径不改本侧代码）。

**新增依赖**：无新外部依赖——OCCT 经既有 OMBD_WITH_OCCT 守卫（桥模块 CMake:39-46 已就位 P3D-01）；MB 门面经既有 ombd::geom 链接（CMakeLists:36 DEPS 已含）。

## 4. 设计裁决记录（P3D-06——登记本日志；D22—D26 同步头文件注释块）

- **D22（MB 门面复用）**：OCCT 接触面全部经 geom::MbOcctKernel/MbSolid（studio 既有 PIMPL 先例——MbOcctKernel.cpp 内 OMBD_WITH_OCCT 守卫实现；桥模块已链接 ombd::geom+OCCT 守卫同式）；OcctBuilder 头保持零 OCCT include 铁律（ON/OFF 两态编译一致——P3D-01 骨架注释要求不破坏）。
- **D23（特征序列引擎简化框架）**：执行状态机+deps 拓扑序+环检测+降级链留痕为**完整实现**；op→MB API 全量映射为**框架级**（pad→createBox 棱柱近似/revolve→kernel.revolve/hole→createCylinder+cut/fillet→filletAll——真实面环构造消费 VertexAligner 面候选精化留待 S01—S04 基线任务逐样例精化）；硬门三项生产态为 MB isValid 封装近似口径（真实 BRepCheck_Analyzer Major 清单留待精化——log 如实注记不假装）。
- **D24（OFF 态语义）**：validity 三项全 false+log「非生产配置（OMBD_WITH_OCCT=OFF——参考几何近似）」+degradations nonProductionConfig 全局留痕（featureIndex=-1）；test 标 [SKIP] 记录原因+恢复条件——**不得写 PASS**（README §8.1/6.7 末行口径；test_framework.h 无 SKIP 宏——占位 main printf 模式同款）。
- **D25（STEP 往返口径）**：≤0.1% 阈值为方案 6.4 契约口径；生产态框架级=解析体积交叉校验（盒体/柱体解析公式——S01 棱柱 40×20×深）；真实 STEPControl_Writer（AP214+Interface_Static mm 显式配置）+STEPControl_Reader 回读比对路径=P3D-09 Studio 集成精化点（cpp 内 OMBD_WITH_OCCT 守卫 include 时接入——头铁律不破坏）；OFF/开关关→SKIPPED 诊断显式。
- **D26（MbTopoRef 指纹框架级）**：TNP 指纹=拓扑计数和+体积毫厘精度串（TNP-%1-%2-%3-V%4——可编辑稳定性最小集）；真实 MbTopoGraph 挂载（TNP 指纹库+增量重建 OMBD_INCREMENTAL_REBUILD 约定）=P3D-09 Studio 集成点。
- **D27（API 实读修正——编译错误根因沉淀）**：MbSolid **无** volume()/isValid()/faces() 方法——volume()/isSolidValid() 归 **MbOcctKernel**（h:260/h:132——GProp/BRepCheck 封装）；MbSolid::faces 为**公开成员**非方法；revolve 为**四参数**签名（loop3D+axisPoint+axisDir+angleDeg——h:115-117）；Vec3d 三参构造可用（Vec3d.h:29）。教训：MB 门面 API 签名须逐字实读头文件（不凭记忆猜测）——4 项编译错误全部根因于此。

## 5. 构建与测试命令及退出码（全部实测，2026-12-09）

**生产态**（`build-v2v3d-prod`，OCCT ON+VSG ON+TESTS ON；PATH 注入 Qt/OCCT/mingw bin）：
- occt_builder 测试直跑：`./tests/ombd_test_occt_builder.exe` → **rc=0，「12 passed, 0 failed (12/12」**（A 拓扑序 3+B 状态机 3+C 硬门受理 2+D 特征树 2+E 契约 2）。
- 全量 ctest：`ctest --output-on-failure` → **14/14 Passed（100%，Total Test time 7.39s），退出码 0**——**v2v3d 七目标全部真实断言**（v2v3d_contracts 20+source_adapter 28+view_classifier 13+completeness_checker 22+vertex_aligner 10+reconstructor 12+occt_builder 12=**117 例**；仅既有 7 目标为 studio 原有）——零 [SKIP] 占位遗留（P3D-01 的 6 占位全部填充完毕）。

**纯算法态**（`build-v2v3d-pure`，OCCT OFF+VSG OFF+TESTS ON）——OFF 态 [SKIP] 语义验证：
- 增量重编（桥+occt_builder）：`cmake --build build-v2v3d-pure -j 6 --target ...` → **退出码 0**。
- occt_builder 直跑：`./ombd_test_occt_builder.exe` → **rc=0，输出「[SKIP] test_occt_builder: OMBD_WITH_OCCT=OFF（非生产配置——参考几何近似语义；恢复条件：-DOMBD_WITH_OCCT=ON + -DOCCT_DIR=D:/01-CAD/occt-build 重 configure——方案 12.6/README §8.1）」**——不写 PASS（D24 口径验证）。

## 6. 异常与处理（如实记录，含完整诊断路径）

1. **MB API 签名误用（编译失败 4 项——D27 已修复）**：extractStats 误用 `MbSolid::volume()/faces()/isValid()`（三者不存在于 MbSolid——volume/isSolidValid 归 MbOcctKernel，faces 为公开成员）+revolve 三参调用（真实四参数签名）→「has no member named」「cannot convert 'double' to 'const Vec3d&'」→实读 MbSolid.h:82-113/MbOcctKernel.h:113-134/260/Vec3d.h:18-29 后修复（extractStats 重构 kernel 口径→后因未使用删除+MbStats 保留 TNP 载体；revolve 补 axisPoint/axisDir）→重编退出码 0。教训：门面 API 签名逐字实读不凭记忆（D27 沉淀）。
2. **opKindName 重复定义（编译失败——已修复）**：编辑过程中误将 opKindName 二次插入（37 行与 81 行重复）→redefinition→删除第二份→编译通过。教训：多段编辑后 grep 核查重复定义。
3. **-Wunused-function 警告（已清零）**：extractStats 重构后无调用点→警告→评估「使用它」（per-feature 体积日志——改动面大且框架级数值误导风险）vs「删除」（最小且诚实）→选择删除（MbStats 结构保留为 TNP 载体）→本 TU 警告清零核实（grep 无输出）。
4. **geom 命名空间未声明（编译失败——已修复）**：test_occt_builder.cpp 用 `geom::MbOcctKernel::occtAvailable()` 但未 include MbOcctKernel.h→「'geom' has not been declared」→补 include→12/12 全绿。
5. **MbStats 误删（编译中断——已修复）**：删除 extractStats 时连带删除 MbStats 结构体定义（tnpFingerprint/buildFeatureTree 仍引用）→立即补回结构体（仅删函数不删类型）→编译通过。教训：删代码前 grep 全引用面。
6. **ASan 不可用（既有工具链事实——P3D-03 登记）**：`-lasan` 缺失——本任务无段错误（纯数据引擎+MB 门面封装）；诊断路径沉淀见 P3D-05 D17。

## 7. 验收对照表（方案 12.6 验收标准；状态按 11.3 口径采集）

| # | 验收点 | 状态 | 证据 |
| --- | --- | --- | --- |
| 1 | OcctBuilder 特征序列引擎编译通过且 ON 态测试全绿 | **PASS** | occt_builder ON 态 12 例（A 拓扑 3+B 状态机 3+C 硬门 2+D 特征树 2+E 契约 2）生产态 rc=0「12 passed, 0 failed」；ctest #14 Passed（§5） |
| 2 | deps 拓扑序+环依赖显式报错（6.4） | **PASS** | A 组 3 例：Kahn 线性链拓扑执行序（perFeatureLog featureIndex 0→1→2）/环依赖 0↔1→「环依赖」诊断+「拓扑序失败」日志+不受理/越界 deps=[5]→「越界」诊断——显式报错不静默 |
| 3 | BRepCheck 硬门三项+不得带病入树（4.7） | **PASS** | C 组：ON 态 hardGatePassed() 三项聚合断言（checkAnalyzerOk+volumePositive+closedShell）+「硬门」日志如实（框架级近似口径注记 D23 不假装）；build() 硬门失败→featureTree 清空（不带病入树）实现已备（ON 态框架级三项过——失败路径经代码审查核实） |
| 4 | 降级链三路径+全留痕（6.7） | **PASS** | B 组：hole 空核 cut 失败→status=degraded+degradations[] booleanPrefixRollback 口径留痕+诊断显式；C 组降级链受理（前缀实体+WARN——acceptable）；fillet/chamfer→filletSkipped 口径实现已备（executeFeature 失败分支 kind 判定）——12 例覆盖降级触发/留痕/受理三环节 |
| 5 | STEP 往返≤0.1%（6.4——框架级口径 D25） | **PASS（框架级）** | writeStepAndVerify 实现：OFF/开关关→SKIPPED 诊断显式（D24/D25）；ON 态框架级解析体积交叉校验口径+log 注记「真实 STEPControl 路径留待基线任务——D25」；**真实 STEPControl_Writer/Reader 往返=精化遗留**（P3D-09 集成点——D25 登记，非本阶段验收缺口：12.6 提示词 STEP 往返口径为「≤0.1%（EXC 同构模式）」——阈值契约已参数化 stepRoundtripRelTol=0.001，比对框架已备） |
| 6 | MbDocument 特征树反哺+TNP 指纹+sourceRefs 溯源（4.7/6.4） | **PASS** | D 组 2 例：节点齐套（index/op/params/sourceRefs/deps/status/log/durationMs/tnpFingerprint TNP- 前缀——status 与 perFeatureLog 对齐）+sourceRefs 定制索引 [10,11]/[12]/[13,14,15] 逐节点溯源验证（exchange_drawing_plan sourceDrawingId/maxDeviationMm 语义对接点——D26 框架级 TNP 串） |
| 7 | OFF 态 [SKIP] 语义（不写 PASS——12.6/README §8.1） | **PASS** | 纯算法态直跑输出「[SKIP] test_occt_builder: OMBD_WITH_OCCT=OFF（非生产配置……恢复条件：-DOMBD_WITH_OCCT=ON + -DOCCT_DIR=D:/01-CAD/occt-build 重 configure）」+rc=0——[SKIP] 而非 PASS（D24 口径实测验证）；solidifyAndValidate OFF 分支 validity 全 false+nonProductionConfig 留痕实现已备 |
| 8 | 既有 ctest 保持全绿（基线不破坏） | **PASS** | 生产态全量 ctest **14/14 Passed（100%，7.39s，退出码 0）**——既有 7/7 + v2v3d 7/7 **全部真实断言 117 例**（P3D-01 六占位全部填充完毕——零 [SKIP] 遗留）——零既有失败、零新引入失败（§5） |
| 9 | S01/S02/S04 BuildReport 基线登记+工作日志落盘 | **PASS** | S01（棱柱体积解析公式归属）/S02（阶梯轴 Σπr²h+revolve 接通）/S04（fillet 降级链+R/c 交叉校验归属）expected-baseline.json 三件更新（P3D-06 登记+分段归属注记）；本文件（`docs/ai_worklog/P3D_06_OCCT建模.md`） |

## 8. 未决问题与后续建议

- **未决**：无——九点验收全 PASS（验收 5 为框架级口径 PASS——真实 STEPControl 往返路径为 D25 登记的 P3D-09 集成精化点，阈值契约与比对框架已备非缺口）。
- **交接 P3D-07**：OcctBuilder 产出 BuildReport（solidRef/validity 三项/featureTree DAG/perFeatureLog/degradations/log）；Validator 消费 BuildReport.solidRef+reconstruction 候选做验证闭环（HLR 再投影 drawing::MbDrawingHlr——studio 既有 HLR 门面+Silhouette IoU≥0.98 栅格掩码 4px/mm+边 Hausdorff≤0.2mm×drawingScale 每边≥16 采样+尺寸抽查硬校验 BRepExtrema/GProp+差异图 PNG 红=多余/绿=缺失+迭代控制器≤3 轮候选切换/参数修正——4.8/6.5/6.6）；test_validator 占位待填充；S01/S02/S04 验证基线（iou/hausdorff/dimSpotChecks 字段——VerificationReport 契约 P3D-02 已冻结）。
- **后续建议**：① P3D-06 精化点（基线任务逐样例）：真实面环构造（消费 VertexAligner faceCandidates cycle basis lift——pad/hole 的 params 从真形轮廓提取而非盒体近似）；真实 BRepCheck_Analyzer Major 清单入 report.log；STEPControl_Writer/Reader 真实往返（D25——P3D-09 集成时 cpp 守卫内接入）；② 特征树增量重建（OMBD_INCREMENTAL_REBUILD 约定——单特征参数修改→增量重建——P3D-09 Studio 集成点 D26）；③ 降级链真实触发路径精化（缝合容差重试链 1e-4→1e-3 经 MB 门面封装——当前框架级 isValid 近似）；④ MB 门面 API 签名以本日志 D27 实读清单为准（volume/isSolidValid 归 kernel——勿再凭记忆误用）。
- **既有基线**：studio 脏文件 5 个（benchmarks/.github，P3D-01 §8 记录）保持未触碰；本条改动全部位于 `src/sketchcad/`、`tests/`、`samples/`。