# P9-02 协同适配层契约

> 执行日期：2026-11-28  
> 目标：在不改变现状版单机行为的前提下，定义后续 Web 版、Android 版和桌面协同端共用的适配层接口、数据字段、调用顺序与异常处理语义。

## 1. 设计原则

- 接口独立于 Qt、网络和数据库；仅使用标准 C++17 类型。
- 所有协同业务方法当前返回 `CollabStatus::NotImplemented`，骨架不实现真实合并逻辑。
- 运行时开关默认关闭：`config/collab_adapter.json` 中 `enabled=false`。
- 适配层源码（`src/collab/`，含纯 C++17 的 `ICollabAdapter.h` 与 `CollabTypes.h`）作为 `sketchcad_core` 静态库的一部分编译；桌面主程序与后端（`sketchcad_backend_core`）均链接该静态库。开关关闭时单机模式不加载、不调用适配实现；契约测试仍通过独立 CMake 工程验证纯接口。
- 服务端正式图纸、主客户端确认和待确认图层语义与第 4.4 章一致。

## 2. 状态语义

| 状态 | 含义 |
| --- | --- |
| `Ok` | 本地契约调用成功 |
| `NotImplemented` | 骨架占位，尚未接入真实协同服务 |
| `InvalidArgument` | 会话、用户、变更或导出请求字段不完整 |
| `PermissionDenied` | 非主客户端尝试确认、拒绝或移交 |
| `Conflict` | 版本冲突或重复提交 |
| `NetworkError` | 真实服务接入后的网络失败；骨架阶段不产生 |
| `InternalError` | 其他内部错误 |

## 3. 数据结构

### 3.1 用户与会话

- `UserIdentity`：`userId`、`displayName`、`clientId`。
- `CollabSessionInfo`：`sessionId`、`drawingId`、`version`、`role`、`mainClient`。
- `MainClientInfo`：`clientId`、`userId`、`grantedAt`。

### 3.2 图纸与待确认变更

- `DrawingVersion`：`drawingId`、`revision`、`contentHash`。
- `PendingChange`：`changeId`、`authorUserId`、`authorClientId`、`layerId`、`payload`、`createdAt`、`idempotencyKey`。
- `PendingLayer`：`layerId`、`ownerUserId`、`ownerClientId`、`displayName`、`color`、`lineStyle`、`changeIds`。

### 3.3 审计与导出

- `AuditRecord`：`auditId`、`sessionId`、`action`、`actorUserId`、`actorClientId`、`targetId`、`timestamp`、`detail`。
- `ExportRequest`：`drawingId`、`revision`、`format`、`destination`、`requestedBy`。
- `AuditAction` 覆盖 `Join`、`SubmitPending`、`Confirm`、`Reject`、`TransferMainClient`、`Export`、`VersionCreated`。

上述字段可完整表达用户、版本、待确认图层、主客户端和审计信息，满足第 9 章 `P9-02` 验收点 2。

## 4. 接口方法

`ICollabAdapter` 提供以下方法：

1. `bool isEnabled() const`
2. `CollabResult joinSession(session, user)`
3. `CollabResult fetchFormalDrawing(sessionId, outVersion)`
4. `CollabResult submitPendingChange(sessionId, change, outChangeId)`
5. `CollabResult listPendingLayers(sessionId, outLayers)`
6. `CollabResult confirmChange(sessionId, changeId, reviewer)`
7. `CollabResult rejectChange(sessionId, changeId, reviewer)`
8. `CollabResult transferMainClient(sessionId, newMainClient)`
9. `CollabResult queryAudit(sessionId, outRecords)`
10. `CollabResult requestExport(sessionId, request)`

所有方法只通过 `CollabResult` 返回状态与消息，不抛出异常、不访问网络、不访问数据库。

## 5. 契约调用顺序

契约测试使用本地假实现按以下顺序调用并断言：

1. `joinSession`
2. `fetchFormalDrawing`
3. `submitPendingChange`
4. `listPendingLayers`
5. `confirmChange`
6. `rejectChange`
7. `transferMainClient`
8. `queryAudit`
9. `requestExport`

顺序含义：先建立会话并拉取正式版本，再提交待确认变更并展示图层；主客户端确认/拒绝/移交后，查询审计并触发正式版本导出。该顺序只定义接口调用契约，不代表已实现服务端合并流程。

## 6. 运行时开关

- 配置文件：`config/collab_adapter.json`。
- 默认值：`enabled=false`、`mode=disabled`。
- 覆盖方式：设置环境变量 `SKETCHCAD_COLLAB_CONFIG` 指向其他 JSON 文件，或构造 `CollabFeatureSwitch` 时传入显式路径。
- 关闭要求：主程序不加载适配层；单机构建、命令、AI、标准件和多语言行为与 P9-01 一致。

## 7. 契约测试与结果

独立测试工程：

- 源目录：`tests/collab/CMakeLists.txt`
- 测试代码：`tests/collab/adapter_contract_test.cpp`
- 构建目录：`build/collab_contract`
- 测试名称：`collab_adapter_contract`

执行命令：

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/tests/collab" -B "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/collab_contract" -G Ninja -DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe -DCMAKE_C_COMPILER=C:/Qt/Tools/mingw1310_64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
& "C:\Qt\Tools\Ninja\ninja.exe" -C "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/collab_contract"
& "C:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/collab_contract" --output-on-failure
```

结果：

- `ctest`：`100% tests passed, 0 tests failed out of 1`。
- 逐项断言：20 项全部 `[PASS]`。
- 未使用真实网络或数据库依赖。
- 首次配置因未设置 MinGW PATH 失败；补齐 PATH 后成功，属于环境调用方式问题，不是接口缺陷。

## 8. 异常处理约定

- 接口与既有模型冲突：本次只新增 `src/collab/` 类型，不修改核心模型；无冲突。
- 功能开关隔离依赖：适配层仅作为 `sketchcad_core` 静态库编译，开关关闭时主程序不加载、不调用适配实现，隔离成立。
- 基线回归出现差异：本次未出现差异；若出现应回退本次相关改动，恢复 P9-01 行为后再继续。

## 9. 状态表

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 能力边界表覆盖指定八类能力 | `PASS` | `docs/capability_boundary.md` |
| 接口字段覆盖用户、版本、图层、主客户端、审计 | `PASS` | `src/collab/CollabTypes.h` 与契约测试字段断言 |
| 关闭适配层时单机构建与回归一致 | `PASS` | 主工程 `ninja: no work to do`；P9-01 快照 verify 与离屏冒烟通过 |
| 核心业务模块未变化 | `PASS` | Git 状态无已跟踪业务文件变更 |
| 提示词入口映射完整 | `PASS` | `docs/prompt_entry_map.md` |
| 契约测试通过且无网络/数据库依赖 | `PASS` | `ctest` 与逐项断言输出 |

无 `FAIL` 项。
