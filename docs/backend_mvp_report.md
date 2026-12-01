# P9-04 后端 MVP 报告

> 执行日期：2026-11-28  
> 输入：P9-03 MySQL 模型、协同确认服务、导出服务；P9-02 能力边界与适配层契约；命令注册表、标准件模板、AI 规则。  
> 结论：后端 MVP 已可构建、可启动、可测试；Web 与 Android 可共用同一 `/v1` API。真实核心引擎几何等价与真实 AI provider 调用未接入，按环境限制标记 `SKIPPED`。

## 1. 验收状态

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 后端构建和单元测试通过，退出码为 0 | `PASS` | CMake/Ninja 构建成功；`ctest` 1/1 通过；`backend_contract_test` 32 项断言全通过 |
| API 契约测试通过，错误码和鉴权可验证 | `PASS` | `http_contract_test.py` 15 项断言全通过，含 401/403/404 与业务错误码 |
| 绘图和 AI 指令均经统一命令体系执行 | `PASS` | 命令网关基于 223 条命令目录校验；AI 三形态统一转命令后执行 |
| 标准件模板带版本 | `PASS` | 服务端目录版本由文件哈希生成；193 个分类；API 输出版本一致 |
| Web 后端生成结果与现状版保持几何等价 | `SKIPPED` | 当前使用确定性 `StubCoreEngineAdapter` 验证契约；真实核心引擎适配器尚未接入，不能声称几何等价 |
| 危险命令未经确认不得执行 | `PASS` | `delete all` 未确认返回 `CONFIRMATION_REQUIRED`，确认后执行；viewer 角色被 403 拒绝 |
| 图纸保存、导出和协同确认复用 P9-03 能力 | `PASS` | 后端链接 P9-03 `CollabServerService` / `InMemoryCollabRepository`，未另起数据库语义 |
| OpenAPI 文档可供 Web/Android 使用 | `PASS` | `backend/docs/openapi.yaml` 与 `backend/docs/android_reuse_boundary.md` 已生成 |
| 源码中无硬编码数据库凭据 | `PASS` | 配置模板仅含环境变量占位符；后端服务不保存 DB 密码常量 |

无 `FAIL`。`SKIPPED` 项不影响 MVP 契约验证，但真实几何等价必须在 P9-05/P9-07 接入核心引擎后补测。

## 2. 后端实现内容

| 模块 | 文件 | 职责 |
| --- | --- | --- |
| 核心引擎隔离适配器 | `backend/src/CoreEngineAdapter.h/.cpp` | 定义 `ICoreEngineAdapter`；当前提供确定性 stub，不在 API 层复制几何算法 |
| 命令网关 | `backend/src/CommandGateway.h/.cpp` | 加载命令注册表、校验合法性、危险命令确认 |
| 标准件模板服务 | `backend/src/StdPartTemplateService.h/.cpp` | 加载标准件目录、生成版本标识、暴露分类摘要 |
| AI 编排 | `backend/src/AiOrchestrationService.h/.cpp` | 可替换 provider；归一化为工具调用/结构化 JSON/裸命令三类入口 |
| 鉴权 | `backend/src/AuthService.h/.cpp` | 登录、Bearer token、admin/editor/viewer 角色校验 |
| 聚合服务 | `backend/src/BackendServices.h/.cpp` | 组合上述服务与 P9-03 协同服务，对外提供 JSON 结果 |
| HTTP 服务 | `backend/src/HttpServer.h/.cpp` | Qt Network HTTP 路由与 JSON 响应 |
| 服务入口 | `backend/src/main.cpp` | 可运行进程入口，支持 env 配置 host/port |

## 3. API 端点

API 版本：`v1`。完整契约见 `backend/docs/openapi.yaml`。

- `GET /health`
- `POST /v1/auth/login`
- `GET /v1/commands`
- `POST /v1/commands/execute`
- `POST /v1/ai/completions`
- `GET /v1/stdpart/templates`
- `POST /v1/documents/save`
- `GET /v1/documents/{drawingId}/versions?revision=`
- `POST /v1/sessions`
- `POST /v1/sessions/{sessionId}/changes`
- `POST /v1/sessions/{sessionId}/changes/{changeId}/confirm`
- `POST /v1/sessions/{sessionId}/changes/{changeId}/reject`
- `GET /v1/sessions/{sessionId}/audit`
- `POST /v1/export`

## 4. 测试结果

### 4.1 构建与单元测试

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/backend" -B "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend" -G Ninja -DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
& "C:\Qt\Tools\Ninja\ninja.exe" -C "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend"
& "C:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend" --output-on-failure
```

结果：`100% tests passed, 0 tests failed out of 1`。

`backend_contract_test` 覆盖：初始化、健康检查、223 条命令列表、未鉴权 401、未知命令、注册命令执行、危险命令确认、viewer 403、193 类标准件、AI 三形态、会话创建、待确认提交、主客户端确认、正式版本生成、审计查询和导出哈希。

构建过程中曾出现 Qt6 API 差异和 QString/std::string 转换错误，已修复后重新构建通过；最终构建无错误。

### 4.2 HTTP API 契约测试

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/backend/tests/http_contract_test.py"
```

结果：15 项全部 `[PASS]`，退出码 0。覆盖鉴权、命令、AI、标准件、协同会话、待确认变更、确认、正式版本、审计和导出。

## 5. 修改文件清单与状态

| 文件 | 类型 | 状态 |
| --- | --- | --- |
| `backend/CMakeLists.txt` | 新增独立构建工程 | `PASS` |
| `backend/README.md` | 新增依赖与运行说明 | `PASS` |
| `backend/config/backend.example.json` | 新增配置模板 | `PASS` |
| `backend/config/test_users.json` | 新增测试用户配置 | `PASS` |
| `backend/src/*.h/.cpp` | 新增后端源码 | `PASS` |
| `backend/tests/backend_contract_test.cpp` | 新增服务契约测试 | `PASS` |
| `backend/tests/http_contract_test.py` | 新增 HTTP API 契约测试 | `PASS` |
| `backend/docs/openapi.yaml` | 新增 OpenAPI 文档 | `PASS` |
| `backend/docs/android_reuse_boundary.md` | 新增 Android 复用边界 | `PASS` |
| `docs/backend_mvp_report.md` | 新增本报告 | `PASS` |
| `src/server/ICollabRepository.h` | 增加会话存取接口 | `PASS` |
| `src/server/InMemoryCollabRepository.h/.cpp` | 增加会话内存存储 | `PASS` |

未修改主工程 `CMakeLists.txt` 和既有桌面业务源码；未提交、未推送、未执行不可逆删除。

## 6. 异常与边界说明

- 核心引擎接口不稳定：已用 `ICoreEngineAdapter` 隔离；生产接入不得在 API 层重写几何算法。
- AI provider 不可用：mock provider 可完成本地测试；真实 provider 调用标记 `SKIPPED`，未伪造模型响应。
- API 与 Android 复用冲突：未出现；版本前缀、错误码和几何结构已按共用目标设计。
- 权限测试失败：未出现；未通过关闭权限校验换取通过。
- MySQL 真实持久化仍受 P9-03 凭据限制；后端 MVP 复用 P9-03 服务语义，不另起一套数据库模型。

## 7. 交接给 P9-05

- OpenAPI：`backend/docs/openapi.yaml`
- API 地址配置：`backend/config/backend.example.json`
- Android 复用边界：`backend/docs/android_reuse_boundary.md`
- 后端测试结果：本报告第 4 章
- Web 前端约束：不得直连数据库；所有保存、命令、AI、协同和导出必须调用上述 API。
