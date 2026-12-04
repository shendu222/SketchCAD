#include "CoreEngineAdapter.h"

#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <memory>
#include <vector>

#include "core/CommandInterpreter.h"
#include "core/Element.h"
#include "core/RenderGeometry.h"
#include "core/SketchModel.h"

namespace {
constexpr double kPi = 3.14159265358979323846;

QString typeName(SketchCAD::ElementType type) {
    switch (type) {
        case SketchCAD::ElementType::Line:       return QStringLiteral("line");
        case SketchCAD::ElementType::Circle:     return QStringLiteral("circle");
        case SketchCAD::ElementType::Arc:        return QStringLiteral("arc");
        case SketchCAD::ElementType::Rectangle:  return QStringLiteral("rect");
        case SketchCAD::ElementType::Polygon:    return QStringLiteral("polygon");
        case SketchCAD::ElementType::Spline:     return QStringLiteral("spline");
        case SketchCAD::ElementType::Constraint: return QStringLiteral("constraint");
        case SketchCAD::ElementType::Dimension:  return QStringLiteral("dimension");
        case SketchCAD::ElementType::Ellipse:    return QStringLiteral("ellipse");
        case SketchCAD::ElementType::Polyline:   return QStringLiteral("polyline");
        case SketchCAD::ElementType::Text:       return QStringLiteral("text");
        case SketchCAD::ElementType::Hatch:      return QStringLiteral("hatch");
        case SketchCAD::ElementType::BlockRef:   return QStringLiteral("blockref");
        case SketchCAD::ElementType::Xline:      return QStringLiteral("xline");
        case SketchCAD::ElementType::Boundary:   return QStringLiteral("boundary");
        case SketchCAD::ElementType::MText:      return QStringLiteral("mtext");
        case SketchCAD::ElementType::Table:      return QStringLiteral("table");
        case SketchCAD::ElementType::Point:      return QStringLiteral("point");
        case SketchCAD::ElementType::MLeader:    return QStringLiteral("mleader");
        case SketchCAD::ElementType::Fcf:        return QStringLiteral("fcf");
    }
    return QStringLiteral("element");
}

QJsonObject pointJson(const SketchCAD::Vec3& p) {
    QJsonObject object;
    object.insert(QStringLiteral("x"), p.x);
    object.insert(QStringLiteral("y"), p.y);
    return object;
}

QJsonArray pointsJson(const std::vector<SketchCAD::Vec3>& pts) {
    QJsonArray array;
    for (const SketchCAD::Vec3& p : pts) array.append(pointJson(p));
    return array;
}

void appendArcPoints(const SketchCAD::Element& element, QJsonArray& out) {
    if (element.pts.empty() || element.radius <= 0) return;
    const SketchCAD::Vec3 center = element.pts.front();
    double start = element.startAngle;
    double end = element.endAngle;
    if (std::abs(end - start) < 1e-9) end += 360.0;
    constexpr int kSegments = 24;
    for (int i = 0; i <= kSegments; ++i) {
        const double angle = (start + (end - start) * i / kSegments) * kPi / 180.0;
        out.append(pointJson(SketchCAD::Vec3(
            center.x + element.radius * std::cos(angle),
            center.y + element.radius * std::sin(angle))));
    }
}

void appendEllipsePoints(const SketchCAD::Element& element, QJsonArray& out) {
    if (element.pts.empty() || element.radius <= 0 || element.radiusY <= 0) return;
    const SketchCAD::Vec3 center = element.pts.front();
    const double rotation = element.rotation * kPi / 180.0;
    const double cosR = std::cos(rotation);
    const double sinR = std::sin(rotation);
    constexpr int kSegments = 48;
    for (int i = 0; i <= kSegments; ++i) {
        const double angle = 2.0 * kPi * i / kSegments;
        const double x = element.radius * std::cos(angle);
        const double y = element.radiusY * std::sin(angle);
        out.append(pointJson(SketchCAD::Vec3(
            center.x + x * cosR - y * sinR,
            center.y + x * sinR + y * cosR)));
    }
}
}  // namespace

struct CoreEngineAdapter::Impl {
    SketchCAD::SketchModel model;
    SketchCAD::CommandInterpreter interpreter{&model};
};

CoreEngineAdapter::CoreEngineAdapter() : impl_(std::make_unique<Impl>()) {}
CoreEngineAdapter::~CoreEngineAdapter() = default;

QJsonObject CoreEngineAdapter::parsePoint(const QString& text, double baseX, double baseY) {
    QJsonObject result;
    SketchCAD::Vec3 world;
    // 唯一换算入口在 PC 核心：Web 不重写 x,y / @dx,dy / d<a / @d<a 语法。
    const bool ok = impl_->model.parsePointToWorld(text, SketchCAD::Vec3(baseX, baseY, 0.0), world);
    result.insert(QStringLiteral("ok"), ok);
    if (ok) {
        QJsonObject point;
        point.insert(QStringLiteral("x"), world.x);
        point.insert(QStringLiteral("y"), world.y);
        result.insert(QStringLiteral("point"), point);
    } else {
        result.insert(QStringLiteral("errorCode"), QStringLiteral("INVALID_POINT"));
    }
    return result;
}

CommandExecutionResult CoreEngineAdapter::execute(const QString& commandLine) {
    CommandExecutionResult result;
    result.commandLine = commandLine;

    if (!impl_->interpreter.execute(commandLine)) {
        result.ok = false;
        result.errorCode = QStringLiteral("INVALID_ARGUMENT");
        result.message = QStringLiteral("core command failed: %1").arg(commandLine);
        return result;
    }

    result.ok = true;
    result.message = QStringLiteral("executed through sketchcad_core CommandInterpreter");

    const bool isStdPart = commandLine.trimmed().startsWith(
        QStringLiteral("stdpart"), Qt::CaseInsensitive);
    const QString source = isStdPart ? QStringLiteral("sketchcad-core/stdpart")
                                     : QStringLiteral("sketchcad-core");

    QJsonArray elements;
    for (const SketchCAD::Element& element : impl_->model.elements()) {
        QJsonObject item;
        item.insert(QStringLiteral("id"), element.id);
        item.insert(QStringLiteral("type"), typeName(element.type));
        item.insert(QStringLiteral("layerId"), element.layer);
        item.insert(QStringLiteral("specification"), commandLine);
        item.insert(QStringLiteral("source"), source);
        item.insert(QStringLiteral("name"), element.name);

        QJsonArray points;
        switch (element.type) {
            case SketchCAD::ElementType::Arc:
                appendArcPoints(element, points);
                break;
            case SketchCAD::ElementType::Ellipse:
                appendEllipsePoints(element, points);
                break;
            case SketchCAD::ElementType::Circle:
                if (!element.pts.empty()) {
                    const SketchCAD::Vec3 center = element.pts.front();
                    const double r = element.radius;
                    item.insert(QStringLiteral("x1"), center.x - r);
                    item.insert(QStringLiteral("y1"), center.y - r);
                    item.insert(QStringLiteral("x2"), center.x + r);
                    item.insert(QStringLiteral("y2"), center.y + r);
                }
                break;
            default:
                points = pointsJson(element.pts);
                break;
        }
        if (!points.isEmpty()) item.insert(QStringLiteral("points"), points);
        if (element.radius > 0) item.insert(QStringLiteral("radius"), element.radius);
        if (!element.text.isEmpty()) item.insert(QStringLiteral("text"), element.text);

        // 统一渲染参数：12 类图元的世界坐标语义（圆弧扫掠归一、样条采样、
        // 标注比例换算、剖面线、块引用展开、文本外框）全部在 core 解析完毕。
        // 前端只做「参数 → 顶点」的机械转换，不再自行推导几何，
        // 从而保证同一图元在 PC 与 Web 上的语义、尺寸与图层归属完全一致。
        item.insert(QStringLiteral("render"),
                    SketchCAD::render::toJson(
                        SketchCAD::render::buildParams(element, &impl_->model)));

        elements.append(item);
    }

    QJsonObject geometry;
    geometry.insert(QStringLiteral("schemaVersion"), 2);
    geometry.insert(QStringLiteral("engine"), QStringLiteral("sketchcad-core-command-interpreter"));
    geometry.insert(QStringLiteral("deterministic"), true);
    geometry.insert(QStringLiteral("elements"), elements);
    result.geometry = geometry;
    return result;
}
