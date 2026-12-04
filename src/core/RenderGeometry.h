#pragma once
// ============================================================================
// RenderGeometry —— 图元 → 渲染参数（世界坐标）的唯一转换入口
// ----------------------------------------------------------------------------
// 为什么需要这一层：
//   桌面端（GraphicsView/PlotRenderer）用 QPainterPath 画图，无界面端（Web/
//   Android/后端）则需要一份与画布无关的世界坐标参数。两边若各写一套几何推导，
//   必然出现「同一图元在 PC 与 Web 上尺寸/位置不一致」的分叉。本模块把
//   **语义解析**（圆弧扫掠归一、样条采样、折线弧段、标注比例换算、剖面线生成、
//   块引用展开、文本外框）全部收敛到 core，渲染端只负责「参数 → 顶点」的机械转换。
//
// 边界（与 PC 对齐的关键点）：
//   * 圆弧扫掠统一用 geo::arcSweepDeg（end<start 跨 0° 回绕），绘制方向为世界逆时针；
//   * 样条/折线/抛物线等曲线在服务端采样成折线，前端不再重复推导曲线语义；
//   * 标注数值（measured / drawingScale → value）由 dim::build 在服务端算好，
//     前端永远不接触绘图比例；
//   * 剖面线由 Section::generateHatchLines 生成（含材料图案与内孔 even-odd 裁剪）；
//   * 块引用由 SketchModel::expandBlockRef 展开为世界坐标子图元。
//
// JSON 契约（与 web/src/state.ts 的 RenderParams 一一对应）：
//   kind        12 类渲染语义分类（见 Kind）
//   a/b         直线端点
//   center      圆/圆弧/椭圆中心
//   radius      圆/圆弧半径
//   startDeg    圆弧起始角（度，世界逆时针）
//   sweepDeg    圆弧扫掠（度，已由 geo::arcSweepDeg 归一，恒为正）
//   radiusX/Y   椭圆长/短半轴
//   rotationDeg 椭圆长轴角 / 文本旋转角 / 标注数字旋转角
//   points      折线类与采样后的曲线点列（世界坐标）
//   closed      点列是否闭合
//   holes       剖面内孔点列
//   hatchLines  服务端生成的剖面线（每项一对端点）
//   extLines    尺寸界线
//   dimLines    尺寸线 / 指引线
//   arcPoly     角度、弧长标注的圆弧尺寸线（折线近似）
//   arrows      尺寸箭头（尖端 + 方向角 + 长度/宽度）
//   label       标注数字（文本 + 中心 + 旋转 + 字高/字宽）
//   text        文本内容
//   frame       文本外框 4 点（已按旋转展开）
//   children    块引用展开后的子图元参数
// ============================================================================
#include <QJsonObject>
#include <QString>
#include <utility>
#include <vector>

#include "Element.h"
#include "Vec.h"

namespace SketchCAD {

class SketchModel;

namespace render {

// 12 类图元的渲染语义分类（与 PC 的 ElementType 一一对应）。
enum class Kind {
    Line, Circle, Arc, Rectangle, Polygon, Polyline,
    Spline, Ellipse, Text, Dimension, Section, BlockReference
};

QString kindName(Kind k);

// 尺寸箭头（服务端按 dim::Style 的 arrowLen/arrowWidth 解析，前端只画外形）。
struct Arrow {
    Vec3 tip;
    double dirDeg = 0;      // 由尾指向尖的方向角（度）
    double lengthMm = 0;
    double widthMm = 0;
};

// 文字/标注数字（位置、旋转、字高、字宽均由服务端度量得到）。
struct Label {
    QString text;
    Vec3 origin;
    double rotationDeg = 0;
    double heightMm = 0;
    double widthMm = 0;
};

// 服务端离散后的折线（世界坐标）。圆/圆弧/椭圆也已在此采样完毕，
// 渲染端不再自行决定采样段数，从而与 PC 的离散结果逐点一致。
struct Polyline {
    std::vector<Vec3> points;
    bool closed = false;
};

// 世界包围盒（由图元真实几何求得，供取景与框选直接使用）。
struct Bounds {
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
};

// 一个图元的渲染参数。字段按 kind 取用，未使用的字段保持默认值。
struct Params {
    Kind kind = Kind::Line;
    bool valid = false;

    // 通用点对（直线端点 / 尺寸界线 / 尺寸线）
    Vec3 a, b;
    std::vector<std::pair<Vec3, Vec3>> extLines;   // 尺寸界线
    std::vector<std::pair<Vec3, Vec3>> dimLines;   // 尺寸线
    std::vector<Vec3> arcPoly;                     // 角度/弧长标注的圆弧尺寸线

    // 圆 / 圆弧 / 椭圆
    Vec3 center;
    double radius = 0;
    double radiusX = 0, radiusY = 0;
    double rotationDeg = 0;
    double startDeg = 0, sweepDeg = 0;             // 圆弧：起点角 + 归一后的逆时针扫掠

    // 多边形 / 折线 / 样条 / 剖面外边界（服务端已采样成折线）
    std::vector<Vec3> points;
    bool closed = false;

    // 剖面区域
    std::vector<std::vector<Vec3>> holes;
    std::vector<std::pair<Vec3, Vec3>> hatchLines;  // 服务端生成的剖面线

    // 标注
    std::vector<Arrow> arrows;
    bool hasLabel = false;
    Label label;

    // 文本
    QString text;
    Vec3 origin;                                   // 文本锚点（世界坐标）
    double heightMm = 0, widthMm = 0;
    std::vector<Vec3> frame;                        // 文本外框 4 点（已按旋转展开）

    // 块引用：展开后的子图元参数
    std::vector<Params> children;

    // ---- 服务端直接产出的可渲染几何（schemaVersion=2 契约）----
    // 这三项由 buildParams 在语义解析后统一补齐，与上面的语义字段并存：
    // 语义字段供渲染端做命中判定与兼容，polylines/labels/bounds 供零推导渲染。
    std::vector<Polyline> polylines;   // 已离散的折线（权威绘制数据）
    std::vector<Label> labels;         // 文本/标注数字
    Bounds bounds;                     // 世界包围盒
    bool hasBounds = false;
};

// 由图元 + 模型解析渲染参数。model 可空（无块表/无标注样式时的降级路径）。
Params buildParams(const Element& e, const SketchModel* model);

// 参数 → JSON（与 web/src/state.ts 的 RenderParams 字段一一对应）。
QJsonObject toJson(const Params& p);

} // namespace render
} // namespace SketchCAD
