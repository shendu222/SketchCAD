# iOS 与鸿蒙原生版本扩展边界评估

> 评估日期：2026-11-30
> 任务性质：**仅评估，不实现**。本次不新增 iOS / 鸿蒙原生工程代码，不改动既有 Qt / Web / Android 三端行为。
> 输入依据：第 3.3.4 / 4.4 / 7 章；`P9-04` `backend/docs/openapi.yaml`；`P9-03` MySQL 模型；`P9-07` `docs/android_backend_reuse_assessment.md`；`P9-08` `docs/p9_08_enhancement_report.md`、`docs/permission_matrix.md`。
> 输入完整性：OpenAPI 契约、数据模型、共用评估、跨端证据均存在，**无 `BLOCKED` 项**。

## 1. 总体结论

**结论：iOS 与鸿蒙均可按“共用后端 + 平台原生客户端”的既有边界扩展，不需要拆分后端，也不需要在当前阶段引入复杂跨平台框架。**

- 后端继续作为唯一权威：鉴权、命令、AI 编排、标准件、图纸版本、待确认变更、主客户端确认、审计、导出全部复用 `P9-04` `/v1` API（`P9-08` 已扩展到 v1.1.0）。
- 渲染层各平台原生实现（iOS Metal/MetalKit 或 OpenGL ES 兼容层、鸿蒙 ArkTS + Native Window/XComponent + OpenGL ES/Vulkan），但**必须消费统一几何 JSON（`schemaVersion=1`）**，不得复制核心几何算法或建立独立命令体系。
- 客户端专属必须重写：系统 UI、权限、推送、离线草稿本地存储、应用商店配置与签名、平台网络栈。
- 进入实现阶段的门槛：见第 5 章前置条件；未满足前不启动原生实现。

## 2. 扩展评估矩阵

评分口径：`复用` = 直接复用服务端或契约；`适配` = 复用契约、平台层重写；`重写` = 平台专属实现。

| 维度 | iOS 结论 | 鸿蒙结论 | 依据 / 边界 |
| --- | --- | --- | --- |
| API 复用 | `复用` | `复用` | 两端直接调用同一 `/v1`；新增平台不新增服务端语义。OpenAPI v1.1.0 已含权限矩阵、历史版本、审计过滤 |
| 鉴权 | `适配` | `适配` | 复用 `POST /v1/auth/login` + Bearer token；token 安全存储分别用 Keychain / 鸿蒙安全存储；401 统一清 token 跳登录 |
| 图纸与图层模型 | `复用` | `复用` | 统一 `schemaVersion=1` 几何、`elements[]`、图层归属、来源标识由服务端下发；客户端不复制模型算法 |
| 主客户端确认 | `复用` | `复用` | confirm/reject/transfer 必带 `clientId`，服务端校验 `clientId+userId`；客户端仅呈现与提交，不本地合并正式版本 |
| 渲染技术 | `重写`（平台原生） | `重写`（平台原生） | iOS 推荐 Metal（SceneKit/MetalKit 或原生 Metal 管线）；鸿蒙推荐 ArkUI + XComponent Native Window + OpenGL ES/Vulkan；均消费统一几何 |
| 离线草稿 | `重写`（平台存储） | `重写`（平台存储） | 复用 `DraftSubmissionPolicy` 语义（版本校验/冲突提示/重试/不自动写正式）；本地存储分别用 iOS 文件系统 / 鸿蒙首选项或分布式数据 |
| 导出 | `适配` | `适配` | 复用 `POST /v1/export`，只导服务端正式版本；本地保存位置与权限按平台重写，记录版本/导出人/时间由服务端审计 |
| 权限模型 | `适配` | `适配` | 复用服务端权限矩阵（readonly/editor/main_client/admin）与 `/role` 推导；界面 gating 在各自 UI 层镜像（参照 `web/src/permissions.ts`） |
| 应用商店合规 | `重写` | `重写` | iOS：App Store 审核、隐私清单、权限描述、ATS；鸿蒙：华为应用市场审核、隐私声明与权限申请；权限最小化，图片识别/语音需用途说明 |
| 测试与运维成本 | `适配`（新增成本） | `适配`（新增成本） | 复用契约测试与 e2e 思路；新增 Xcode/Simulator/TestFlight 与 DevEco/模拟器/应用市场签名两条 CI 链，运维成本显著增加 |

矩阵结论：除渲染、平台权限、商店合规、本地存储、CI 链外，其余能力均可复用服务端与契约，扩展风险集中在平台层而非业务语义层。

## 3. 渲染技术边界

### 3.1 iOS

- 推荐：原生 **Metal**（MetalKit `MTKView` + 简单线段 shader），仅消费服务端几何 JSON 的 `elements[]` 坐标，做缩放、平移、选择、待确认图层高亮。
- 备选与争议：
  - `OpenGL ES`（通过 `GLKView`）：Apple 已弃用，仅作为历史兼容备选，不建议新项目采用。
  - `SceneKit` / `SpriteKit`：开发快但图层语义映射复杂，仅适合只读预览阶段。
  - 选择依据：Metal 为 Apple 现行图形 API，生命周期稳定；本系统图元以线段/点为主，Metal 管线足够简单。
- 硬边界：**不得在 iOS 本地重新实现标准件参数化几何或命令解释**；服务端 `geometryJson` 是唯一几何来源。

### 3.2 鸿蒙

- 推荐：**ArkTS + ArkUI** 承载界面，**XComponent + Native Window** 接入 **OpenGL ES 3.0 或 Vulkan** 渲染统一几何（与 Android OpenGL ES 经验最接近，移植成本低）。
- 备选与争议：
  - `ArkUI Canvas 2D`：实现快，但大规模图元与协同图层高亮性能不足，仅适合 Phase 1 只读预览。
  - `ArkGraphics 3D` / Vulkan：性能好但接入复杂，建议 Phase 2 之后按需评估。
  - 选择依据：XComponent + OpenGL ES 与已验证的 Android `CadRenderer` 语义一致，可复用着色器思路与图层着色规则。
- 硬边界：同 iOS，渲染差异只允许像素级差异，**图元类型、尺寸、坐标、图层归属必须与桌面/Web/Android 一致**。

### 3.3 统一几何消费契约（不可变）

两端渲染器只解析如下服务端几何，不产生几何：

```
{ "schemaVersion": 1, "engine": "server", "deterministic": true,
  "elements": [ { "type", "specification", "x1","y1","x2","y2" | "points", "layerId" } ] }
```

待确认图层高亮来源标识（颜色/线型/文字）规则沿用 WebGL 与 Android 实现，保证跨端一致。

## 4. 模块清单

### 4.1 可复用模块（直接复用服务端或契约）

| 模块 | 复用方式 |
| --- | --- |
| `/v1` 全量 API（鉴权/命令/AI/标准件/文档/协同/审计/导出/权限矩阵/历史版本/差异） | HTTP 调用，字段与错误码不变 |
| 统一几何 JSON `schemaVersion=1` | 渲染器只解析 |
| 命令语义与 AI 编排 | 全部在服务端，客户端只提交自然语言或命令 |
| 标准件目录与模板版本 | `GET /v1/stdpart/templates`，客户端只读展示 |
| MySQL 图纸与协同模型 | 服务端持有，客户端不直连 |
| 主客户端确认规则与幂等键 | 服务端仲裁，客户端提交 `clientId` / `idempotencyKey` |
| 审计与历史只读 | 服务端记录；客户端只读查询与展示 |
| 权限矩阵 | 服务端 `/permissions/matrix` + `/sessions/{id}/role` |

### 4.2 必须重写模块（平台专属）

| 模块 | iOS | 鸿蒙 |
| --- | --- | --- |
| UI 与交互 | SwiftUI / UIKit | ArkUI |
| 渲染器 | Metal / MetalKit（线段管线） | XComponent + OpenGL ES / Vulkan |
| 网络栈 | `URLSession` | `@ohos.net.http` |
| token 安全存储 | Keychain | 鸿蒙安全存储 / 首选项加密 |
| 语音与图片输入 | `Speech` / `AVFoundation`、相机与照片权限 | 鸿蒙语音与媒体能力、权限申请 |
| 推送 | APNs | 华为 Push Kit |
| 离线草稿存储 | App 沙盒文件 / Core Data | 首选项 / 分布式数据服务 |
| 导出文件保存 | App 沙盒 + 文件App共享 | 鸿蒙文件管理 |
| 商店合规 | 隐私清单、权限用途、ATS | 隐私声明、权限最小化、签名 |
| 测试与 CI | Xcode / Simulator / TestFlight | DevEco / 模拟器 / 应用市场 |

### 4.3 不可变契约清单

1. 几何：`schemaVersion=1`、`engine`、`deterministic`、`elements[]` 的 `type`、尺寸、坐标、`layerId`。
2. 版本：`revision`、`contentHash`、`expectedRevision`；历史版本只读不可覆盖。
3. 协同：`sessionId`、`drawingId`、`changeId`、`clientId`、`userId`、`layerId`、`idempotencyKey`、`status`。
4. 主客户端：confirm/reject/transfer 必带 `clientId`，服务端校验 `clientId+userId`；非主客户端修改不进正式图纸。
5. 错误码：`0=Ok, 2=InvalidArgument, 3=PermissionDenied, 4=Conflict, 5=NotFound, 6=NetworkError, 7=InternalError`（顶层 `code`，与三端解析一致）。
6. 审计：提交/确认/拒绝/移交/导出/版本生成均留痕，含时间戳、操作人、客户端；只追加不修改。
7. 权限角色：`readonly / editor / main_client / admin`。
8. 导出：只来自服务端正式版本，默认不含待确认图层。
9. 令牌：Bearer token，401 统一登录失效处理。
10. 离线草稿：本地保存、版本校验、冲突提示、显式重试，绝不自动写正式图纸。

## 5. 分阶段路线图与前置条件

### 5.1 前置条件（进入任何实现阶段前必须满足）

- `P9-04` OpenAPI v1.1.0 与 `P9-08` 增强契约冻结，字段与错误码不再破坏性变更。
- MySQL 真实迁移（001 + 002）在目标环境执行成功：`P9-08` 当前因缺少数据库凭据为 `BLOCKED`，执行前必须解除。
- 既有三端基线全部 PASS 且无回归（桌面基线、Web E2E、Android E2E、后端契约）。
- iOS / 鸿蒙构建环境、签名证书、测试设备与商店账号就绪。
- 平台隐私清单与权限用途说明通过法务/合规评审。

### 5.2 阶段划分

| 阶段 | 范围 | 交付判据 | 备注 |
| --- | --- | --- | --- |
| Phase 0 环境就绪 | 构建签名、CI、设备、契约冻结 | 能编译空壳 App 并登录 | 前置条件全部满足 |
| Phase 1 只读客户端 | 鉴权、图纸预览、待确认图层查看、历史版本与审计只读 | 与 Web/桌面渲染语义一致（图元/尺寸/坐标/图层） | 不开放写操作 |
| Phase 2 协同闭环 | 提交待确认、冲突提示、主客户端确认/拒绝/移交、幂等重试 | 非主客户端修改不进正式图纸；revision 同步 | 需真实 MySQL |
| Phase 3 输入与导出 | 文本/语音/图片识别入口、参数确认、导出、离线草稿 | 标准件意图生成统一命令；草稿不自动覆盖 | 图片识别真实 provider 可后置 |
| Phase 4 合规发布 | 隐私清单、商店审核、灰度/TestFlight | 通过商店审核并可执行最终验收 | 纳入 P9-10 之外的新验收 |

### 5.3 何时进入实现阶段

满足第 5.1 条全部前置条件，且 `P9-10` 最终验收无 `FAIL` 后，方可从 Phase 0 启动 iOS / 鸿蒙原生实现。当前处于评估阶段，**不满足启动条件**。

## 6. 本次对现有程序的影响检查

本提示词只新增本文档，未修改任何源码、构建配置或测试。为验证程序行为未变化，复跑以下关键项（结果见第 8 章）：

- 后端 CTest（`build-backend`）
- 关闭协同单机基线回归（`run_offline_regression.ps1`）
- Web 构建与单元测试
- Android 单元测试

其中后端 CTest 复跑为 `FAIL`。经定位，该失败是 **P9-08 遗留回归**（P9-08 为兼容三端错误码把 `forbidden()` 的顶层 `code` 从 `403` 改为 `3`，但 `backend/tests/backend_contract_test.cpp:67` 仍断言 `403`），**不是本提示词引入**（本次未改任何代码）。按异常处理口径“出现必须修改现有代码的结论：本次不执行，记录为后续实现前置条件”，本次不修该断言，记录为 P9-10 前置修复项。

## 7. 状态表

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 评估矩阵覆盖全部指定维度，分别给出 iOS/鸿蒙结论 | `PASS` | 第 2 章，10 维度逐项结论 |
| 明确 iOS/鸿蒙推荐渲染技术边界 | `PASS` | 第 3 章，Metal / XComponent+OpenGL ES 及备选争议 |
| 强调统一几何、禁止复制核心算法/独立命令体系 | `PASS` | 第 3.3 节与第 4.1 / 4.3 节 |
| 可复用 / 必须重写 / 不可变契约清单 | `PASS` | 第 4 章三张清单 |
| 分阶段路线图与前置条件、进入实现时机 | `PASS` | 第 5 章 |
| 未新增 iOS / 鸿蒙实现代码 | `PASS` | 本次仅新增 `docs/ios_harmony_extension_assessment.md` |
| 现有构建与测试结果未变化 | `FAIL`（P9-08 遗留回归，非本次引入） | 后端 CTest `viewer cannot execute commands` 失败，原始输出见第 8 章 |
| 关键契约缺失 | `PASS`（无缺失） | OpenAPI v1.1.0、P9-03 模型、P9-07/08 报告均存在 |

本提示词自身未引入失败：唯一 `FAIL` 项经定位为 P9-08 遗留，已按异常处理记录为前置条件，本次不修改代码。

## 8. 现有程序未受影响验证记录

本次实际复跑（本提示词未修改任何源码）：

| 验证项 | 状态 | 原始输出摘要 |
| --- | --- | --- |
| 后端 CTest（`ctest --test-dir build-backend --output-on-failure`） | `FAIL` | 见下方原始输出 |
| 关闭协同基线（`run_offline_regression.ps1`） | `PASS` | `command_count: 223`、`stdpart_category_count: 193`、`ABI self_check c0c9856635bf`、`offscreen smoke stayed alive 5s`、`P9-06 collab-off regression completed` |
| Web 构建（`npm run build`） | `PASS` | `web_build_exit=0` |
| Web 单测（`npm test`） | `PASS` | `Test Files 6 passed (6)`、`Tests 23 passed (23)` |
| Android 单测（`gradle testDebugUnitTest`） | `PASS` | `android_test_exit=0`、`BUILD SUCCESSFUL in 37s` |

后端 CTest 失败原始输出（本次复跑）：

```text
    Start 1: backend_contract
1/1 Test #1: backend_contract .................***Failed    2.55 sec
[PASS] backend services initialized
...
[FAIL] viewer cannot execute commands
[PASS] stdpart catalog reports 193 categories
...
[FAIL] backend contract failures=1

0% tests passed, 1 tests failed out of 1
The following tests FAILED:
	  1 - backend_contract (Failed)
```

根因定位：`backend/tests/backend_contract_test.cpp:67` 断言 `numericCode(...) == 403`，而 P9-08 为维持三端错误码契约将 `forbidden()` 顶层 `code` 改为 `3`（见 `docs/p9_08_enhancement_report.md` 修复记录 2）。P9-08 当时复跑跨端 E2E 与增强契约均为 `PASS`，但该 C++ 断言未同步更新。

处理：P9-09 按异常处理仅记录未修。**P9-10 已修复**：将 `backend/tests/backend_contract_test.cpp:67` 断言期望值由 `403` 改为业务码 `3`（与 `forbidden()` 顶层 `code=3` 契约一致），重建后端后复跑 CTest：`1/1 Test #1: backend_contract ... Passed`、`100% tests passed, 0 tests failed out of 1`。修复细节见 `docs/final_integration_acceptance_report.md`。

## 9. 衔接 P9-10

- 本评估作为 `P9-10` 的最终风险与后续路线输入：iOS / 鸿蒙为 Phase 0—4 后续工作，不纳入 `P9-10` 验收范围。
- 已知限制与风险：`P9-08` MySQL 真实迁移 `BLOCKED`（缺 DB 凭据）；真实图片识别与真机验证 `SKIPPED`；这些是进入 iOS/鸿蒙 Phase 0 的前置阻塞项。
- **P9-10 已修复**：后端 CTest `viewer cannot execute commands` 的 P9-08 遗留断言已更新，复跑 `PASS`（见第 8 章与最终验收报告）。
- 不得因本评估改变 `P9-10` 最终验收结果。
