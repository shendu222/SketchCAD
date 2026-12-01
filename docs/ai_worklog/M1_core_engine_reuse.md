# M1 核心引擎复用与服务化 — 工作记录

> 日期：2026-11-30
> 范围：让 Web/后端真正复用 PC 核心引擎 `sketchcad_core`，不再重写命令语义。
> 说明：本文是基于代码证据的公开工作记录与决策摘要，不包含系统提示词或内部隐藏配置。

## 1. 后端未链接 core 的依据

- `backend/CMakeLists.txt`（修改前）只定义 `sketchcad_backend_core`，链接 `Qt6::Core`，未出现 `sketchcad_core`。
- `backend/CMakeLists.txt:27`（修改前）把 `backend/src/GeometryCommandAdapter.cpp` 编入后端库；该文件 `execute()` 自行解析 `line/circle/rect/stdpart`，`stdpart` 返回固定示意线段 `Pt{0,0}→Pt{8,4}`（`GeometryCommandAdapter.cpp:79-82`）。
- `backend/src/CoreEngineAdapter.cpp`（修改前）为 `StubCoreEngineAdapter`，只返回带 `specification` 的占位图元，没有真实坐标。
- 主工程 `CMakeLists.txt:234-247` 已存在 `sketchcad_core` 静态库，链接 Qt Core/Gui/Qml/Sql/Network/CMake 所需组件；核心源码无 QtWidgets 依赖，具备服务端复用条件。
- 因此“命令语义分叉”的事实是：后端没有调用 `CommandInterpreter`，而是另写了一套 4 命令解析器。

## 2. 选择链接 `sketchcad_core` 并照搬 hosting ABI 范式的理由

- `sdk/include/SketchCAD/hosting_abi.h:93-113` 已定义 `exec_command`、`set_tool`、`command_names` 的纯 C ABI；`src/host/SketchCadHosting.cpp:625-668` 已验证“宿主只交换 UTF-8 JSON 字节 + 命令文本，核心引擎完整留在库内”的模式。这是项目内已有的、被验证过的复用范式，比新造适配层风险更低。
- 采用在主工程新增 `SKETCHCAD_CORE_ONLY` 选项（默认 OFF）的方式，后端以 `add_subdirectory` 引入根工程、只构建 `sketchcad_core` 及其依赖；桌面默认构建不受影响。
- 后端新增 `CoreEngineAdapter`，内部持有 `SketchCAD::SketchModel` 与 `SketchCAD::CommandInterpreter`，直接调用 `CommandInterpreter::execute(line)`；命令注册、别名展开、参数解析、stdpart 模板生成全部来自 PC 核心。
- 被否决方案：继续扩展 `GeometryCommandAdapter` 的命令解析表（仍是第二套语义）；把 core 源码列表复制到后端（重复维护、违背 DRY）；直接调用 hosting ABI 动态库（引入额外部署边界，且后端本身就是进程内服务）。

## 3. 几何投影方案取舍

- 采用“直接读取 `SketchModel::elements()` 并投影为既有 `geometryJson`”的方案：只做类型名映射、点坐标提取、半径与包围盒输出，不重新计算几何。
- 映射覆盖 `ElementType` 全部 20 类；`Arc` 按起止角采样 24 段、`Ellipse` 按长短半轴与旋转采样 48 段，其余图元直接输出 `pts`。
- `Circle` 输出 `radius` 与 `x1/y1/x2/y2` 包围盒，兼容 WebGL `positions()` 的圆渲染分支。
- `stdpart` 命令执行后由 PC 的 `StdPartInstance::render()` 产生真实模板图元；投影时给这些图元打上 `source=sketchcad-core/stdpart` 与 `specification` 标记，便于前端识别来源。
- 被否决方案：用 `elementToJson(e)` 的完整存盘 JSON 直接作为 `geometry.elements`（字段与 WebGL 契约不兼容）；在后端按命令名重新构造图元（等于重写语义）。

## 4. 修改文件清单

- `CMakeLists.txt`：新增 `SKETCHCAD_CORE_ONLY` 选项；`find_package` 补充 `Gui`、`Network`；GUI/App/Plugin/资源/COM 目标置于 `if(NOT SKETCHCAD_CORE_ONLY)` 守卫内。
- `backend/CMakeLists.txt`：以 `add_subdirectory` 引入根工程并置 `SKETCHCAD_CORE_ONLY=ON`；`sketchcad_backend_core` 链接 `sketchcad_core`；移除 `GeometryCommandAdapter.cpp` 编译项；后端可执行与测试链接 `Qt6::Gui`。
- `backend/src/CoreEngineAdapter.h/.cpp`：用 pimpl 实现 `CoreEngineAdapter`，内部持有 `SketchModel + CommandInterpreter`，负责 JSON 投影；替换原 Stub。
- `backend/src/BackendServices.h/.cpp`：成员由 `GeometryCommandAdapter` 改为 `CoreEngineAdapter`；`initialize()` 中设置 `SKETCHCAD_COMMAND_CATALOG`，保证核心命令目录与后端网关同源。
- `backend/src/main.cpp`、`backend/tests/backend_contract_test.cpp`：无显示服务时设置 `QT_QPA_PLATFORM=offscreen`，改用 `QGuiApplication`。
- `backend/tests/backend_contract_test.cpp`：新增命令目录覆盖、line/circle/rect/stdpart 几何逐项断言；危险命令“确认后执行”改用核心可成功的 `clear`（原 `delete all` 在 PC 语义下要求数字 id）。
- `docs/ai_worklog/M1_core_engine_reuse.md`：本记录。
- 未删除 `backend/src/GeometryCommandAdapter.{h,cpp}`，但它已不再参与构建或运行，避免无必要的文件删除。

## 5. 构建/测试命令、退出码与关键输出

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cmake -S backend -B build-backend -G Ninja` | 0 | Configure/Generate 成功 |
| `cmake --build build-backend` | 0 | 132 步全部完成，`libsketchcad_core.a` 与后端可执行链接成功 |
| `PATH="/c/Qt/6.10.1/mingw_64/bin:/c/Qt/Tools/mingw1310_64/bin:$PATH" ctest --test-dir build-backend --output-on-failure` | 0 | `1/1 Test #1: backend_contract ... Passed`，100% tests passed |
| `./backend_contract_test.exe`（带 PATH） | 0 | 40 项全 PASS，含 `gateway catalog covers all PC core commands`、`line coordinates match PC core output`、`circle radius and bounds match PC core output`、`rect coordinates match PC core output`、`stdpart generates real template elements through PC core` |
| `python backend/tests/http_contract_test.py`（带 PATH） | 0 | 16 项全 PASS，HTTP API 契约不变 |
| `cmake -S . -B build -G Ninja` | 0 | 桌面工程配置成功，COM 自动化服务器仍纳入构建 |
| `cmake --build build` | 0 | 桌面目标增量构建成功 |

## 6. 未解决问题与恢复条件

- `python tests/baseline/baseline_snapshot.py verify` 当前报告 `[FAIL] file hash changed: CMakeLists.txt`。原因是本次按需求有意修改了根构建脚本新增 `SKETCHCAD_CORE_ONLY` 选项；桌面运行行为未变（configure/build 均 PASS）。恢复条件：由项目基线维护流程确认并刷新基线快照中的 `CMakeLists.txt` 哈希，不应在无确认情况下直接篡改冻结基线。
- 后端几何响应目前投影当前 `SketchModel` 中的全部图元，而不是“仅本次命令新增图元”；这与桌面命令行作用于当前文档的语义一致，但 Web 前端仍以整幅替换方式消费。若后续 Web 需要增量更新，应在 M2/M6 中统一契约，不应在 M1 另造一套。
- `GeometryCommandAdapter.{h,cpp}` 仍留在源码树但未参与构建；后续清理需在确认无外部引用后单独执行。
