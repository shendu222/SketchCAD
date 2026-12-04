// ============================================================================
// RenderGeometry —— 图元 → 渲染参数 实现
// ----------------------------------------------------------------------------
// 本文件是「PC 画布」与「Web/无界面端」之间唯一的几何语义出口。
// 每一条分支都直接复用 src/core 里已有的几何/标注/剖面/块/文字模块，
// 因此服务端产出的参数与 PC 画布上的绘制在语义上同源（仅像素级采样差异）。
// ============================================================================
#include "core/RenderGeometry.h"

#include <QJsonArray>
#include <QRectF>

#include <algorithm>
#include <cmath>

#include "core/DimStyle.h"
#include "core/Geometry.h"
#include "core/Section.h"
#include "core/SketchModel.h"
#include "core/SplineModes.h"
#include "core/TextMetrics.h"
#include "core/TextStyle.h"

namespace SketchCAD {
namespace render {

namespace {

constexpr double kPi = 3.14159265358979323846;

// 圆/圆弧采样段数（前端按同一约定取点，保证 PC 与 Web 的弧线形状一致）。
constexpr int kCircleSegments = 128;
constexpr int kEllipseSegments = 128;
// 曲线采样密度（与服务端 curve 离散一致：折线每段 16 点，锥曲线 48/64 点）。
constexpr int kSplinePerSeg = 16;
constexpr int kParabolaSamples = 48;
constexpr int kHyperbolaSamples = 64;
// 前端使用的离散约定在此统一到 core：圆/椭圆 128 段，圆弧每 3° 一段。
constexpr int kRenderCircleSegments = 128;
constexpr int kRenderEllipseSegments = 128;
constexpr double kRenderArcSegmentDeg = 3.0;

// ---- 曲线离散（与 PC 视图的弧线形状一致，前端不再自行决定段数）----
std::vector<Vec3> sampleCirclePoints(const Vec3& center, double radius) {
    std::vector<Vec3> out;
    out.reserve(kRenderCircleSegments);
    for (int i = 0; i < kRenderCircleSegments; ++i) {
        const double a = (i / double(kRenderCircleSegments)) * 2.0 * kPi;
        out.emplace_back(center.x + radius * std::cos(a), center.y + radius * std::sin(a), 0);
    }
    return out;
}

std::vector<Vec3> sampleArcPoints(const Vec3& center, double radius,
                                  double startDeg, double sweepDeg) {
    const double sweep = sweepDeg >= 0 ? sweepDeg : sweepDeg + 360.0;
    const int segments = std::max(2, int(std::ceil(std::abs(sweep) / kRenderArcSegmentDeg)));
    std::vector<Vec3> out;
    out.reserve(segments + 1);
    for (int i = 0; i <= segments; ++i) {
        const double a = (startDeg + sweep * i / segments) * kPi / 180.0;
        out.emplace_back(center.x + radius * std::cos(a), center.y + radius * std::sin(a), 0);
    }
    return out;
}

std::vector<Vec3> sampleEllipsePoints(const Vec3& center, double rx, double ry,
                                      double rotationDeg) {
    const double rad = rotationDeg * kPi / 180.0;
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    std::vector<Vec3> out;
    out.reserve(kRenderEllipseSegments);
    for (int i = 0; i < kRenderEllipseSegments; ++i) {
        const double t = (i / double(kRenderEllipseSegments)) * 2.0 * kPi;
        const double x = rx * std::cos(t);
        const double y = ry * std::sin(t);
        out.emplace_back(center.x + x * c - y * s, center.y + x * s + y * c, 0);
    }
    return out;
}

Vec3 rotateAround(const Vec3& p, const Vec3& center, double deg) {
    const double rad = deg * kPi / 180.0;
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    const double dx = p.x - center.x;
    const double dy = p.y - center.y;
    return Vec3(center.x + dx * c - dy * s, center.y + dx * s + dy * c, p.z);
}

// 由轴对齐外框 + 旋转角生成 4 点外框（逆时针：左下 → 右下 → 右上 → 左上）。
std::vector<Vec3> rotatedRect(const QRectF& box, const Vec3& pivot, double rotationDeg) {
    std::vector<Vec3> out;
    if (box.isNull()) return out;
    const Vec3 corners[4] = {
        Vec3(box.left(),  box.bottom(), 0),
        Vec3(box.right(), box.bottom(), 0),
        Vec3(box.right(), box.top(),    0),
        Vec3(box.left(),  box.top(),    0),
    };
    out.reserve(4);
    for (const Vec3& c : corners) out.push_back(rotateAround(c, pivot, rotationDeg));
    return out;
}

Params buildLine(const Element& e) {
    Params p;
    p.kind = Kind::Line;
    if (e.pts.size() < 2) return p;
    p.a = e.pts[0];
    p.b = e.pts[1];
    p.valid = true;
    return p;
}

Params buildCircle(const Element& e) {
    Params p;
    p.kind = Kind::Circle;
    if (e.pts.empty() || e.radius <= 1e-9) return p;
    p.center = e.pts[0];
    p.radius = e.radius;
    p.valid = true;
    return p;
}

Params buildArc(const Element& e) {
    Params p;
    p.kind = Kind::Arc;
    if (e.pts.empty() || e.radius <= 1e-9) return p;
    p.center = e.pts[0];
    p.radius = e.radius;
    p.startDeg = e.startAngle;
    // 世界扫掠归一：end<start 是跨 0° 回绕的合法表示（DXF 342°→17.6° 实为 35.2°）。
    p.sweepDeg = geo::arcSweepDeg(e.startAngle, e.endAngle);
    p.valid = true;
    return p;
}

Params buildRectangle(const Element& e) {
    Params p;
    p.kind = Kind::Rectangle;
    if (e.pts.size() < 2) return p;
    const double x0 = std::min(e.pts[0].x, e.pts[1].x);
    const double x1 = std::max(e.pts[0].x, e.pts[1].x);
    const double y0 = std::min(e.pts[0].y, e.pts[1].y);
    const double y1 = std::max(e.pts[0].y, e.pts[1].y);
    p.points = {Vec3(x0, y0, 0), Vec3(x1, y0, 0), Vec3(x1, y1, 0), Vec3(x0, y1, 0)};
    p.closed = true;
    p.valid = true;
    return p;
}

Params buildPolygon(const Element& e) {
    Params p;
    p.kind = Kind::Polygon;
    if (e.pts.size() < 2) return p;
    p.points = e.pts;
    p.closed = e.polyClosed();
    p.valid = true;
    return p;
}

Params buildPolyline(const Element& e) {
    Params p;
    p.kind = Kind::Polyline;
    if (e.pts.size() < 2) return p;
    // 折线的三种形态与 PC ElementPath::buildPath 完全一致：
    //   splineSubType==1 → PEDIT Fit（Catmull-Rom 过点）
    //   splineSubType==2 → PEDIT Spline（三次 B 样条逼近）
    //   其它            → 直线段 + 圆弧段混合（arcFlags）
    if (e.splineSubType == 1) {
        p.points = geo::samplePolylineFit(e.pts, e.closed, kSplinePerSeg);
    } else if (e.splineSubType == 2 && e.pts.size() >= 3) {
        p.points = geo::samplePolylineSpline(e.pts, e.closed, kSplinePerSeg);
    } else {
        p.points = geo::samplePolyline(e.pts, e.arcFlags, e.closed, kSplinePerSeg);
    }
    p.closed = e.closed;
    p.valid = !p.points.empty();
    return p;
}

Params buildSpline(const Element& e) {
    Params p;
    p.kind = Kind::Spline;
    if (e.pts.size() < 2) return p;
    switch (e.splineSubType) {
        case 1:  // 抛物线（3 控制点）
            if (e.pts.size() >= 3)
                p.points = spline::sampleParabola(e.pts[0], e.pts[1], e.pts[2], kParabolaSamples);
            break;
        case 2:  // 双曲线（2 焦点 + 曲线上一点）
            if (e.pts.size() >= 3)
                p.points = spline::sampleHyperbola(e.pts[0], e.pts[1], e.pts[2], kHyperbolaSamples);
            break;
        case 3:  // 抛物线（4 点拟合）
            if (e.pts.size() >= 4)
                p.points = spline::sampleParabola4P(e.pts, kParabolaSamples);
            break;
        case 4:  // 抛物线（焦点准线）
            if (e.pts.size() >= 3)
                p.points = spline::sampleParabolaFD(e.pts[0], e.pts[1], e.pts[2], kHyperbolaSamples);
            break;
        case 5:  // 样条过点
        case 6:  // 自由手绘
            p.points = geo::sampleSpline(e.pts, kSplinePerSeg);
            break;
        default: // Catmull-Rom 插值（默认）
            p.points = geo::sampleSpline(e.pts, kSplinePerSeg);
            break;
    }
    p.closed = false;
    p.valid = !p.points.empty();
    return p;
}

Params buildEllipse(const Element& e) {
    Params p;
    p.kind = Kind::Ellipse;
    if (e.pts.empty() || e.radius <= 1e-9 || e.radiusY <= 1e-9) return p;
    p.center = e.pts[0];
    p.radiusX = e.radius;
    p.radiusY = e.radiusY;
    p.rotationDeg = e.rotation;
    p.valid = true;
    return p;
}

Params buildText(const Element& e, const SketchModel* model) {
    Params p;
    p.kind = Kind::Text;
    if (e.pts.empty() || e.text.isEmpty()) return p;
    p.text = e.text;
    p.origin = e.pts[0];
    p.rotationDeg = e.rotation;
    // 字高：Text 用 radius 复用为字高(mm)；缺省回落国标 3.5mm。
    p.heightMm = e.radius > 0.1 ? e.radius : 3.5;
    // 外框：与屏幕/打印/取景三处同源的 TextMetrics::elementBoundsMm（9 点对齐已含），
    // 再按 e.rotation 绕锚点旋成真实外框四边形。
    const QRectF box = TextMetrics::elementBoundsMm(e, model);
    if (!box.isNull()) {
        p.widthMm = box.width();
        p.heightMm = box.height();
        p.frame = rotatedRect(box, e.pts[0], e.rotation);
    }
    p.valid = true;
    return p;
}

Params buildDimension(const Element& e, const SketchModel* model) {
    Params p;
    p.kind = Kind::Dimension;
    dim::Style st = model ? model->dimStyleFor(e) : dim::Style();
    const dim::Geom g = dim::build(e, st);
    if (!g.valid) return p;
    p.extLines = g.ext;
    p.dimLines = g.line;
    p.arcPoly = g.arcPoly;
    p.arrows.reserve(g.arrows.size());
    for (const dim::Arrow& a : g.arrows) {
        Arrow arrow;
        arrow.tip = a.tip;
        arrow.dirDeg = a.dirDeg;
        arrow.lengthMm = st.arrowLen;
        arrow.widthMm = st.arrowWidth;
        p.arrows.push_back(arrow);
    }
    if (!g.label.isEmpty()) {
        p.hasLabel = true;
        p.label.text = g.label;
        p.label.origin = g.textPos;
        p.label.rotationDeg = g.textRotDeg;
        p.label.heightMm = st.textHeight;
        // 数字宽度用与屏幕/打印同源的文字度量（核心层测量，前端不猜）。
        ResolvedTextStyle rs = model ? resolveTextStyle(e, model) : ResolvedTextStyle();
        rs.height = st.textHeight;
        p.label.widthMm = TextMetrics::lineWidthMm(rs, g.label, st.textHeight);
    }
    p.valid = true;
    return p;
}

Params buildSection(const Element& e) {
    Params p;
    p.kind = Kind::Section;
    const SectionRegion region = hatchRegionFromElement(e);
    if (region.boundary.size() < 2) return p;
    p.points = region.boundary;
    p.closed = true;
    p.holes = region.holes;
    // 剖面线由服务端生成（含材料图案族与内孔 even-odd 裁剪）；豁免类别不画剖面线。
    if (hatchDrawMode(region) == HatchDraw::Hatch) {
        const std::vector<geo::Seg> segs = generateHatchLines(region);
        p.hatchLines.reserve(segs.size());
        for (const geo::Seg& s : segs) p.hatchLines.emplace_back(s.a, s.b);
    }
    p.valid = true;
    return p;
}

Params buildBlockReference(const Element& e, const SketchModel* model, int depth);

Params buildBlockReference(const Element& e, const SketchModel* model, int depth) {
    Params p;
    p.kind = Kind::BlockReference;
    if (!model || depth > 8) return p;
    const std::vector<Element> subs = model->expandBlockRef(e);
    p.children.reserve(subs.size());
    for (const Element& sub : subs) {
        // expandBlockRef 已递归展开嵌套块；此处仍做深度保护，避免异常数据造成递归爆栈。
        p.children.push_back(sub.type == ElementType::BlockRef
                                 ? buildBlockReference(sub, model, depth + 1)
                                 : buildParams(sub, model));
    }
    p.valid = true;
    return p;
}

} // namespace

QString kindName(Kind k) {
    switch (k) {
        case Kind::Line:           return QStringLiteral("line");
        case Kind::Circle:         return QStringLiteral("circle");
        case Kind::Arc:            return QStringLiteral("arc");
        case Kind::Rectangle:      return QStringLiteral("rectangle");
        case Kind::Polygon:        return QStringLiteral("polygon");
        case Kind::Polyline:       return QStringLiteral("polyline");
        case Kind::Spline:         return QStringLiteral("spline");
        case Kind::Ellipse:        return QStringLiteral("ellipse");
        case Kind::Text:           return QStringLiteral("text");
        case Kind::Dimension:      return QStringLiteral("dimension");
        case Kind::Section:        return QStringLiteral("section");
        case Kind::BlockReference: return QStringLiteral("blockReference");
    }
    return QStringLiteral("line");
}

Params buildParamsImpl(const Element& e, const SketchModel* model) {
    switch (e.type) {
        case ElementType::Line:      return buildLine(e);
        case ElementType::Circle:    return buildCircle(e);
        case ElementType::Arc:       return buildArc(e);
        case ElementType::Rectangle: return buildRectangle(e);
        case ElementType::Polygon:   return buildPolygon(e);
        case ElementType::Polyline:  return buildPolyline(e);
        case ElementType::Spline:    return buildSpline(e);
        case ElementType::Ellipse:   return buildEllipse(e);
        case ElementType::Text:
        case ElementType::MText:     return buildText(e, model);
        case ElementType::Dimension: return buildDimension(e, model);
        case ElementType::Hatch:
        case ElementType::Boundary:  return buildSection(e);
        case ElementType::BlockRef:  return buildBlockReference(e, model, 0);
        default: break;
    }
    Params p;
    p.valid = false;
    return p;
}

// ---------------------------------------------------------------------------
// schemaVersion=2：在语义参数之上直接生成折线 / 标签 / 包围盒。
// 渲染端因此完全不需要自行采样曲线或推导文字外框。
// ---------------------------------------------------------------------------
namespace {

Polyline toPolyline(const std::vector<Vec3>& pts, bool closed) {
    Polyline poly;
    poly.points = pts;
    poly.closed = closed;
    return poly;
}

std::vector<Vec3> arrowOutline(const Arrow& a) {
    const double rad = a.dirDeg * kPi / 180.0;
    const double ux = std::cos(rad);
    const double uy = std::sin(rad);
    const double len = a.lengthMm > 0 ? a.lengthMm : 2.5;
    const double halfWidth = (a.widthMm > 0 ? a.widthMm : 0.8) / 2.0;
    const Vec3 base(a.tip.x - ux * len, a.tip.y - uy * len, 0);
    return {
        a.tip,
        Vec3(base.x - uy * halfWidth, base.y + ux * halfWidth, 0),
        Vec3(base.x + uy * halfWidth, base.y - ux * halfWidth, 0),
    };
}

std::vector<Vec3> labelFrame(const Label& l) {
    const double hw = (l.widthMm > 0 ? l.widthMm : 1.0) / 2.0;
    const double hh = (l.heightMm > 0 ? l.heightMm : 1.0) / 2.0;
    const Vec3 local[4] = {
        Vec3(-hw, -hh, 0), Vec3(hw, -hh, 0), Vec3(hw, hh, 0), Vec3(-hw, hh, 0),
    };
    std::vector<Vec3> out;
    out.reserve(4);
    for (const Vec3& v : local) out.push_back(rotateAround(v, l.origin, l.rotationDeg));
    return out;
}

std::vector<Polyline> buildPolylines(const Params& p) {
    std::vector<Polyline> out;
    switch (p.kind) {
        case Kind::Line:
            out.push_back(toPolyline({p.a, p.b}, false));
            break;
        case Kind::Circle:
            out.push_back(toPolyline(sampleCirclePoints(p.center, p.radius), true));
            break;
        case Kind::Arc:
            out.push_back(toPolyline(sampleArcPoints(p.center, p.radius, p.startDeg, p.sweepDeg), false));
            break;
        case Kind::Ellipse:
            out.push_back(toPolyline(sampleEllipsePoints(p.center, p.radiusX, p.radiusY, p.rotationDeg), true));
            break;
        case Kind::Rectangle:
        case Kind::Polygon:
        case Kind::Polyline:
        case Kind::Spline:
            out.push_back(toPolyline(p.points, p.closed));
            break;
        case Kind::Text:
            out.push_back(toPolyline(p.frame, true));
            break;
        case Kind::Dimension:
            for (const auto& s : p.extLines)  out.push_back(toPolyline({s.first, s.second}, false));
            for (const auto& s : p.dimLines)  out.push_back(toPolyline({s.first, s.second}, false));
            out.push_back(toPolyline(p.arcPoly, false));
            for (const Arrow& a : p.arrows) out.push_back(toPolyline(arrowOutline(a), true));
            if (p.hasLabel) out.push_back(toPolyline(labelFrame(p.label), true));
            break;
        case Kind::Section:
            out.push_back(toPolyline(p.points, true));
            for (const auto& h : p.holes) out.push_back(toPolyline(h, true));
            for (const auto& s : p.hatchLines) out.push_back(toPolyline({s.first, s.second}, false));
            break;
        case Kind::BlockReference:
            // children 已在 augment 中递归补齐，直接收集其权威折线。
            for (const Params& child : p.children) {
                for (const Polyline& poly : child.polylines) out.push_back(poly);
            }
            break;
    }
    return out;
}

std::vector<Label> buildLabels(const Params& p) {
    std::vector<Label> out;
    if (p.kind == Kind::Text && !p.text.isEmpty()) {
        Label l;
        l.text = p.text;
        l.origin = p.origin;
        l.rotationDeg = p.rotationDeg;
        l.heightMm = p.heightMm;
        l.widthMm = p.widthMm;
        out.push_back(l);
    } else if (p.kind == Kind::Dimension && p.hasLabel) {
        out.push_back(p.label);
    }
    return out;
}

Bounds boundsOf(const Params& p) {
    Bounds b;
    bool got = false;
    auto grow = [&](const Vec3& v) {
        if (!got) {
            b.minX = b.maxX = v.x;
            b.minY = b.maxY = v.y;
            got = true;
            return;
        }
        b.minX = std::min(b.minX, v.x);
        b.maxX = std::max(b.maxX, v.x);
        b.minY = std::min(b.minY, v.y);
        b.maxY = std::max(b.maxY, v.y);
    };
    // 圆与椭圆使用解析包围盒（比离散点列更精确，也与 PC 的几何范围一致）。
    if (p.kind == Kind::Circle && p.radius > 0) {
        grow(Vec3(p.center.x - p.radius, p.center.y - p.radius, 0));
        grow(Vec3(p.center.x + p.radius, p.center.y + p.radius, 0));
    } else if (p.kind == Kind::Ellipse && p.radiusX > 0 && p.radiusY > 0) {
        const double rad = p.rotationDeg * kPi / 180.0;
        const double c = std::fabs(std::cos(rad));
        const double s = std::fabs(std::sin(rad));
        const double hw = std::sqrt(p.radiusX * p.radiusX * c * c + p.radiusY * p.radiusY * s * s);
        const double hh = std::sqrt(p.radiusX * p.radiusX * s * s + p.radiusY * p.radiusY * c * c);
        grow(Vec3(p.center.x - hw, p.center.y - hh, 0));
        grow(Vec3(p.center.x + hw, p.center.y + hh, 0));
    } else {
        for (const Polyline& poly : p.polylines) {
            for (const Vec3& v : poly.points) grow(v);
        }
    }
    return b;
}

void augment(Params& p) {
    if (!p.valid) return;
    // 块引用：子图元先补齐，父级才能收集到权威折线。
    for (Params& child : p.children) augment(child);
    p.polylines = buildPolylines(p);
    p.labels = buildLabels(p);
    p.bounds = boundsOf(p);
    p.hasBounds = true;
}

} // namespace

Params buildParams(const Element& e, const SketchModel* model) {
    Params p = buildParamsImpl(e, model);
    augment(p);
    return p;
}

// ---------------------------------------------------------------------------
// 参数 → JSON
// ---------------------------------------------------------------------------
namespace {

QJsonObject pointJson(const Vec3& p) {
    QJsonObject o;
    o.insert(QStringLiteral("x"), p.x);
    o.insert(QStringLiteral("y"), p.y);
    return o;
}

QJsonArray pointsJson(const std::vector<Vec3>& pts) {
    QJsonArray a;
    for (const Vec3& p : pts) a.append(pointJson(p));
    return a;
}

QJsonArray pairsJson(const std::vector<std::pair<Vec3, Vec3>>& segs) {
    QJsonArray a;
    for (const auto& s : segs) {
        QJsonArray pair;
        pair.append(pointJson(s.first));
        pair.append(pointJson(s.second));
        a.append(pair);
    }
    return a;
}

} // namespace

QJsonObject toJson(const Params& p) {
    QJsonObject o;
    o.insert(QStringLiteral("kind"), kindName(p.kind));
    o.insert(QStringLiteral("valid"), p.valid);
    if (!p.valid) return o;

    switch (p.kind) {
        case Kind::Line:
            o.insert(QStringLiteral("a"), pointJson(p.a));
            o.insert(QStringLiteral("b"), pointJson(p.b));
            break;
        case Kind::Circle:
            o.insert(QStringLiteral("center"), pointJson(p.center));
            o.insert(QStringLiteral("radius"), p.radius);
            break;
        case Kind::Arc:
            o.insert(QStringLiteral("center"), pointJson(p.center));
            o.insert(QStringLiteral("radius"), p.radius);
            o.insert(QStringLiteral("startDeg"), p.startDeg);
            o.insert(QStringLiteral("sweepDeg"), p.sweepDeg);
            break;
        case Kind::Ellipse:
            o.insert(QStringLiteral("center"), pointJson(p.center));
            o.insert(QStringLiteral("radiusX"), p.radiusX);
            o.insert(QStringLiteral("radiusY"), p.radiusY);
            o.insert(QStringLiteral("rotationDeg"), p.rotationDeg);
            break;
        case Kind::Rectangle:
        case Kind::Polygon:
        case Kind::Polyline:
        case Kind::Spline:
            o.insert(QStringLiteral("points"), pointsJson(p.points));
            o.insert(QStringLiteral("closed"), p.closed);
            break;
        case Kind::Text:
            o.insert(QStringLiteral("text"), p.text);
            o.insert(QStringLiteral("origin"), pointJson(p.origin));
            o.insert(QStringLiteral("rotationDeg"), p.rotationDeg);
            o.insert(QStringLiteral("heightMm"), p.heightMm);
            o.insert(QStringLiteral("widthMm"), p.widthMm);
            o.insert(QStringLiteral("frame"), pointsJson(p.frame));
            break;
        case Kind::Dimension: {
            o.insert(QStringLiteral("extLines"), pairsJson(p.extLines));
            o.insert(QStringLiteral("dimLines"), pairsJson(p.dimLines));
            o.insert(QStringLiteral("arcPoly"), pointsJson(p.arcPoly));
            QJsonArray arrows;
            for (const Arrow& a : p.arrows) {
                QJsonObject ao;
                ao.insert(QStringLiteral("tip"), pointJson(a.tip));
                ao.insert(QStringLiteral("dirDeg"), a.dirDeg);
                ao.insert(QStringLiteral("lengthMm"), a.lengthMm);
                ao.insert(QStringLiteral("widthMm"), a.widthMm);
                arrows.append(ao);
            }
            o.insert(QStringLiteral("arrows"), arrows);
            o.insert(QStringLiteral("hasLabel"), p.hasLabel);
            if (p.hasLabel) {
                QJsonObject lo;
                lo.insert(QStringLiteral("text"), p.label.text);
                lo.insert(QStringLiteral("origin"), pointJson(p.label.origin));
                lo.insert(QStringLiteral("rotationDeg"), p.label.rotationDeg);
                lo.insert(QStringLiteral("heightMm"), p.label.heightMm);
                lo.insert(QStringLiteral("widthMm"), p.label.widthMm);
                o.insert(QStringLiteral("label"), lo);
            }
            break;
        }
        case Kind::Section: {
            o.insert(QStringLiteral("points"), pointsJson(p.points));
            o.insert(QStringLiteral("closed"), true);
            QJsonArray holes;
            for (const std::vector<Vec3>& h : p.holes) holes.append(pointsJson(h));
            o.insert(QStringLiteral("holes"), holes);
            o.insert(QStringLiteral("hatchLines"), pairsJson(p.hatchLines));
            break;
        }
        case Kind::BlockReference: {
            QJsonArray children;
            for (const Params& c : p.children) children.append(toJson(c));
            o.insert(QStringLiteral("children"), children);
            break;
        }
    }

    // schemaVersion=2：服务端直接产出的权威折线 / 标签 / 世界包围盒。
    QJsonArray polyArray;
    for (const Polyline& poly : p.polylines) {
        QJsonObject po;
        po.insert(QStringLiteral("points"), pointsJson(poly.points));
        po.insert(QStringLiteral("closed"), poly.closed);
        polyArray.append(po);
    }
    o.insert(QStringLiteral("polylines"), polyArray);

    QJsonArray labelArray;
    for (const Label& l : p.labels) {
        QJsonObject lo;
        lo.insert(QStringLiteral("text"), l.text);
        lo.insert(QStringLiteral("origin"), pointJson(l.origin));
        lo.insert(QStringLiteral("rotationDeg"), l.rotationDeg);
        lo.insert(QStringLiteral("heightMm"), l.heightMm);
        lo.insert(QStringLiteral("widthMm"), l.widthMm);
        labelArray.append(lo);
    }
    o.insert(QStringLiteral("labels"), labelArray);

    if (p.hasBounds) {
        QJsonObject bo;
        bo.insert(QStringLiteral("minX"), p.bounds.minX);
        bo.insert(QStringLiteral("minY"), p.bounds.minY);
        bo.insert(QStringLiteral("maxX"), p.bounds.maxX);
        bo.insert(QStringLiteral("maxY"), p.bounds.maxY);
        o.insert(QStringLiteral("bounds"), bo);
    }
    return o;
}

} // namespace render
} // namespace SketchCAD
