#pragma once
// =============================================================================
// V2V3dCommands.h — SketchCAD 侧 v2v3d 命令族（P3D-09；方案 12.9 步 4 追加式）
//
// 命令族（追加式——既有 224 命令零改动；N=3 显式记录）：
//   v2v3d export <输出.json> [--source-id <ID>] [--max-deviation <mm>]
//       当前图纸→反哺计划 JSON（exchange_drawing_plan 内部同源词表——D46：
//       hosting 匿名空间函数不可跨层复用（core→host 依赖方向禁止），core 层
//       自足实现同词表 geometry/metadata；hosting ABI 反向复用=遗留扩展项）
//   v2v3d check   发现链探测 Studio exe（环境变量 OMBD_SKETCHCAD_STUDIO_EXE
//       →QSettings OpenMBD/StudioExe→产品布局候选——与 Studio 侧 SketchCadLauncher
//       四级发现对称新增，7.1 伴随进程模式）——报告发现结果+恢复条件
//   v2v3d convert <输入.sketch>  QProcess 启动 Studio --v2v3d-convert（超时
//       kill/僵尸/stderr 入日志；产物路径回显；Studio 缺失=显式报错+恢复条件）
//
// 方案依据：docs/二维图纸转三维模型方案.md 12.9 步 4 / 7.1（三模式表）/
//   6.1（SketchCAD 侧改动表：命令族/菜单/基线 capture/AI 工具可选）。
// =============================================================================
#include "Commands.h"

namespace SketchCAD {

/// @brief 注册 v2v3d 命令族（registerBuiltins 尾部追加——追加式零既有改动）。
void registerV2v3dCommands(CommandRegistry& reg);

} // namespace SketchCAD
