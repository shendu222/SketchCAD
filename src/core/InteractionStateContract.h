#pragma once

// 平台无关的交互状态契约（无 Qt、无 Widgets、无渲染依赖）。
// PC 的 ITool/ToolManager/GraphicsView 与 Web 的 web/src/interaction.ts
// 都以此处定义的字段和事件名为迁移边界；桌面端当前实现保持原样，
// 本头文件为共享语义的单一文字契约，避免 Web 端另造一套状态语义。
//
// 对应 web/src/interaction.ts 的 InteractionState / InteractionMachine。

#include <string>
#include <vector>

namespace SketchCAD {
namespace InteractionContract {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

enum class SnapMode { None, Grid, Endpoint, Center };

struct InteractionState {
    std::string activeTool;                 // "select" | "line" | "circle" | "arc" | "rect"
    std::vector<Point> pendingPts;          // 已确认的取点
    std::vector<std::string> previewElements; // 预览图元（几何 JSON 的精简投影）
    SnapMode snapMode = SnapMode::None;
    bool ortho = false;
    bool polar = false;
    std::vector<int> selectedIds;
};

// 事件名与 web/src/interaction.ts 的 InteractionMachine 方法一一对应。
// 返回一个命令 token（如 "line 0,0 10,0"）；空串表示本次事件只更新预览。
struct InteractionResult {
    std::string token;
    bool cancel = false;
};

// onPress / onMove / onRelease / onOption / onPoint / onCancel
// 由各端自行实现；此处仅固定语义：
//   onPoint   - 提交一个世界坐标点，必要时返回命令 token
//   onPress   - 左键按下，等同 onPoint（拖拽类工具可覆盖）
//   onMove    - 鼠标移动，只更新橡皮筋预览
//   onRelease - 左键释放，拖拽类工具在此结算
//   onOption  - 命令行选项/快捷键（F8 正交、F9 栅格、P 极轴、ESC 取消、ENTER 结束）
//   onCancel  - 清空待定点与预览

}  // namespace InteractionContract
}  // namespace SketchCAD
