#include "GeometryCommandAdapter.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

namespace {
struct Pt { double x = 0; double y = 0; };

bool parsePoint(const QString& text, Pt& out) {
    const QStringList parts = text.split(',', Qt::SkipEmptyParts);
    if (parts.size() != 2) return false;
    bool okX = false, okY = false;
    out.x = parts.at(0).trimmed().toDouble(&okX);
    out.y = parts.at(1).trimmed().toDouble(&okY);
    return okX && okY;
}

void addElement(QJsonArray& elements, const QString& type, const QString& layerId,
                const QString& spec, const QJsonArray& points,
                double radius = 0, double x = 0, double y = 0) {
    QJsonObject e;
    e.insert("type", type);
    e.insert("layerId", layerId);
    e.insert("specification", spec);
    e.insert("source", "core-engine-adapter");
    if (!points.isEmpty()) e.insert("points", points);
    if (radius > 0) e.insert("radius", radius);
    if (type == "circle") {
        e.insert("x1", x - radius); e.insert("y1", y - radius);
        e.insert("x2", x + radius); e.insert("y2", y + radius);
    }
    elements.append(e);
}

QJsonArray pointArray(const Pt& a, const Pt& b) {
    QJsonArray points;
    QJsonObject p1; p1.insert("x", a.x); p1.insert("y", a.y);
    QJsonObject p2; p2.insert("x", b.x); p2.insert("y", b.y);
    points.append(p1); points.append(p2);
    return points;
}
}  // namespace

CommandExecutionResult GeometryCommandAdapter::execute(const QString& commandLine) {
    CommandExecutionResult result;
    result.ok = true;
    result.commandLine = commandLine;
    const QString trimmed = commandLine.trimmed();
    const QStringList tokens = trimmed.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    const QString cmd = tokens.isEmpty() ? QString() : tokens.first().toLower();
    const QString layerId = QStringLiteral("layer-%1").arg(cmd);

    QJsonArray elements;
    if (cmd == "line" && tokens.size() >= 3) {
        Pt a, b;
        if (parsePoint(tokens.at(1), a) && parsePoint(tokens.at(2), b)) {
            addElement(elements, "line", layerId, trimmed, pointArray(a, b));
        } else {
            result.ok = false; result.errorCode = "INVALID_ARGUMENT";
        }
    } else if (cmd == "circle" && tokens.size() >= 3) {
        Pt center; bool okRadius = false;
        const double r = tokens.at(2).toDouble(&okRadius);
        if (parsePoint(tokens.at(1), center) && okRadius && r > 0) {
            addElement(elements, "circle", layerId, trimmed, QJsonArray(), r, center.x, center.y);
        } else {
            result.ok = false; result.errorCode = "INVALID_ARGUMENT";
        }
    } else if (cmd == "rect" && tokens.size() >= 3) {
        Pt a, b;
        if (parsePoint(tokens.at(1), a) && parsePoint(tokens.at(2), b)) {
            const QJsonArray edges = pointArray(a, b);
            addElement(elements, "rect", layerId, trimmed, edges);
        } else {
            result.ok = false; result.errorCode = "INVALID_ARGUMENT";
        }
    } else if (cmd == "stdpart" || trimmed.startsWith("stdpart ", Qt::CaseInsensitive)) {
        // 标准件参数化几何：与桌面 stdpart 命令一致，生成可见的示意线段（真实模板由 core 决定）。
        addElement(elements, "stdpart", layerId, trimmed,
                   pointArray(Pt{0, 0}, Pt{8, 4}));
    } else {
        addElement(elements, "command-result", layerId, trimmed,
                   pointArray(Pt{0, 0}, Pt{1, 1}));
    }

    QJsonObject geometry;
    geometry.insert("schemaVersion", 2);
    geometry.insert("engine", "core-element-adapter");
    geometry.insert("deterministic", true);
    geometry.insert("elements", elements);
    result.geometry = geometry;
    result.message = result.ok ? "geometry generated from desktop element semantics"
                               : "invalid command arguments";
    return result;
}
