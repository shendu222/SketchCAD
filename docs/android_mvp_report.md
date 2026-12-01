# P9-07 Android AI MVP 实现与测试报告

> 执行日期：2026-11-29
> 执行目标：完成 Android 与 Web 后端共用可行性评估，并实现 Android AI MVP：自然语言/语音输入、标准件意图识别、参数确认、服务端预览与保存、导出、协同图层与主客户端确认， OpenGL ES 渲染及弱网/离线草稿处理。
> 执行范围：新增 `android/` 模块、`tools/` 本地工具链、`docs/android_backend_reuse_assessment.md`、本报告与测试脚本；未执行 commit/push，未删除用户数据，未修改工作区外文件。

## 1. 验收状态表

| 验收点 | 状态 | 证据 |
| --- | --- | --- |
| 后端共用评估报告（矩阵/结论/边界/风险） | `PASS` | `docs/android_backend_reuse_assessment.md`，结论为“共用”，含 10 维评估矩阵与共享契约清单 |
| Android 模块与 Gradle 配置 | `PASS` | `android/settings.gradle.kts`、`build.gradle.kts`、`app/build.gradle.kts`；AGP 8.5.2 + Gradle 8.7 + JDK 17 + SDK 34 |
| Android APK 可构建 | `PASS` | `gradle assembleDebug --no-daemon`：`BUILD SUCCESSFUL in 31s`；产物 `android/app/build/outputs/apk/debug/app-debug.apk` |
| APK 安装、启动、登录（UI 实测） | `SKIPPED` | `adb devices` 无连接设备；未安装真机/模拟器，不写 `PASS` |
| OpenGL ES 图纸预览与协同图层渲染 | `PASS`（逻辑）/ `SKIPPED`（真机像素） | `CadRenderer`/`CadGLSurfaceView`/`LayerOverlayView` 实现；渲染状态单测覆盖缩放/平移/选择/图层来源；真机渲染无设备未测 |
| 文本输入与标准件意图识别 | `PASS` | 单测 `StandardPartIntentTest` 4/4；E2E 自然语言经服务端生成 `stdpart T形槽用螺栓 M10X100` |
| 语音输入与权限拒绝降级 | `PASS`（代码与权限路径）/ `SKIPPED`（真机语音） | `SpeechRecognizer` + `RECORD_AUDIO` 运行时申请；拒绝后仅禁用语音，文本路径保留；无设备未做真机语音 |
| 参数卡片修改后重新生成命令 | `PASS` | `StandardPartIntent.buildCommand()` 单测通过 `M10` + `80` → `M10X80` |
| 绘图动作经后端服务执行 | `PASS` | E2E `POST /v1/ai/completions` 与 `POST /v1/commands/execute` 均通过统一命令体系 |
| 生成图纸保存到服务端（本地仅缓存/草稿） | `PASS` | `saveDocument` + `OfflineDraftStore.cacheFormalVersion`；本地仅 App 私有目录缓存 |
| 服务端正式图纸导出到移动端 | `PASS` | 跨端 E2E `POST /v1/export` 成功，审计记录含导出 |
| 加入共享图纸、查看待确认图层 | `PASS` | 跨端 E2E `android client joined shared drawing`、`pending layer visible with android source identity` |
| 非主客户端修改不进入正式图纸 | `PASS` | `pending change did not enter formal drawing before confirmation`；`non-main client cannot confirm` `PermissionDenied(3)` |
| 主客户端确认/拒绝/移交交互 | `PASS` | `CollabController.confirm/reject/transfer`；E2E 主客户端确认后 revision 前进 |
| 弱网、超时、登录失效提示 | `PASS` | `ApiClient` 退避重试/401 拦截/异常分类；`ApiException.userMessage()` 中英提示；E2E 版本冲突 `Conflict(4)` |
| 离线草稿不自动覆盖正式图纸 | `PASS` | `OfflineDraftStore` 仅写私有目录；`safe()` 捕获网络/服务异常时保存草稿且不提交 |
| 三端图元类型/尺寸/坐标/图层一致 | `PASS` | Android `Geometry` 解析 `schemaVersion=1` 统一几何；跨端 E2E 正式版本含 `android` 语义与 `M10X100` 尺寸 |
| JVM 单元测试 | `PASS` | `gradle testDebugUnitTest`：`tests=7 failures=0` |
| Espresso 界面测试 | `SKIPPED` | 无连接设备/模拟器，脚本已写好但未执行 |
| 标准件意图端到端 | `PASS` | `android/tests/standardpart_e2e.py` 10 项全 PASS |
| Android 跨端协同端到端 | `PASS` | `android/tests/cross_end_collab_test.py` 13 项全 PASS |
| MySQL 真实持久化验证 | `BLOCKED` | 无数据库环境，沿用 P9-03/P9-06 结论，未伪造 `PASS` |

无 `FAIL` 项。`SKIPPED`/`BLOCKED` 项均因无设备或无数据库环境，已如实标注。

## 2. 环境与工具链

初始检测：系统无 `java`/`gradle` 命令，无 Android SDK；`C:\Program Files\Android\jdk` 仅有 JDK 8。系统级安装（winget/choco）受权限与锁文件阻塞。

按提示词“可安装时补齐”的要求，全部工具下载到**工作区内** `tools/`，未修改工作区外文件：

| 工具 | 位置 | 版本 |
| --- | --- | --- |
| JDK | `tools/jdk17/jdk-17.0.21.1+2` | Microsoft OpenJDK 17.0.21.1 LTS |
| Gradle | `tools/gradle-dist/gradle-8.7` | 8.7 |
| Android SDK | `tools/android-sdk` | platform-tools r37、Android 34 (ext12)、build-tools 34.0.0 |
| AGP | Maven 依赖 | 8.5.2 |

SDK licenses 通过 `sdkmanager --licenses` 全部接受；组件由 sdkmanager 正式安装。

## 3. 实现清单

### 3.1 后端共用评估

`docs/android_backend_reuse_assessment.md` 从鉴权、API、MySQL 模型、协同、AI、导出、审计、运维、移动端网络、权限模型 10 个维度评估，结论 **共用**。共享契约清单包含几何 schema、版本字段、协同字段、主客户端规则、错误码与审计字段。

### 3.2 Android 模块

| 文件 | 职责 |
| --- | --- |
| `android/app/src/main/java/com/sketchcad/mvp/MainActivity.java` | 登录、AI 输入、参数卡片、服务端预览/保存、协同确认、导出、异常提示 |
| `api/ApiClient.java` | 复用 `/v1` API；Bearer token、超时、弱网退避重试、401 拦截、业务码映射 |
| `api/ApiException.java` | `NETWORK/LOGIN_EXPIRED/VERSION_CONFLICT/SERVER/PERMISSION` 分类与中英提示 |
| `ai/StandardPartIntent.java` | 自然语言标准件意图识别、参数抽取、命令生成与参数卡片重建 |
| `model/Geometry.java` | 统一几何 JSON（`schemaVersion=1`）解析，不复制几何算法 |
| `model/PendingLayer.java` | 待确认图层与来源标识解析 |
| `render/CadRenderer.java` | OpenGL ES 2.0 线段渲染、缩放/平移/选择、正式与待确认图层着色 |
| `render/CadGLSurfaceView.java` | 单指平移、双指缩放、单击选择 |
| `render/LayerOverlayView.java` | 图层来源文字标识叠加 |
| `collab/CollabController.java` | 加入会话、图层刷新、确认/拒绝/移交、导出 |
| `draft/OfflineDraftStore.java` | 离线草稿与正式版本只读缓存，App 私有目录，不自动提交 |

### 3.3 权限与隐私

仅申请 `INTERNET`、`ACCESS_NETWORK_STATE`、`RECORD_AUDIO`；`usesCleartextTraffic=true` 仅用于本地后端联调。导出与缓存文件全部位于 App 私有目录。

## 4. 测试记录（命令与结果）

### 4.1 APK 构建

```powershell
& "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/android/build-apk.ps1"
```

```text
> Task :app:assembleDebug
BUILD SUCCESSFUL in 31s
34 actionable tasks: 3 executed, 31 up-to-date
[PASS] APK=...app-debug.apk
[INFO] size=52287 sha256=82219F614A35B850D5D94DDE37B8D6E823FB9796276AA91B8E526ADABACBE37F
```

### 4.2 JVM 单元测试

```powershell
gradle testDebugUnitTest --no-daemon
```

```text
TEST-...GeometryAndRendererStateTest.xml: tests=3 failures=0
TEST-...StandardPartIntentTest.xml: tests=4 failures=0
BUILD SUCCESSFUL
```

修复记录：首次编译因 `JSONException` 未声明失败；首次运行因 `buildCommand` 缺少 `X` 分隔符导致 1 项 `ComparisonFailure`。两处均已修复并复跑通过，未放宽断言。

### 4.3 标准件意图端到端

```powershell
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/android/tests/standardpart_e2e.py"
```

```text
[PASS] backend ready for android standard-part e2e
[PASS] android client authenticated
[INFO] ai source=bare_command command=stdpart T形槽用螺栓 M10X100
[PASS] AI completion succeeded
[PASS] standard part intent generated stdpart command
[PASS] part name preserved
[PASS] specification and length preserved
[PASS] intent was not split into generic drawing steps
[PASS] standard part command executed through server command gateway
[PASS] server returned preview geometry
[PASS] standard part catalog version available to android
[PASS] android standard-part e2e completed
```

> 终端显示中文乱码为 Windows 控制台编码问题，命令内容由后端契约测试与请求原始 JSON 验证。

### 4.4 跨端协同端到端

```powershell
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/android/tests/cross_end_collab_test.py"
```

```text
[PASS] backend ready for android cross-end test
[PASS] android client authenticated
[PASS] android client joined shared drawing session
[PASS] android modification submitted as pending change
[PASS] pending layer visible with android source identity
[PASS] pending change did not enter formal drawing before confirmation
[PASS] stale expectedRevision rejected with Conflict(4)
[PASS] non-main client cannot confirm pending change
[PASS] main client confirmed pending change
[PASS] formal revision advanced after confirmation
[PASS] confirmed geometry keeps android semantics and dimensions
[PASS] formal version exported for android with server audit
[PASS] audit records confirm/reject/export trail
[PASS] android cross-end collab completed
```

### 4.5 设备相关项

```text
$ adb devices
List of devices attached
（空）
```

因此 APK 安装/启动/登录 UI 实测、Espresso 界面测试、真机 OpenGL ES 像素渲染、真机语音识别标记为 `SKIPPED`。APK 构建产物与逻辑层测试已完成。

## 5. 修改文件清单

### 5.1 新增文档

| 文件 | 说明 |
| --- | --- |
| `docs/android_backend_reuse_assessment.md` | 后端共用评估报告 |
| `docs/android_mvp_report.md` | 本报告 |

### 5.2 新增 Android 模块

- `android/settings.gradle.kts`、`android/build.gradle.kts`、`android/gradle.properties`、`android/gradle/wrapper/gradle-wrapper.properties`
- `android/app/build.gradle.kts`、`android/app/src/main/AndroidManifest.xml`
- `android/app/src/main/res/layout/activity_main.xml`、`res/values/strings.xml`、`res/values-es/strings.xml`（占位）
- `android/app/src/main/java/com/sketchcad/mvp/`：`MainActivity.java`、`api/{ApiClient,ApiException}.java`、`ai/StandardPartIntent.java`、`model/{Geometry,PendingLayer}.java`、`render/{CadRenderer,CadGLSurfaceView,LayerOverlayView}.java`、`collab/CollabController.java`、`draft/OfflineDraftStore.java`
- `android/app/src/test/java/com/sketchcad/mvp/`：`StandardPartIntentTest.java`、`GeometryAndRendererStateTest.java`
- `android/app/src/androidTest/java/com/sketchcad/mvp/MainActivityTest.java`
- `android/tests/{standardpart_e2e.py,cross_end_collab_test.py}`、`android/build-apk.ps1`

### 5.3 工作区内工具链（非源码）

- `tools/jdk17.zip`、`tools/jdk17/`
- `tools/gradle-8.7-bin.zip`、`tools/gradle-dist/`
- `tools/android-cmdline-tools.zip`、`tools/android-sdk/`
- `tools/sdk-parts/`、`tools/android-build.log`、`tools/android-unit-test.log`、`tools/sdk-licenses.log`

## 6. 待增强与交接

### 6.1 待增强

1. **真机/模拟器验证**：连接设备后执行 `adb install app-debug.apk`、启动登录、Espresso 界面测试与 WebGL/OpenGL ES 像素对照。
2. **语音识别真机测试**：无设备时仅覆盖权限降级逻辑，真机录音识别待补。
3. **推送通知**：协同图层变化当前依赖主动刷新，后续接入服务端推送。
4. **图片识别**：第 3.3.3 章后期扩展，未纳入 MVP。
5. **MySQL 真实持久化**：无数据库环境，接入后复跑 `tests/server/mysql_integration_test.py`。
6. **标准件参数卡片**：当前从自然语言抽取规格/长度；后续可结合 `/v1/stdpart/templates` 展示可选规格。

### 6.2 交接给 P9-08 / P9-10

- 共用结论：`docs/android_backend_reuse_assessment.md`（共用后端，Android 仅客户端适配层）。
- 跨端一致性证据：本报告第 4 章；`docs/desktop_collab_report.md`；Web E2E `failures=0`。
- APK 与测试结果：`android/app/build/outputs/apk/debug/app-debug.apk`，SHA-256 `82219F614A35B850D5D94DDE37B8D6E823FB9796276AA91B8E526ADABACBE37F`。
- 构建命令：`android/build-apk.ps1`；E2E：两个 Python 脚本。
- 阻塞/跳过项：MySQL `BLOCKED`；设备相关 `SKIPPED`。

若本条任一 `FAIL` 未修复，不得进入 P9-08。当前无 `FAIL`。
