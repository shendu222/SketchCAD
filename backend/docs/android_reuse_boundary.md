# P9-04 Android 可复用接口边界说明

> 结论：当前后端 MVP 可供 Android 与 Web 前端共用同一套 API、错误码、鉴权和数据语义。Android 端只负责输入、渲染和交互，不复制核心几何算法、命令体系或数据库语义。

## 1. 共用范围

| 能力 | 共用方式 | Android 端职责 |
| --- | --- | --- |
| 登录鉴权 | `POST /v1/auth/login` 返回 Bearer token | 保存 token，后续请求统一携带 `Authorization` |
| 命令目录 | `GET /v1/commands` | 只做展示和自动补全，不自行维护命令合法性 |
| 命令执行 | `POST /v1/commands/execute` | 把标准件/绘图请求转换为命令调用后端 |
| AI 编排 | `POST /v1/ai/completions` | 文本/语音输入送入后端，展示返回的统一几何数据 |
| 标准件模板 | `GET /v1/stdpart/templates` | 展示模板版本；参数确认卡片从后端版本获取 |
| 正式图纸 | `POST /v1/documents/save`、`GET /v1/documents/{id}/versions` | 预览服务端正式版本，不直接访问数据库 |
| 协同会话 | `POST /v1/sessions` 及 `/v1/sessions/...` | 加入共享图纸、提交待确认图层、显示主客户端确认交互 |
| 导出 | `POST /v1/export` | 触发导出并记录版本和审计 |
| 审计 | `GET /v1/sessions/{id}/audit` | 按权限展示审计信息 |

## 2. 版本与兼容策略

- API 版本前缀固定为 `/v1`；新增字段必须向后兼容，不得改变既有字段含义。
- `Geometry.elements` 是端无关几何数据；WebGL 与 OpenGL ES 必须消费同一结构。
- 错误通过 HTTP 状态码与业务 `code` 双层表达；Android 不得通过字符串匹配错误消息判断业务结果。
- 标准件模板使用 `catalogVersion` / `templateVersion`；Android 端展示和缓存必须带版本号。

## 3. Android 端禁止事项

1. 不得内置独立命令注册表替代后端 `/v1/commands`。
2. 不得在客户端推导标准件几何参数或生成规则。
3. 不得直连 MySQL 或复制 `sql/mysql/001_init_collab_schema.sql` 的业务语义到本地数据库。
4. 不得将待确认图层写入正式图纸；确认必须由主客户端通过后端完成。
5. 不得绕过危险命令的 `confirmed` 参数与服务端权限校验。

## 4. 当前 MVP 边界

- 后端使用 P9-03 的 `CollabServerService` 与内存仓库实现契约级 MVP。
- 真实 MySQL 仓库待数据库凭据补齐后接入；接口和数据模型不变。
- 核心引擎当前通过 `StubCoreEngineAdapter` 提供确定性几何描述；生产环境应替换为调用现状版核心引擎的适配器，API 层不得重写几何算法。
- AI provider 当前为 `MockAiProvider`；真实 provider 可替换，但输出仍须归一化为统一命令。

## 5. Android P9-07 应复用的输入

- `backend/docs/openapi.yaml`
- `config/command_catalog.json`
- `data/stdpart/stdpart_catalog.json`
- `backend/config/backend.example.json`
- P9-03 数据模型与审计语义

以上契约可保证 Android 与 Web 使用同一服务端能力，避免三端行为分叉。
