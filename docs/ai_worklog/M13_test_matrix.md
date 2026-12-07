# M13 测试与验收矩阵 — 工作记录

> 日期：2026-12-01
> 范围：三输入 × 三模式 × 多用户协同验收矩阵、现有覆盖盘点、缺口补齐、验收报告生成器与全量验证。
> 说明：本文只记录可公开内容与基于代码证据的推理摘要，不含系统提示词或隐藏配置。

## 1. 现有测试覆盖清单与缺口证据

### 1.1 覆盖清单（证据 = 实际存在的测试文件/目标）

| 层 | 位置 | 覆盖内容 | 注册方式 |
| --- | --- | --- | --- |
| 后端契约 | `backend/tests/backend_contract_test.cpp` | HTTP `/v1` 契约（登录/命令/提交/确认/移交/冲突/审计） | `ctest` 目标 `backend_contract` |
| 协同服务契约 | `tests/server/server_contract_test.cpp` | 提交/幂等去重/确认/拒绝/移交/admin 覆盖/导出/回滚/并发/审计 | 独立二进制 `build/server_contract/server_contract_test.exe` |
| 桌面适配器契约 | `tests/collab/adapter_contract_test.cpp` | `ICollabAdapter` 字段保真、默认关闭不建协同 | `build/collab_contract/adapter_contract_test.exe` |
| 迁移静态校验 | `tests/server/migration_002_static_test.py` | 历史不可变/审计只追加/索引/schema_migrations 注册 | `python` |
| MySQL 集成 | `tests/server/mysql_integration_test.py` | 真实 DB 迁移与读写（需凭据） | `python`（当前 BLOCKED） |
| 桌面协同 E2E | `tests/collab/desktop_collab_e2e.cpp` + `run_desktop_collab_e2e.py` | 桌面端闭环 | 独立二进制 |
| Web 单测 | `web/tests/*.test.ts`（11 文件） | api/commands/conflict/drawing_pipeline/history/interaction/menu/menu_ui/permissions/state/ui_permissions/webgl | `npm test`（Vitest） |
| Web E2E | `web/tests/e2e/dual-client.e2e.mjs` | 三客户端 + AI 提交确认 + 鼠标绘制 + 菜单/命令行一致性 + reject/transfer/save/export/history/audit | `npm run e2e` |
| 单机基线 | `tests/baseline/baseline_snapshot.py` | 命令数 223/标准件类目 193/ABI | `python ... verify` |
| 验收矩阵 | `tests/acceptance_matrix.py` | 22 个验收点 PASS/FAIL/SKIPPED/BLOCKED | `python` |

### 1.2 缺口证据（引用自验收报告）

- `docs/desktop_collab_report.md:229-233`：MySQL 真实持久化 BLOCKED；GUI 截图回归缺失；网络错误文案本地化缺失；**Web E2E 只覆盖 confirm，缺 reject/transfer**。
- `docs/final_integration_acceptance_report.md:191-197`：MySQL 集成 BLOCKED；Android 真机/Espresso SKIPPED；**三端像素对照 SKIPPED**；Web 容器部署 SKIPPED。
- 本轮核实：`dual-client.e2e.mjs` 此前确无 reject/transfer/save/export/history/audit 面板断言（已在本轮补齐）。
- 弱网重试：Web 端依赖 1200ms 轮询 `refresh` 做隐式重试（E2E 多客户端同步即依赖此机制），无专门断网/弱网注入测试；作为轻微缺口记录，不单独标 BLOCKED。

## 2. 三输入 × 三模式 × 多用户矩阵维度设计

- **三输入（Web 端同一 M2 命令总线的三条路径）**：`mouse/canvas`（`{source:'canvas'}`）、`menu`（`{source:'menu'}`）、`command-line`（`{source:'command-line'}`）。三者最终都收敛到 `bus.runToken(token, context)` → `api.executeCommand`，故“结果一致”是构造性保证，用单测锁分派、E2E 锁同后端结果。
- **三模式**：单机（桌面开关关闭、无协同、基线不变）、联机协同（`CollabServerService` + `InMemoryCollabRepository` 事务语义）、Web（浏览器不直写正式图纸，经 M2/M9 提交确认）。证据见 `docs/ai_worklog/M12_modes_deployment.md`。
- **多用户**：主客户端/非主客户端/admin 权限矩阵；三客户端 rebase 后互不覆盖；拒绝/移交/冲突拒绝。
- 判定规则（见第 4 节）驱动每条验收点的状态，未执行项不得写 PASS。

## 3. 新增用例清单与断言依据

本轮（M13）新增/修改的测试与脚本：

| 用例 | 断言依据 | 状态 |
| --- | --- | --- |
| `dual-client.e2e.mjs`：`runCommandVia`（菜单 vs 命令行一致） | 同一 token `select_all` 两条路径 `statusMessage` 相同 | PASS |
| `dual-client.e2e.mjs`：history 面板 | `.history-item` 行数 > 0，状态含 `immutable version` | PASS（5 行） |
| `dual-client.e2e.mjs`：audit 面板 | `.audit-item` 行数 > 0，状态含 `audit record` | PASS（12 条） |
| `dual-client.e2e.mjs`：reject | 非主客户端提交后主客户端拒绝，`revision` 不变且状态置 `rejected` | PASS |
| `dual-client.e2e.mjs`：transfer | 移交后 `mainClientId` 变更，新主客户端可提交并确认推进 `revision` | PASS |
| `dual-client.e2e.mjs`：save | 保存后 `revision` 递增，状态 `saved formal version` | PASS |
| `dual-client.e2e.mjs`：export | 导出产生 `exported revision` 状态 | PASS |
| `web/tests/menu_ui.test.ts`：mock 类型化 | 修正 `vi.fn` 参数类型，消除 `tsc --noEmit` TS2493 | PASS |
| `tests/acceptance_matrix.py`（新增） | 统一输出 22 验收点 PASS/FAIL/SKIPPED/BLOCKED + 证据 | PASS（退出码 0） |

断言依据统一遵循：PASS 只给已执行且通过的命令/测试；未执行项标 SKIPPED/BLOCKED。

## 4. 验收状态判定规则

- **PASS**：对应命令/测试已实际执行且退出码 0（或断言全过）。
- **FAIL**：已执行但断言失败或退出码非 0（本仓库当前无 FAIL）。
- **SKIPPED**：环境不具备（无显示/无截图比对工具/无 Android 设备），但有替代证据，恢复条件明确。
- **BLOCKED**：依赖外部资源（MySQL 凭据、Docker Desktop daemon），恢复条件明确。
- 一律附证据（文件路径、命令、测试名）；不得把未执行项写为 PASS。

## 5. 修改文件清单

- `web/tests/e2e/dual-client.e2e.mjs`：新增 M13 reject/transfer/save/export/history/audit 断言与 `runCommandVia` 助手；修正 audit/history 等待片段与 reject 状态断言、transfer 前的同步。
- `web/tests/menu_ui.test.ts`：mock 参数类型化，消除 `tsc` 报错。
- `tests/acceptance_matrix.py`（新增）：统一验收报告生成器。
- `docs/ai_worklog/M13_test_matrix.md`：本记录。

（M13 不新增产品代码；桌面 GUI 截图回归与三端像素对照因无显示/设备环境未实现，已标 SKIPPED 并保留替代证据。）

## 6. 验证命令、退出码与关键输出

| 命令 | 退出码 | 关键输出 |
| --- | --- | --- |
| `cmake --build build-backend` | 0 | `ninja: no work to do`（无改动） |
| `ctest --test-dir build-backend --output-on-failure` | 0 | `1/1 Test #1 backend_contract Passed`，`100% tests passed` |
| `build/server_contract/server_contract_test.exe` | 0 | 全 `[PASS]`，含 `export file content comes from formal version`、`rollbacks recorded`、`completed without network or database` |
| `build/collab_contract/adapter_contract_test.exe` | 0 | 全 `[PASS]`，含 `skeleton disabled by default config`、`completed without network or database` |
| `python tests/baseline/baseline_snapshot.py verify` | 0 | `commands=223 stdpart_categories=193 abi_status=PASS` |
| `python tests/server/migration_002_static_test.py` | 0 | 全 `[PASS]`（历史不可变/审计只追加/索引/schema 注册） |
| `python tests/server/mysql_integration_test.py` | 2 | `[BLOCKED] missing database credentials: SKETCHCAD_DB_*` |
| `cd web && npm test` | 0（Vitest 报 1 个 EPERM 环境错误） | `11 files / 56 tests passed`；`Unhandled Error: EPERM ... Temp\...resolveConfig.RxKrDli4.js`，为 IDE safe-delete 环境问题，非断言失败 |
| `cd web && npm run build` | 0 | `tsc --noEmit && vite build`，`✓ built in 1.13s`（含修复 TS2493） |
| `cd web && npm run e2e` | 0 | 30 项检查全 `[PASS]`，`failures=0` |
| `python tests/acceptance_matrix.py` | 0 | `PASS:16 FAIL:0 SKIPPED:4 BLOCKED:2` |

说明：`npm run e2e` 与后端二进制依赖 Qt6 动态库，需 `PATH="/c/Qt/6.10.1/mingw_64/bin:$PATH"`（否则报 `Qt6Network.dll: cannot open shared object file`）。

## 7. 仍为 SKIPPED/BLOCKED 的项及恢复条件

| 项 | 状态 | 原因 | 恢复条件 |
| --- | --- | --- | --- |
| 桌面 GUI 按钮点击/图层着色截图回归 | SKIPPED | 无显示环境与截图比对工具 | 配置截图比对（如 Qt 离屏 + 图像 diff），跑 `desktop_collab_e2e` 补充图像级断言 |
| 桌面网络错误文案本地化 | SKIPPED | 底层 `NetworkError` 已验证，面板层文案未接入双语词典 | 在桌面 `CollabPanel` 接入 zh/en 词典并补断言 |
| 三端（Qt/WebGL/Android GLES）像素对照 | SKIPPED | 无 Android 设备/模拟器与截图比对 | `adb devices` 有设备后截图比对三端像素，差异在阈值内 |
| Android 真机/模拟器安装启动登录 + Espresso | SKIPPED | `adb devices` 无设备 | 连接真机/模拟器，`adb install` + `gradle connectedDebugAndroidTest` |
| 全栈容器实跑 | BLOCKED | Docker Desktop daemon 未运行 | 启动 Docker Desktop，`docker compose build && docker compose up` |
| MySQL 真实迁移与持久化 | BLOCKED | 缺 `SKETCHCAD_DB_HOST/NAME/USER/PASSWORD` | 配置凭据并启动 MySQL，执行 001+002 迁移，跑 `mysql_integration_test.py` |

## 8. 测试矩阵补齐与复验（2026-12-06，M10/M11/M12 后）

> 增量记录：补齐弱网与桌面文案本地化覆盖，扩充统一验收矩阵至 26 点，刷新陈旧状态；
> 不改写上方历史快照（历史 SKIPPED/BLOCKED 保留其日期状态）。

### 8.1 本轮新增用例与断言依据

| 验收点 | 缺口来源 | 补齐方式 | 断言依据 |
| --- | --- | --- | --- |
| W1 弱网恢复 | 指令 2「弱网重试」原无覆盖 | `dual-client.e2e.mjs` 用 `page.route()` 对 `getSession` 注入一次 HTTP 500 | 1200ms 轮询恢复后 `revision` 不回退；不伪造应用层重试 |
| D6 桌面错误文案本地化 | `desktop_collab_report.md:230-232` 指出面板层未接双语 | `CollabTypes.h::statusTextZh()` 中文源串 + `CollabPanel::report()` 经 `I18n::t()` 出口 | `backend_contract_test.cpp` 三条断言：网络/冲突中文文案存在、内部枚举码 `NetworkError` 稳定（API 契约不变） |
| D7 三端几何语义一致 | `final_integration_acceptance_report.md:197` 像素缺失 | 以可测的几何语义等价替代：离线等价脚本 + 三端正式版本元素清单逐字一致断言 | `verify_offline_equivalence.py` 退出码 0 + E2E 三端 `lines=3`/revision 11/11/11 |
| D8 三端像素对照 | 同上 | **仍 SKIPPED**（无 Android 设备与截图比对工具） | 恢复条件：连接设备 + 图像 diff 工具后按阈值比对 |

### 8.2 统一验收报告生成器

- `tests/acceptance_matrix.py` 已存在并扩展：现含 26 个验收点（21 PASS / 5 SKIPPED / 0 FAIL / 0 BLOCKED），
  每点含「文件路径、命令、测试名」证据字段；退出码 0 = 无 FAIL，`python tests/acceptance_matrix.py` 复验 PASS。
- 判定规则不变：只有实际执行过的命令/断言才标 PASS；未执行项一律 SKIPPED/BLOCKED（D8 保持 SKIPPED）。
- 陈旧状态刷新：矩阵 M1 证据的 `commands=223` 更正为 `commands=224`（当前基线实数）

### 8.3 本轮全量验证命令与结果

| 命令 | 退出码 | 关键输出 |
| --- | --- | --- |
| `cmake --build build-backend && ctest --test-dir build-backend --output-on-failure` | 0 | `1/1 Test #1: backend_contract Passed` |
| `cmake --build build`（桌面，CollabPanel 改动） | 0 | `Linking CXX executable SketchCAD.exe` |
| `cd web && npm test -- --no-file-parallelism` | 0 | `18 文件 / 159 项全 PASS`（默认并行受 IDE shim 偶发 EPERM，串行规避） |
| `cd web && npm run build` | 0 | `109.22 kB` |
| `cd web && npm run e2e` | 0 | `[PASS] weak-network HTTP 500 recovered by poll without losing official revision`；`failures=0` |
| `python tests/baseline/baseline_snapshot.py verify` | 0 | `commands=224 stdpart_categories=193 abi_status=PASS` |
| `python tests/collab/verify_offline_equivalence.py` | 0 | `offline equivalence verified: P9-06 collab-off behavior matches P9-01`（D7 证据） |
| `python tests/acceptance_matrix.py` | 0 | 26 点：PASS 21 / FAIL 0 / SKIPPED 5 / BLOCKED 0 |

### 8.4 仍为 SKIPPED/BLOCKED 的项（当前真实状态）

| 项 | 状态 | 原因 | 恢复条件 |
| --- | --- | --- | --- |
| D1 桌面 GUI 截图回归 | SKIPPED | 无显示环境/截图比对工具 | 配置 Qt 离屏截图 + 图像 diff 后跑按钮点击/图层着色断言 |
| D5 Android 真机 + Espresso | SKIPPED | `adb devices` 无设备 | 连接设备后 `adb install` + `gradle connectedDebugAndroidTest` |
| D8 三端像素对照 | SKIPPED | 无 Android 设备与截图工具 | 同上 + 三端截图按阈值比对 |
| MySQL 集成测试（本环境） | BLOCKED | 当前会话无 `SKETCHCAD_DB_*` 环境变量 | 设置 `SKETCHCAD_DB_HOST/PORT/NAME/USER/PASSWORD` + `pymysql` 后重跑 |
| 全栈容器实跑 | PASS（M12 第 8 节已解锁） | — | — |

> 说明：矩阵 D4「存储/MySQL」的 PASS 基于 2026-12-05 临时库与进程级实机验证（见 M11 第 9 节）；
> **本会话**因缺少环境变量重跑 `mysql_integration_test.py` 得到退出码 2 = BLOCKED，二者不矛盾——
> 历史已执行证据与当前环境状态分别记录，均未把未执行项写为 PASS。

## 9. D2 双语词典补齐（2026-12-07）

> 承接第 8 节 D6：D6 已接通「中文源串 + `I18n::t` 出口」机制层，但词典层缺失——`statusTextZh` 的
> 中文串在 I18nDict 中无精确词条，英文模式仅靠术语级 scrub 部分翻译（不确定、不完整）。
> 本节补齐词典层，使 D6 的「英文出口」成为确定性全译；旧 D2 验收点随之转 PASS。

### 9.1 缺口与实施

- 现状核查：九个 `statusTextZh` 串中，`成功`（Success）与 `参数无效`（Invalid parameter）已有精确词条；
  其余 7 串（功能尚未实现/无操作权限/版本冲突，请重新加载后再试/对象不存在/网络错误，请检查连接后重试/服务内部错误/未知错误）无词条。
- **生成器缺失（偏差披露）**：`I18nDict.cpp` 头部声明由 `tools/i18n/build_i18n.py --apply` 从
  `en_phrases.txt`/`en_glossary.txt` 生成，但 `tools/i18n/` 在磁盘上不存在（tools/ 仅存 Android 工具链与日志）。
  「重新生成」工作流不可行，改为**按生成格式手工追加**：在 `kExactData` 块末尾（`)I18N_DICT_END"` 前）追加 7 行
  `中文<TAB>English`。解析器按首个 TAB 切分 + QHash 插入（重复键后覆盖、无 TAB 行跳过），**顺序不影响查找正确性**；
  纯追加不触碰既有词条。若未来恢复生成器与数据文件，需将这 7 条回写 `en_phrases.txt`，以免被重新生成覆盖。
- 译文（7 条）：功能尚未实现→Feature not implemented；无操作权限→No permission for this operation；
  版本冲突，请重新加载后再试→Version conflict. Please reload and try again.；对象不存在→Object not found；
  网络错误，请检查连接后重试→Network error. Please check your connection and retry.；服务内部错误→Internal server error；未知错误→Unknown error。

### 9.2 断言（`backend_contract_test.cpp`，D6 三条断言之后）

四条新断言（`check(bool, const char*)` 字面量消息 + 全限定 `SketchCAD::I18n::`，offscreen 无头钩子 `setRuntimeLanguageForTest`）：

1. `dictionaryKeys()` 覆盖全部 9 个 statusTextZh 串（含 default 分支「未知错误」）；
2. `en` 模式下所有出口无 CJK 残留（U+4E00–U+9FFF 扫描）且不等于源串；
3. 网络错误英文精确匹配 `Network error. Please check your connection and retry.`；
4. `zh-CN` 模式下恒等返回（源语言零变化）。

### 9.3 验证命令与结果

| 命令 | 退出码 | 关键输出 |
| --- | --- | --- |
| `cmake --build build-backend && ctest --test-dir build-backend` | 0 | `1/1 backend_contract Passed`（2.93s，含新断言） |
| `backend_contract_test.exe` 直跑（证据提取） | 0 | 四条 `[PASS]`：bilingual full coverage / no Chinese residue / exact match / identity return |
| `cmake --build build`（桌面树，I18nDict 双侧生效） | 0 | I18nDict.obj 重编译（core+Automation）→ `Linking CXX executable SketchCAD.exe` |
| `baseline_snapshot.py verify`（首跑） | 1 | `[FAIL] file hash changed: src/core/I18nDict.cpp`（有意改动，预期内） |
| `baseline_snapshot.py capture && verify`（M12 先例：确认构建与行为不受影响后刷新） | 0 | `tracked_files=16 missing=0 commands=224 stdpart_categories=193 abi_status=PASS` |

### 9.4 仓库卫生发现（未处理，待用户决策）

- `.gitignore:16` 的 `/tests/` 规则使**整个 tests/ 目录不在版本控制**（`git ls-files tests/` 为空）——
  验收矩阵生成器、基线脚本、全部 collab/server 测试均为未跟踪工作文件；是否调整 .gitignore 或 `git add -f` 待决策。
- 本轮改动中 `src/core/I18nDict.cpp` 与 `backend/tests/backend_contract_test.cpp` 可正常提交；
  `tests/acceptance_matrix.py` 受 `/tests/` 规则影响对 git 不可见。
