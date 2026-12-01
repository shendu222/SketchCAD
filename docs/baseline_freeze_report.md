# P9-01 现状版单机基线冻结报告

> 执行日期：2026-11-28  
> 执行目标：冻结当前桌面程序的单机行为，建立可重复执行的基线构建、快照与回归脚本。  
> 执行范围：仅新增测试脚本、快照与本报告；未修改任何既有业务源码、配置、资源或构建脚本。

## 1. 执行状态汇总

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 基线构建成功，退出码为 0 | `PASS` | CMake 配置输出；`ninja ... SketchCAD SketchCadPlugin -j 1` 增量构建输出，见 `tests/baseline/logs/baseline_run.log` |
| 单机回归检查全部通过 | `PASS` | `tests/baseline/run_baseline.ps1 -SkipBuild -Smoke` 第二次执行退出码 0 |
| 命令目录、标准件目录、AI/命令源码未被本次改动修改 | `PASS` | `tests/baseline/snapshots/baseline_snapshot.json` 两次校验一致；Git 状态无已跟踪文件变更 |
| 回归脚本可重复执行并得到一致结果 | `PASS` | 首次 `capture` 与第二次 `verify` 均退出码 0 |
| 基线报告包含功能、命令、AI、标准件、测试命令和证据 | `PASS` | 本报告第 2—7 章 |
| 未发生不可逆删除、工作区外修改或未授权提交 | `PASS` | 未执行 commit/push；仅新增 `docs/`、`tests/baseline/` 文件 |
| 运行时 `stdpart` 180 图元自动回归 | `SKIPPED` | 工程无独立 CLI 与现成测试程序；README 记载该基准，但本次未搭建 GUI 会话级自动执行器 |

无 `FAIL` 项。`SKIPPED` 项不影响“本次未修改基线”的判定，但后续阶段如需自动化行为回归，应补充宿主会话或 GUI 自动化执行器。

## 2. 环境与工具链

| 项目 | 实际值 |
| --- | --- |
| 工程 | `d:/01-CAD/02-avticationCAD/sketch-cad-cpp` |
| 工程版本 | `1.3.6`（`CMakeLists.txt:7`） |
| 操作系统环境 | Windows / PowerShell |
| CMake | `3.31.3`；构建使用 `C:\Qt\Tools\CMake_64\bin\cmake.exe` |
| Ninja | `C:\Qt\Tools\Ninja\ninja.exe` |
| 编译器 | Qt 自带 MinGW-w64 GCC `13.1.0`（`C:\Qt\Tools\mingw1310_64\bin\g++.exe`） |
| Qt | `6.10.1 mingw_64`（`C:\Qt\6.10.1\mingw_64`） |
| 构建类型 | Release |
| 构建目录 | `build/`（本次新建，未覆盖既有目录） |

首次 CMake 配置在未显式传入编译器路径时失败（`No CMAKE_CXX_COMPILER could be found`）；按 `build.sh` 的既有约定补齐 MinGW PATH 与 `-DCMAKE_C_COMPILER/-DCMAKE_CXX_COMPILER` 后配置成功。该失败属于环境调用方式问题，不是源码缺陷。

## 3. 功能边界登记

| 子系统 | 基线入口 | 说明 |
| --- | --- | --- |
| 桌面 UI | `src/ui/MainWindow.cpp`、`src/ui/CommandPalette.cpp`、`src/ui/CommandLine.cpp`、`src/ui/OptionsDialog.cpp` | 主窗口、命令面板/命令行、语言切换与选项 |
| 核心几何与图层 | `src/core/Element.cpp`、`src/core/Layer.cpp`、`src/core/CadFormats.cpp` | 图元、图层、JSON/DXF/STEP/DWG 数据转换 |
| 命令体系 | `src/core/Commands.h`、`src/core/Commands.cpp`、`src/core/CommandInterpreter.cpp`、`src/core/CommandCatalog.cpp`、`config/command_catalog.json` | 注册表、解释器、命令目录元数据 |
| 标准件 | `src/core/StdPartCatalog.cpp`、`src/core/StdPartTemplate.cpp`、`src/core/StdPartInstance.cpp`、`data/stdpart/` | 模板解析、参数化生成、实例渲染 |
| AI 助手 | `src/ai/NlAssistant.cpp`、`src/ai/MockProvider.cpp`、`src/ai/OpenAiProvider.cpp`、`src/ai/tooldefs.cpp` | 意图识别、工具调用、裸命令解码、云端 provider |
| 多语言 | `src/core/I18n.cpp`、`src/core/I18nDict.cpp`、`resources/translations/sketchcad_en.ts`、`resources/i18n/{zh,en}/` | 中文源语言、英文译文、图片资源 |
| 导入导出 | `src/core/CadFormats.cpp`、`src/ui/MainWindow.cpp`、`src/com/SketchCADComServer.cpp` | DXF/DWG/STEP/JSON/PDF 导出与导入入口 |
| SDK / 宿主 ABI | `sdk/include/SketchCAD/hosting_abi.h`、`src/host/SketchCadHosting.cpp` | `ombd_sketchcad_*` 纯 C ABI |
| 构建与发布 | `CMakeLists.txt`、`build.sh`、`packaging/` | CMake/Ninja 构建、打包、安装包 |

现状版单机行为冻结边界：上述入口的既有调用方式、默认配置、命令语义、AI 理解规则、标准件模板和生成结果均不得因 Web 版、Android 版或协同适配改造而变化。联网协同只能作为独立适配层接入。

## 4. 命令基线

- 权威元数据源：`config/command_catalog.json`，文件自述为 help / AI 提示词 / 补全 / 面板的唯一命令元数据源。
- 命令总数：**223**。
- 基线 SHA-256：`2200f980b4c340f17a925d1d64ede4259b9521a650f89733ba8a973b15d7f42a`。
- 完整命令名清单已写入 `tests/baseline/snapshots/baseline_snapshot.json` 的 `metrics.command_keys`。
- 代表性命令：`stdpart`、`line`、`circle`、`circle3p`、`arc`、`ellipse`、`rect`、`poly`、`move`、`rotate`、`scale`、`offset`、`trim`、`fillet`、`arrayrect`、`arraypolar`、`join`、`qselect`、`dim`、`layer`。
- 插件 ABI 导出的命令名数量：**223**，与命令目录一致；输出 SHA-256：`9c31a04866deb4bafab197c7392860121d4b3e97e8203c38a5f619475148ed42`。

## 5. AI 行为基准

冻结依据：`src/ai/NlAssistant.cpp`、`src/ai/MockProvider.cpp`、`src/ai/OpenAiProvider.cpp`、`src/ai/tooldefs.cpp`。

| 行为 | 基线说明 |
| --- | --- |
| 标准件意图优先 | `MockProvider.cpp` 对“绘制一个 T 形槽用螺栓 M10X100”优先识别为标准件意图，不拆成“T 形槽 + 螺栓”通用分步绘图 |
| 工具调用 | AI 主要动作入口为 `runSketchCommand(line)`；调用链最终进入 `CommandInterpreter::execute()` |
| 结构化 JSON | `NlAssistant.cpp` 将结构化 JSON 绘图指令转换为合法命令后执行 |
| 裸命令 | `decodeBareCommandLine()` 仅接受已注册命令；AI 面板直接输入命令时立即执行 |
| 系统提示词 | `buildSystemPrompt()` 以 `CommandCatalog::entries()` 注入命令目录，命令注册表是合法性权威来源 |
| 危险命令 | 通过白名单、权限校验或二次确认约束，不允许模型绕过命令体系直接改图 |

AI 源码 SHA-256：`src/ai/NlAssistant.cpp` = `849a851edff4eac3d4bcd7ac807b3554caec134c20edd7bee813c4ac36e845fc`；`src/ai/MockProvider.cpp` = `c8307b84c4e00b444df763930b3def2ec324ca513d7acd93c76853cc9155478c`。

`README.md:268` 记载命令链路基准：`stdpart` 工具调用 / 裸命令 / AI 面板直输均能生成 **180 图元**并适配视图。由于当前精简源码工程不含独立 CLI 和现成 GUI 自动化执行器，本次未自动执行该运行时基准，状态记为 `SKIPPED`；后续 P9-02 建立适配层时可补充宿主会话执行器，将其升级为可重复自动回归。

## 6. 标准件结果基准

- 目录：`data/stdpart/stdpart_catalog.json`，分类数 **193**，SHA-256：`539d2e2134229c4d8e73d7f64841b4d1118c24e36a3aee60217c37244a2b327c`。
- 图库索引：`data/stdpart/stdpart_index.json`，SHA-256：`c07ad0e6c21b1253f5bd1491976447b60fae79ae46713ded08fa45c90b0f327a`。
- 参数化入口：`StdPartCatalog::load/generate()`、`StdPartTemplate::render()`、`StdPartInstance::render()`。
- 确定性依据：`src/core/StdPartInstance.h:4-5` 明确同一 JSON 在任何机器上渲染结果确定一致。
- 命令入口：`src/core/Commands.cpp` 中 `stdpart` 命令示例为 `stdpart T形槽用螺栓 M10X100`。

本次通过目录哈希和源码哈希冻结标准件结果基准；运行时几何快照仍需后续会话级执行器补充，未伪造为 `PASS`。

## 7. 测试脚本、命令与结果证据

### 7.1 新增文件

| 文件 | 用途 |
| --- | --- |
| `tests/baseline/baseline_snapshot.py` | 捕获/校验文件哈希、命令清单指标、插件 ABI 自检与命令名输出 |
| `tests/baseline/run_baseline.ps1` | 一键配置/增量构建、快照校验、离屏冒烟 |
| `tests/baseline/snapshots/baseline_snapshot.json` | 基线快照产物 |
| `tests/baseline/logs/baseline_run.log` | 执行日志 |
| `docs/baseline_freeze_report.md` | 本报告 |

### 7.2 执行过的命令

1. CMake 配置：

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S "d:/01-CAD/02-avticationCAD/sketch-cad-cpp" -B "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build" -G Ninja -DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe -DCMAKE_C_COMPILER=C:/Qt/Tools/mingw1310_64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
```

退出码：`0`。

2. 主目标构建：

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\Ninja\ninja.exe" -C "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build" SketchCAD -j 1
```

结果：`build/SketchCAD.exe` 生成。

3. 基线捕获与离屏冒烟：

```powershell
& "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/baseline/run_baseline.ps1" -Capture -Smoke
```

退出码：`0`。输出摘要：`tracked_files=16 missing=0`、`commands=223 stdpart_categories=193`、`abi_status=PASS`、离屏进程稳定驻留 5 秒。

4. 重复校验：

```powershell
& "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/baseline/run_baseline.ps1" -SkipBuild -Smoke
```

退出码：`0`。输出摘要：`baseline snapshot verified`、离屏进程再次稳定驻留 5 秒。

### 7.3 插件 ABI 自检

`SketchCadPlugin.dll` 已构建并通过 ctypes 调用自检：

- `ombd_sketchcad_self_check` 返回 `0`。
- 输出：`abi=2`、`qt=395777`、`dwg=unavailable`、`dwgDir=`。
- `ombd_sketchcad_command_names` 返回 `0`，命令数 `223`。

`dwg=unavailable` 表示当前构建目录未部署外部 LibreDWG 转换器，不影响单机默认行为基线；后续按 `build.sh mysql-plugin` 同类方式部署外部工具后再做 DWG 专项验证。

### 7.4 编译质量说明

CMake 已对插件目标启用 `-Wall -Wextra`；README 记载零警告基线。本次主目标首次完整编译由后台任务执行，未归档完整编译 stdout；随后通过 `run_baseline.ps1` 的增量构建与插件构建未出现警告输出。完整警告复现需在干净构建目录内重跑并将 stdout/stderr 归档；该项记为 `SKIPPED`，不作为本次改造引入问题。

## 8. 多语言、导入导出与历史失败说明

- 多语言：中文为源语言，英文译文位于 `resources/translations/sketchcad_en.ts`，编入 `:/i18n/sketchcad_en.qm`；词典固化在 `src/core/I18nDict.cpp`；图片资源按 `resources/i18n/zh/` 与 `resources/i18n/en/` 分离。
- 导入导出：`CadFormats.cpp` 提供 JSON/DXF/STEP/DWG 纯数据入口；`MainWindow.cpp` 与 `SketchCADComServer.cpp` 提供 UI/自动化入口。其源码哈希已纳入快照。
- 历史失败：当前精简源码工程不含 `SketchSelfTest` 测试程序与测试数据；`RELEASE_NOTES.md` 记载过历史自测 `3688/0`，但在当前源码树不可复现。本次没有可对照的历史失败项，也未通过放宽断言掩盖任何问题。

## 9. 工作区变更与交接信息

执行前 Git 状态：仅 `?? docs/`。  
执行后新增：`docs/baseline_freeze_report.md`、`tests/baseline/baseline_snapshot.py`、`tests/baseline/run_baseline.ps1`、`tests/baseline/snapshots/baseline_snapshot.json`、`tests/baseline/logs/baseline_run.log`。  
已跟踪文件修改：无。未执行 commit、push、不可逆删除或工作区外修改。

交接给 `P9-02` 的输入：

- 本报告路径：`docs/baseline_freeze_report.md`。
- 回归脚本：`tests/baseline/run_baseline.ps1`。
- 快照文件：`tests/baseline/snapshots/baseline_snapshot.json`。
- 基线测试命令：本报告第 7.2 节。
- 基线结论：现状版单机行为、命令目录、AI 规则、标准件目录与多语言资源已冻结；后续任何改动可通过重复运行回归脚本发现差异。

若本条任一 `FAIL` 未修复，不得进入 `P9-02`。当前无 `FAIL`。
