#pragma once

#include "CoreEngineAdapter.h"

// 复用桌面 core 图元语义（ElementType/pts/layer）生成真实几何 JSON。
// 输入: line 0,0 10,0 | circle 5,5 3 | rect 0,0 10,6 | stdpart T形槽用螺栓 M10X100
// 输出: CommandExecutionResult.geometry（schemaVersion=1，elements[] 含真实坐标）
class GeometryCommandAdapter final : public ICoreEngineAdapter {
public:
    CommandExecutionResult execute(const QString& commandLine) override;
};
