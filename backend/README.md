# SketchCAD Backend MVP

P9-04 后端服务：把命令、标准件、AI、图纸保存、协同确认和导出统一服务化，供 Web 前端与 Android 端共用。

## 依赖清单

| 依赖 | 版本/来源 | 用途 |
| --- | --- | --- |
| CMake | >= 3.16 | 构建 |
| C++ | C++17 | 后端实现语言 |
| Qt Core | 6.10.1 mingw_64 | JSON、配置、服务基础类型 |
| Qt Network | 6.10.1 mingw_64 | HTTP 服务 |
| MinGW-w64 | GCC 13.1.0 | Windows 编译 |
| Python | 3.x | HTTP API 契约测试脚本，仅使用标准库 |

数据库凭据不写入源码；配置模板见 `backend/config/backend.example.json`，环境变量见 `docs/db_schema_design.md`。

## 构建

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\cmake.exe" -S "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/backend" -B "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend" -G Ninja -DCMAKE_MAKE_PROGRAM=C:/Qt/Tools/Ninja/ninja.exe -DCMAKE_CXX_COMPILER=C:/Qt/Tools/mingw1310_64/bin/g++.exe -DCMAKE_BUILD_TYPE=Release
& "C:\Qt\Tools\Ninja\ninja.exe" -C "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend"
```

## 运行

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;$env:PATH"
$env:SKETCHCAD_BACKEND_HOST = "127.0.0.1"
$env:SKETCHCAD_BACKEND_PORT = "18080"
& "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend/sketchcad_backend.exe"
```

健康检查：`GET http://127.0.0.1:18080/health`

## 测试

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.10.1\mingw_64\bin;C:\Qt\Tools\Ninja;$env:PATH"
& "C:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/build/backend" --output-on-failure
python "d:/01-CAD/02-avticationCAD/sketch-cad-cpp/backend/tests/http_contract_test.py"
```

## API 契约

- OpenAPI：`backend/docs/openapi.yaml`
- Android 复用边界：`backend/docs/android_reuse_boundary.md`

## 已知边界

- 当前协同仓库为内存实现，真实 MySQL 仓库待 P9-03 凭据补齐后接入。
- 核心引擎使用确定性隔离适配器；生产适配器应委托现状版核心引擎，不得在 API 层复制几何算法。
- AI provider 当前为本地 mock，真实 provider 可替换。
