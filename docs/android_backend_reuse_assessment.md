# Android 与 Web 后端共用可行性评估报告

> 评估日期：2026-11-29
> 输入依据：`P9-04` `backend/docs/openapi.yaml` 与后端实现、`P9-03` `sql/mysql/001_init_collab_schema.sql` 与协同语义、`P9-05` Web 行为基准、第 3.3/4.4/7.4/7.5 章。
> 评估范围：鉴权、API 兼容性、MySQL 图纸模型、协同服务、AI 编排、导出、审计、运维、移动端网络与权限模型。

## 1. 结论

**结论：共用（不拆分）。** Android 与 Web 复用同一套 `P9-04` 后端服务与 `/v1` API，不复制、不分叉后端代码。移动端仅增加**客户端适配层**（弱网重试、超时/登录失效处理、离线草稿、系统权限、OpenGL ES 渲染），不新增服务端语义。

理由：

- `/v1` API 自设计之初即为 Web 与 Android 共用（`backend/docs/openapi.yaml:6`），鉴权、命令、AI、标准件、文档保存/版本、协同会话/变更/确认/拒绝/移交/审计、导出均为统一端点。
- 正式图纸、待确认变更、主客户端权限、版本冲突与幂等规则由服务端统一裁决（第 4.4 章），三端只需消费同一 JSON 几何，不需要独立业务后端。
- 拆分后端会导致命令语义、标准件规则、主客户端确认规则出现两份实现，违反第 4.3 章“移动端不复制独立命令体系”“MySQL 正式图纸是唯一权威来源”的边界原则。

## 2. 评估矩阵

| 维度 | Web 现状 | Android 需求 | 共用判定 | 依据 / 兼容要求 |
| --- | --- | --- | --- | --- |
| 鉴权 | `POST /v1/auth/login` → Bearer token | 同一登录接口，移动端保存 token 到本地安全存储 | `共用` | OpenAPI `securitySchemes.bearerAuth`；移动端 401 统一触发重新登录，不改服务端 |
| API 兼容性 | REST/JSON `/v1`，`fetch` 调用 | HTTP 客户端调用同一 `/v1`，字段不变 | `共用` | `web/src/api.ts` 与 Android `ApiClient` 一一对应；新增字段必须向后兼容，禁止破坏 Web |
| MySQL 图纸模型 | 正式版本由服务端写库，待确认分离 | 不本地写库；仅缓存服务端返回的正式版本 | `共用` | P9-03 12 张表；`FormalVersion`/`PendingChange` 分离，移动端不得直连数据库 |
| 协同服务 | session/changes/confirm/reject/transfer/audit | 加入共享图纸、查看待确认图层、主客户端确认/拒绝/移交 | `共用` | `backend/docs/openapi.yaml:204-357`；`clientId` 必填，服务端校验 `clientId+userId` |
| AI 编排 | `/v1/ai/completions` + `/v1/commands/execute` | 自然语言 → 服务端识别 → 统一命令执行 | `共用` | 移动端只做意图展示与参数卡片，识别与执行规则留在服务端，不本地复制规则 |
| 标准件 | `/v1/stdpart/templates` 返回目录版本与分类数 | 展示参数卡片，提交 `stdpart ...` 命令 | `共用` | 目录以服务端为准；移动端仅缓存只读副本用于离线展示 |
| 导出 | `POST /v1/export` 由服务端写正式版本 | 下载到移动端，记录版本/导出人/时间 | `共用` | 导出源必须是服务端正式版本；待确认图层默认不导出 |
| 审计 | 服务端记录 confirm/reject/transfer/export | 只读或按权限查询 | `共用` | 审计字段统一，移动端不自行生成审计记录 |
| 运维 | 单进程后端 + MySQL，容器部署 | 同一后端多一个客户端类型 | `共用` | 无移动端专属服务；用 `/health` 做版本与命令数探测 |
| 移动端网络 | 局域网/公网稳定连接 | 弱网、超时、切换网络、请求重试 | `共用 + 适配` | 后端幂等键防重复提交；移动端设超时、退避重试、401 重登、离线草稿不自动提交 |
| 权限模型 | 浏览器无系统权限 | 语音录音、存储读写、网络状态 | `客户端专属` | 仅申请 `RECORD_AUDIO`、`INTERNET`、`ACCESS_NETWORK_STATE`；写文件用 App 私有目录；拒绝语音权限后文本路径仍可用 |

## 3. 接口差异与兼容边界

服务端 API **无移动端专属语义差异**。移动端与 Web 的差异全部位于客户端侧：

| 差异点 | Web 处理 | Android 处理 | 是否影响服务端契约 |
| --- | --- | --- | --- |
| 弱网重试 | 失败提示 | 指数退避重试 + 幂等键 | 否（幂等键已在契约中） |
| 登录失效 | 跳登录页 | 清除本地 token + 跳登录页 | 否（401 已定义） |
| 离线草稿 | 无 | 仅本地保存，联网后提示用户确认再提交 | 否（草稿不进服务端） |
| 图纸渲染 | WebGL 消费统一几何 JSON | OpenGL ES 消费同一几何 JSON | 否（同一 `schemaVersion=1`） |
| 文件导出 | 浏览器下载 | 写入 App 私有目录并登记导出审计 | 否（同一 `/v1/export`） |

必须保持一致的字段与规则（共享契约清单）：

1. 几何：`schemaVersion=1`、`engine`、`deterministic`、`elements[]` 的 `type`、尺寸、坐标。
2. 版本：`revision`、`contentHash`、`expectedRevision`；提交/确认冲突一律以服务端为准。
3. 协同：`sessionId`、`drawingId`、`changeId`、`clientId`、`userId`、`layerId`、`idempotencyKey`、`status`。
4. 主客户端：confirm/reject/transfer 必须携带 `clientId`，服务端校验 `clientId+userId`，非主客户端返回 `PermissionDenied(3)`。
5. 错误码：`Ok=0`、`NotImplemented=1`、`InvalidArgument=2`、`PermissionDenied=3`、`Conflict=4`、`NotFound=5`、`NetworkError=6`、`InternalError=7`。
6. 审计：confirm/reject/transfer/export 均需服务端留痕，含版本、操作人、客户端与时间。

## 4. 风险与缓解

| 风险 | 影响 | 缓解措施 |
| --- | --- | --- |
| 弱网重试造成重复待确认变更 | 同一修改出现两次 | 每次提交生成稳定 `idempotencyKey`，服务端事务去重 |
| 登录 token 过期 | 请求 401 | 客户端统一拦截 401，清 token 并提示重新登录 |
| 版本冲突 | 覆盖他人正式图纸 | 提交/确认带 `expectedRevision`，冲突返回 `Conflict(4)`，提示刷新后重试 |
| 离线草稿误覆盖正式图纸 | 数据分叉 | 草稿仅存本地私有目录，联网后需用户显式确认并提交，永不自动写入正式版本 |
| 语音权限被拒 | 语音输入不可用 | 捕获 `SecurityException`，仅禁用语音按钮，文本输入继续可用，不崩溃 |
| 服务端不可用 | 无法绘图/确认 | 显示错误并保留草稿，不提交任何正式变更 |
| 大图纸传输慢 | 预览卡顿 | 渲染只消费服务端返回的几何；后续增强分页/增量更新，MVP 不复制几何算法 |
| 标准件规则漂移 | 三端结果不一致 | 标准件意图识别与命令生成以服务端为准，移动端参数卡片只改参数不改规则 |

## 5. 共用服务边界

```text
Android App ─┐
Web Frontend ┼─> 同一 P9-04 Backend (/v1) ─> 同一 MySQL (P9-03 模型)
Desktop Collab ┘
```

- **共用**：鉴权、命令执行、AI 编排、标准件目录、文档保存/版本、协同会话/变更/确认/拒绝/移交/审计、导出。
- **移动端适配层**：`ApiClient`（超时/重试/401）、`OfflineDraftStore`（本地草稿）、`VoiceInput`（权限）、`CadGLSurfaceView`（OpenGL ES 渲染）。
- **禁止**：Android 端直接写 MySQL、直接覆盖正式图纸、本地复制命令解释器、复制 Web 后端代码。

## 6. 环境与验收说明

- 后端契约存在且完整（`backend/docs/openapi.yaml`），本项 `PASS`。
- Android SDK/JDK 17 环境：初始检测缺 JDK 17 与 Android SDK；已尝试系统级安装（winget/choco）受权限与锁文件阻塞，转为在工作区 `tools/` 本地下载。APK 实际构建结果见 `docs/android_mvp_report.md`，未构建成功前不得写 `PASS`。
- OpenGL ES 真机渲染不可用时使用渲染状态测试补充逻辑覆盖，真实像素渲染标记为 `SKIPPED` 并说明。

## 7. 交接给 P9-08

- 本结论：共用后端，Android 仅客户端适配；共享契约清单见第 3 章。
- 跨端一致性基准：Web E2E、桌面协同 E2E、桌面/Web 互操作测试（见 `docs/desktop_collab_report.md`）。
- 风险清单：第 4 章；待增强：分页增量、推送通知、图片识别、iOS/鸿蒙接口预留。
