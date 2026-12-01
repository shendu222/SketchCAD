# SketchCAD 三端部署与使用说明

适用版本：P9-01—P9-10 交付版本（API v1.1.0，桌面 1.1.1）。更新日期：2026-11-30。

`<ROOT>` 指工程根目录，本机为 `d:/01-CAD/02-avticationCAD/sketch-cad-cpp`。

---

## 0. 三版本总览与选择建议

| 版本 | 产物 | 需要后端 | 主要用途 | 适合人群 |
| --- | --- | --- | --- | --- |
| 单机版（桌面现状版） | `dist/SketchCAD.exe` 或安装包 | 否（协同默认关闭） | 完整 CAD 绘图、命令、标准件、AI 助手 | 设计人员、离线办公 |
| Web 版 | `web/dist/` + `build-backend/sketchcad_backend.exe` | 是 | 浏览器协同、历史版本、权限与审计 | 团队协作、跨设备访问 |
| Android 版 | `android/app/build/outputs/apk/debug/app-debug.apk` | 是 | 移动端 AI 绘图、语音输入、协同与导出 | 现场/移动办公 |

最小上手路径：
1. 只想画图 → 直接运行单机版（第 1 章）。
2. 需要多人协同 → 先启动后端（2.1），再用 Web（2.2）或 Android（3.2）。
3. 健康自检 → 浏览器打开 `http://127.0.0.1:18080/health`，应返回 `{"status":"ok",...}`。

---

## 1. 单机版（桌面现状版）

### 1.1 环境与依赖
- Windows 10/11 x64。
- 运行已打包版本无需安装 Qt/编译器；`dist/` 已自带 Qt 运行库、平台插件与 MySQL 驱动。
- 从源码运行需 Qt 6.10.1 (MinGW 64)、MinGW 13.1.0、CMake、Ninja。

### 1.2 安装与启动
- 方式 A（推荐）：进入 `<ROOT>/dist/`，双击 `SketchCAD.exe`。该目录 `config/collab_adapter.json` 默认 `enabled:false`，即纯单机。
- 方式 B：运行 `<ROOT>/dist/SketchCAD-1.1.1-Setup.exe`（或 `.msi`）按向导安装，从开始菜单启动。
- 方式 C（开发）：双击 `<ROOT>/build/SketchCAD.exe`，从 `build/` 读取配置。

### 1.3 首次使用配置
1. 确认 `dist/config/collab_adapter.json` 为 `{"schemaVersion":1,"enabled":false,"mode":"disabled"}`。enabled=false 时不加载网络模块、不发请求，行为与 P9-01 冻结基线一致（命令 223 项、标准件 193 类）。
2. 菜单中可切换中/英文（默认中文）。
3. 开始绘图：命令行输入 `line 0,0 10,0`；或 AI 面板输入“绘制一个 T 形槽用螺栓 M10X100”。
4. 保存：写入本地文档；单机版不写服务端数据库。

### 1.4 从源码构建
```powershell
# Git Bash 一键脚本
cd <ROOT>
./build.sh          # 增量构建
./build.sh clean    # 完整重建
./build.sh dist     # 刷新 dist/ 独立运行目录
./build.sh package  # 生成安装包（MSI 需 WiX Toolset v5）

# PowerShell 直接构建
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
cmake --build "<ROOT>\build" -- -k 0
```

### 1.5 启用桌面协同（可选）
1. 先启动后端（2.1），确认 `/health` 返回 ok。
2. 复制模板并用环境变量注入凭据（不要把密码写进文件）：
```powershell
Copy-Item <ROOT>\config\collab_adapter.example.json <ROOT>\config\collab_adapter.json
$env:SKETCHCAD_COLLAB_CONFIG = "<ROOT>\config\collab_adapter.json"
$env:SKETCHCAD_COLLAB_API_BASE_URL = "http://127.0.0.1:18080"
$env:SKETCHCAD_COLLAB_USER = "editor"
$env:SKETCHCAD_COLLAB_PASSWORD = "test-editor"
$env:SKETCHCAD_COLLAB_CLIENT_ID = "client-desktop-1"
```
模板中 `"${SKETCHCAD_COLLAB_*}"` 占位符运行时由配置加载器替换。
3. 重启桌面程序，出现“协同”面板：加入共享图纸、提交待确认变更、查看图层、主客户端确认/拒绝/移交、导出。
4. 恢复单机：改回 `enabled=false` 并清除 `SKETCHCAD_COLLAB_CONFIG`。

### 1.6 功能与限制
- 可用：223 条命令、AI、标准件（193 类）、本地保存/导出、协同（启用后）。
- 限制：MVP 不含完整 CAD 编辑；协同依赖后端；历史/审计界面在 Web 更完整。

---

## 2. Web 版

### 2.1 后端启动（Web/Android 共用）

环境依赖：`build-backend/sketchcad_backend.exe` 是 Qt 编译的独立可执行，运行时需 Qt 6.10.1 MinGW 64 的 DLL 在 PATH 中。

```powershell
# 1) 准备 Qt 运行时（本机验证过）
$env:PATH = "C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;$env:PATH"

# 2) 启动后端（默认 127.0.0.1:18080）
cd <ROOT>\build-backend
.\sketchcad_backend.exe
```

启动成功输出：
```text
[PASS] SketchCAD backend listening on 127.0.0.1 18080
[INFO] apiVersion=v1 commandCount=223 stdpartVersion=...
```

可选环境变量：
| 变量 | 默认 | 说明 |
| --- | --- | --- |
| `SKETCHCAD_BACKEND_HOST` | `127.0.0.1` | 监听地址；局域网协同设为 `0.0.0.0` |
| `SKETCHCAD_BACKEND_PORT` | `18080` | 监听端口 |

测试账号（来自 `backend/config/test_users.json`，仅测试环境，生产必须替换）：
| 用户 | 密码 | 角色 | 能力 |
| --- | --- | --- | --- |
| admin | test-admin | admin | 全部操作 |
| editor | test-editor | editor | 绘图、保存、提交、导出；非主客户端不能确认 |
| viewer | test-viewer | viewer | 只读查看与审计过滤 |

数据存储：当前 MVP 使用内存协同仓库，进程退出后数据不保留。真实 MySQL 持久化需补齐数据库环境（第 5 章）。

### 2.2 前端启动

环境依赖：Node.js + npm（本机 Node/npm 验证通过）。

```powershell
cd <ROOT>\web
npm install --prefer-offline   # 首次安装依赖；已装可跳过
npm run dev                    # 开发模式：浏览器打开 http://127.0.0.1:5173
```

生产构建与本地预览：
```powershell
npm run build      # 生成 web/dist/
npm run preview    # http://127.0.0.1:4173
```

提示：若 `npm run build` 报 `[safe-delete] ... genie-trash ... ETIMEDOUT`，这是 CodeBuddy IDE 的删除保护 shim 所致，非代码缺陷。解决：先把 `web/dist` 改名（如 `dist_old`）再构建，或在独立终端/CI 中执行。

### 2.3 首次使用配置
1. 浏览器打开 `http://127.0.0.1:5173`（dev）或 `http://127.0.0.1:4173`（preview）。
2. 登录区输入 `editor` / `test-editor`，点击登录；页面显示 `PASS token=...`。
3. 工作台输入客户端 ID（如 `client-web-a`）和会话 ID（如 `session-web-1`），点击“创建会话”或“加入会话”。
4. 命令框输入 `line 0,0 10,0` 并“执行”；或用 AI 输入 `use tool to draw stdpart` 生成标准件。
5. “提交待确认变更”把修改送入待确认图层；成为主客户端后可确认/拒绝/移交。
6. “保存正式版本”“导出正式版本”操作服务端正式图纸；历史版本与图层审计面板可查询只读历史与过滤审计。

跨机器访问：设置前端环境变量 `VITE_API_BASE_URL=http://<后端IP>:18080` 后重新 `npm run build`；后端需以 `SKETCHCAD_BACKEND_HOST=0.0.0.0` 启动并放通防火墙端口。

### 2.4 验证命令
```powershell
cd <ROOT>\web
npm test       # 单元测试（6 文件 23 项）
npm run e2e    # 双浏览器协同端到端（需 Chrome 与 PATH 中的 Qt DLL）
```

---

## 3. Android 版

### 3.1 环境与依赖
- 构建：JDK 17、Gradle 8.7、Android SDK 34 / build-tools 34.0.0（已下载到 `<ROOT>/tools/`，无需系统级安装）。
- 运行：Android 7.0（API 24）及以上；需能访问后端服务。
- 测试账号同 Web（editor / test-editor）。

### 3.2 安装 APK
```powershell
$adb = "<ROOT>\tools\android-sdk\platform-tools\adb.exe"
& $adb devices                       # 确认设备已连接
& $adb install -r "<ROOT>\android\app\build\outputs\apk\debug\app-debug.apk"
```
手动安装：把 `app-debug.apk` 拷贝到手机，点击安装，允许“安装未知来源应用”。

### 3.3 首次使用配置（关键）

后端地址由编译期常量决定：`android/app/build.gradle.kts` 中
```kotlin
buildConfigField("String", "API_BASE_URL", "\"http://10.0.2.2:18080\"")
```
- `10.0.2.2` 是 Android 模拟器访问宿主机的特殊地址。若用真机，必须改成后端所在机器的局域网 IP（例如 `http://192.168.1.10:18080`），然后重新构建 APK：
```powershell
# 编辑 android/app/build.gradle.kts 的 API_BASE_URL 为本机局域网 IP
& "<ROOT>\android\build-apk.ps1"      # 重建 APK
```
- 手机与电脑须在同一 WLAN；Windows 防火墙需放通 18080 端口；后端以 `SKETCHCAD_BACKEND_HOST=0.0.0.0` 启动。
- 权限说明：仅申请网络、网络状态、录音（语音输入）三项；拒绝录音权限后文本输入仍可用，不会崩溃。

使用步骤：
1. 打开 App，输入 `editor` / `test-editor` 点击“登录”。
2. 输入“绘制一个 T 形槽用螺栓 M10X100” → “生成预览”识别标准件并显示参数卡片 → 修改规格/长度 → “确认参数并保存”走服务端命令执行并保存。
3. “图片识别”按钮当前使用 mock provider，只把识别结果填入输入框（真实识别未接入）。
4. “加入共享图纸”后可查看待确认图层（彩色标识 + 来源客户端 ID）、确认/拒绝/移交、导出正式版本。
5. 弱网/服务异常提示“网络异常，草稿已本地保存，未提交正式图纸”；联网后点“重试草稿”，版本冲突会提示刷新，不会静默覆盖正式图纸。

### 3.4 从源码构建
```powershell
& "<ROOT>\android\build-apk.ps1"            # 构建 APK
& "<ROOT>\android\build-apk.ps1" -UnitTest  # 同时运行单元测试
```

---

## 4. 三端功能差异与适用场景

| 功能 | 单机版 | Web 版 | Android 版 |
| --- | --- | --- | --- |
| 命令执行（223 条） | 支持 | 支持 | 支持（经服务端） |
| AI 助手 / 标准件（193 类） | 支持 | 支持 | 支持 |
| 本地绘图保存 | 支持（本地文件） | 不支持（必须存服务端） | 不支持（本地仅缓存/草稿） |
| WebGL / OpenGL ES 预览 | 桌面原生渲染 | 支持 WebGL | 支持 OpenGL ES |
| 缩放/平移/选择/图层高亮 | 支持 | 支持 | 支持 |
| 协同会话与待确认图层 | 支持（需启用开关） | 支持 | 支持 |
| 主客户端确认/拒绝/移交 | 支持 | 支持 | 支持 |
| 历史版本列表/详情/差异 | 部分（服务端 API） | 完整界面 | 服务端可用 |
| 图层审计查询与过滤 | 服务端可用 | 完整界面 | 服务端可用 |
| 权限矩阵界面提示 | 协同面板 | 按钮 gating | 服务端校验 |
| 语音输入 | 不支持 | 不支持 | 支持（真机） |
| 图片识别 | 不支持 | 不支持 | 仅 mock 入口 |
| 离线草稿 | 本地文档 | 浏览器缓存 | 支持（带版本校验） |
| 中英文切换 | 支持 | 支持 | 中文界面 |

适用场景：单机版适合离线设计与完整 CAD 命令；Web 版适合团队协作、权限/审计/历史版本管理；Android 版适合现场移动绘图、语音输入与随时查看协同图层。

---

## 5. 数据库迁移与版本更新

### 5.1 MySQL 持久化（当前为可选项）
- 迁移脚本：`<ROOT>/sql/mysql/001_init_collab_schema.sql`（初始 12 张表）、`002_enhance_history_audit.sql`（历史只读/审计只追加/权限字段）。
- 配置模板：`config/db_server.example.json`、`backend/config/backend.example.json`；凭据通过 `SKETCHCAD_DB_HOST/NAME/USER/PASSWORD` 注入。
- 状态：BLOCKED —— 当前环境未提供数据库凭据，MVP 使用内存仓库，真实 MySQL 迁移与集成测试未执行。恢复条件：部署 MySQL 8.x，设置上述 4 个环境变量，按顺序执行两个迁移脚本，运行 `python tests/server/mysql_integration_test.py`。
- 迁移安全性：脚本只含 CREATE / ALTER ADD / 触发器，禁止 DROP/DELETE/覆盖历史版本；执行前建议备份：
```bash
mysqldump --single-transaction --routines --triggers <db> > backup_before_002.sql
```

### 5.2 版本更新方式
- 桌面：运行 `./build.sh package` 生成新安装包，覆盖安装；用户文档保存在本地，升级不清除。
- Web：替换 `web/dist/` 并刷新页面；后端升级替换 `sketchcad_backend.exe` 后重启；API 版本 v1 向后兼容（新增字段可忽略）。
- Android：用 `adb install -r` 覆盖安装（`-r` 保留数据）；修改后端地址后必须重编 APK。
- 数据兼容：正式版本以 `revision` + `contentHash` 标识，历史版本只读不可覆盖；客户端升级后以服务端版本为准，版本冲突会提示刷新。

---

## 6. 常见问题与排查（FAQ）

| 现象 | 原因 | 排查/解决 |
| --- | --- | --- |
| 桌面启动后没有“协同”面板 | `collab_adapter.json` 的 `enabled=false` | 按 1.5 启用；确认 `SKETCHCAD_COLLAB_CONFIG` 指向正确文件 |
| Web 页面显示网络错误 | 后端未启动或地址不对 | 访问 `/health`；确认 `VITE_API_BASE_URL` 与后端地址一致 |
| 后端启动报 DLL 缺失 | Qt 运行时不在 PATH | 按 2.1 把 `C:\Qt\6.10.1\mingw_64\bin` 加入 PATH |
| 端口 18080 被占用 | 其他进程占用 | `netstat -ano | findstr 18080` 找到 PID，`taskkill /PID <pid> /F`；或设 `SKETCHCAD_BACKEND_PORT` |
| Android 登录失败/无网络 | 真机用 `10.0.2.2` 地址 | 改为后端局域网 IP 重编 APK（3.3）；确认同 WLAN 与防火墙 |
| 语音按钮不可用 | 录音权限被拒 | 授权后重试；文本输入始终可用 |
| 图片识别只返回预设文本 | 真实 provider 未接入 | 已知限制（mock），属正常行为 |
| 提示“版本冲突，请刷新后重试” | 服务端版本已前进 | 刷新正式版本后重新提交；草稿不会自动覆盖 |
| `npm run build` 报 safe-delete ETIMEDOUT | IDE 删除保护 shim | 先重命名 `web/dist` 再构建，或用独立终端 |
| 提交变更被拒（无权限） | viewer 角色只读 | 换 editor/admin 账号；服务端校验先于界面 |
| 草稿提交后未进正式图纸 | 设计如此 | 需主客户端确认；非主客户端修改只进待确认图层 |
| MySQL 集成测试显示 BLOCKED | 缺数据库凭据 | 按 5.1 配置环境变量与迁移 |
| 历史版本无法修改/删除 | 设计如此 | 历史版本只读（数据库触发器强制） |

---

## 7. 验证与自检清单

```powershell
# 桌面基线（单机行为）
& "<ROOT>\tests\collab\run_offline_regression.ps1"

# 后端契约
ctest --test-dir "<ROOT>\build-backend" --output-on-failure

# Web
cd <ROOT>\web; npm test; npm run e2e

# Android 单元测试
& "<ROOT>\android\build-apk.ps1" -UnitTest

# 跨端互操作
python "<ROOT>\tests\collab\desktop_web_interop_test.py"
python "<ROOT>\android\tests\cross_end_collab_test.py"
python "<ROOT>\android\tests\offline_draft_conflict_test.py"
```

全部结果见 `docs/final_integration_acceptance_report.md`。

---

## 8. 已知限制与后续

1. MySQL 真实持久化未启用（缺凭据）；当前为内存仓库，重启后数据清空。
2. Android 真机 UI/Espresso、语音与图片真实识别未实测（无设备/provider）。
3. 图片识别为 mock 入口；真实模型需替换 `ImageRecognitionProvider`。
4. iOS/鸿蒙仅有扩展评估（`docs/ios_harmony_extension_assessment.md`），未实现。
5. Web 容器部署脚本未提供；可按 `backend/config` 与 `web/vite.config.ts` 自行容器化。

更多细节：`docs/final_integration_acceptance_report.md`（验收状态）、`docs/android_mvp_report.md`、`docs/desktop_collab_report.md`、`docs/p9_08_enhancement_report.md`。
