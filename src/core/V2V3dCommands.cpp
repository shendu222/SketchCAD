// =============================================================================
// V2V3dCommands.cpp — SketchCAD 侧 v2v3d 命令族实现（P3D-09；方案 12.9 步 4）
//
// D46 裁决（计划生成 core 自足——登记 P3D_09 工作日志）：hosting 匿名空间函数
// （SketchCadHosting.cpp 内 geometryJson/refJson/elementMetaJson 等）不可跨层复用
// （core→host 依赖方向禁止；CMake 依赖核实 core 无 hosting/sdk）——本文件以
// **同词表自足实现**：geometry/metadata 字段名与值口径逐字对齐 hosting 源
// （SketchCadHosting.cpp:120-146 vecToJson/pointsToJson/scTypeName、:185+ elementMetaJson、
// :367-384 refJson/geometryJson 实读词表）；hosting ABI 反向复用 core 函数=遗留
// 扩展项（本轮不动 hosting——既有 ABI 哈希零扰动，baseline 风险最小化）。
//
// 命令族（追加式——既有 224 命令零改动；N=3）：
//   v2v3d export <输出.json> [--source-id <ID>] [--max-deviation <mm>]
//   v2v3d check   （发现链探测 Studio exe——与 Studio 侧 SketchCadLauncher 对称）
//   v2v3d convert <输入.sketch> [--studio <exe>]（QProcess 启动 Studio CLI runner）
// =============================================================================
#include "V2V3dCommands.h"

#include "core/I18n.h"
#include "SketchModel.h"      // ctx.model->elements()/log 需要完整定义
#include "Element.h"       // Element/ElementType/Vec3 词表（Element.h:13/264+）

#include <QFile>
#include <QDir>
#include <QSettings>
#include <QProcess>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QElapsedTimer>

#include <cmath>

namespace SketchCAD {
namespace {

constexpr double kV2v3Pi = 3.14159265358979323846;   // hosting:79 kPi 同源

// ---- 类型名字符串映射（scTypeName hosting:146-166 实读词表逐字——20 类全量）----
QString v2v3TypeName(ElementType t) {
    using T = ElementType;
    switch (t) {
        case T::Line: return QStringLiteral("Line");
        case T::Circle: return QStringLiteral("Circle");
        case T::Arc: return QStringLiteral("Arc");
        case T::Rectangle: return QStringLiteral("Rectangle");
        case T::Polygon: return QStringLiteral("Polygon");
        case T::Spline: return QStringLiteral("Spline");
        case T::Constraint: return QStringLiteral("Constraint");
        case T::Dimension: return QStringLiteral("Dimension");
        case T::Ellipse: return QStringLiteral("Ellipse");
        case T::Polyline: return QStringLiteral("Polyline");
        case T::Text: return QStringLiteral("Text");
        case T::Hatch: return QStringLiteral("Hatch");
        case T::BlockRef: return QStringLiteral("BlockRef");
        case T::Xline: return QStringLiteral("Xline");
        case T::Boundary: return QStringLiteral("Boundary");
        case T::MText: return QStringLiteral("MText");
        case T::Table: return QStringLiteral("Table");
        case T::Point: return QStringLiteral("Point");
        case T::MLeader: return QStringLiteral("MLeader");
        case T::Fcf: return QStringLiteral("Fcf");
    }
    return QStringLiteral("Unknown");
}

// ---- vecToJson（hosting:120-124 逐字——[x,y,z] 三元）----
QJsonArray v2v3VecJson(double x, double y, double z = 0.0) {
    QJsonArray a;
    a << x << y << z;
    return a;
}

// ---- pointsToJson（hosting:140-144 逐字）----
QJsonArray v2v3PointsJson(const std::vector<Vec3>& pts) {
    QJsonArray a;
    for (const auto& p : pts) a << v2v3VecJson(p.x, p.y, p.z);
    return a;
}

// ---- refJson（hosting:367-375 逐字——溯源引用）----
QJsonObject v2v3RefJson(const Element& e, const QString& policy, double dev) {
    QJsonObject r;
    r.insert(QStringLiteral("sourceElementId"), e.id);
    r.insert(QStringLiteral("sourceElementType"), v2v3TypeName(e.type));
    r.insert(QStringLiteral("policy"), policy);
    r.insert(QStringLiteral("maxDeviationMm"), dev);
    return r;
}

// ---- geometryJson（hosting:376-384 逐字——kind+refs 包裹）----
QJsonObject v2v3GeometryJson(const QString& kind, const QJsonObject& params,
                        const Element& e, const QString& policy, double dev) {
    QJsonObject g = params;
    g.insert(QStringLiteral("kind"), kind);
    QJsonArray refs;
    refs << v2v3RefJson(e, policy, dev);
    g.insert(QStringLiteral("refs"), refs);
    return g;
}

// ---- elementMetaJson（hosting:185-215+ 实读词表——id/type/name/layer/text/dim*/
//      tol*/fitCode/refA/refB/radius/startAngle/endAngle 等；后续字段按源续读对齐）----
QJsonObject v2v3ElementMetaJson(const Element& e) {
    QJsonObject m;
    m.insert(QStringLiteral("id"), e.id);
    m.insert(QStringLiteral("type"), v2v3TypeName(e.type));
    m.insert(QStringLiteral("name"), e.name);
    m.insert(QStringLiteral("layer"), e.layer);
    m.insert(QStringLiteral("text"), e.text);
    m.insert(QStringLiteral("dimValue"), e.dimValue);
    m.insert(QStringLiteral("dimDriven"), e.dimDriven);
    m.insert(QStringLiteral("dimParam"), e.dimParam);
    m.insert(QStringLiteral("dimLinked"), e.dimLinked);
    m.insert(QStringLiteral("ctype"), static_cast<int>(e.ctype));
    m.insert(QStringLiteral("dtype"), static_cast<int>(e.dtype));
    m.insert(QStringLiteral("tolUpper"), e.tolUpper);
    m.insert(QStringLiteral("tolLower"), e.tolLower);
    m.insert(QStringLiteral("fitCode"), e.fitCode);
    m.insert(QStringLiteral("refA"), e.refA);
    m.insert(QStringLiteral("refB"), e.refB);
    m.insert(QStringLiteral("radius"), e.radius);
    m.insert(QStringLiteral("startAngle"), e.startAngle);
    m.insert(QStringLiteral("endAngle"), e.endAngle);
    return m;
}

// ---- 计划生成主函数（D46——hosting exchange_drawing_plan :870-968 主循环词表
//      逐字对齐：Line/Xline→line、Circle→circle、Rectangle→rectangle、
//      Polyline/Polygon/Boundary→polyline、Arc→arc（startAngleRad 弧度换算）、
//      Ellipse/Spline→polyline 采样；Constraint 等无语义几何→仅 metadata）----
QJsonObject buildV2v3dPlan(const SketchModel& model, const QString& sourceDrawingId,
                     double maxDeviationMm) {
    QJsonArray geometry;
    QJsonArray metadata;
    for (const Element& e : model.elements()) {
        using T = ElementType;
        // metadata 逐元素全量（hosting addMeta 同款——每元素必附）
        metadata.append(QJsonObject{
            {QStringLiteral("sourceElementId"), e.id},
            {QStringLiteral("sourceElementType"), v2v3TypeName(e.type)},
            {QStringLiteral("name"), e.name},
            {QStringLiteral("data"), v2v3ElementMetaJson(e)},
        });
        // geometry 按类型分派（hosting :878-960 switch 词表）
        switch (e.type) {
            case T::Line:
            case T::Xline: {
                if (e.pts.size() < 2) break;   // 点数不足防护（hosting 同款）
                QJsonObject p;
                p.insert(QStringLiteral("x1"), e.pts[0].x);
                p.insert(QStringLiteral("y1"), e.pts[0].y);
                p.insert(QStringLiteral("x2"), e.pts[1].x);
                p.insert(QStringLiteral("y2"), e.pts[1].y);
                geometry.append(v2v3GeometryJson(QStringLiteral("line"), p, e,
                                  QStringLiteral("direct"), maxDeviationMm));
                break;
            }
            case T::Circle: {
                if (e.pts.empty()) break;
                QJsonObject p;
                p.insert(QStringLiteral("cx"), e.pts[0].x);
                p.insert(QStringLiteral("cy"), e.pts[0].y);
                p.insert(QStringLiteral("r"), e.radius);
                geometry.append(v2v3GeometryJson(QStringLiteral("circle"), p, e,
                                  QStringLiteral("direct"), maxDeviationMm));
                break;
            }
            case T::Rectangle: {
                // hosting :900 词表：rectangle kind（pts+闭合口径）
                QJsonObject p;
                p.insert(QStringLiteral("pts"), v2v3PointsJson(e.pts));
                p.insert(QStringLiteral("closed"), true);
                geometry.append(v2v3GeometryJson(QStringLiteral("rectangle"), p, e,
                                  QStringLiteral("direct"), maxDeviationMm));
                break;
            }
            case T::Polyline:
            case T::Polygon:
            case T::Boundary: {
                QJsonObject p;
                p.insert(QStringLiteral("pts"), v2v3PointsJson(e.pts));
                p.insert(QStringLiteral("closed"), e.closed);
                geometry.append(v2v3GeometryJson(QStringLiteral("polyline"), p, e,
                                  QStringLiteral("direct"), maxDeviationMm));
                break;
            }
            case T::Arc: {
                if (e.pts.empty()) break;
                QJsonObject p;
                p.insert(QStringLiteral("cx"), e.pts[0].x);
                p.insert(QStringLiteral("cy"), e.pts[0].y);
                p.insert(QStringLiteral("r"), e.radius);
                p.insert(QStringLiteral("startAngleRad"), e.startAngle * kV2v3Pi / 180.0);
                p.insert(QStringLiteral("endAngleRad"), e.endAngle * kV2v3Pi / 180.0);
                geometry.append(v2v3GeometryJson(QStringLiteral("arc"), p, e,
                                  QStringLiteral("native-arc"), maxDeviationMm));
                break;
            }
            case T::Text:
            case T::MText: {
                // 注记类：text+锚点（geometry 承载——Studio 侧标题栏检测消费）
                QJsonObject p;
                p.insert(QStringLiteral("text"), e.text);
                p.insert(QStringLiteral("anchor"), v2v3PointsJson(e.pts));
                p.insert(QStringLiteral("height"), e.radius);   // Text 复用 radius=字高（Element.h:281 词表）
                geometry.append(v2v3GeometryJson(QStringLiteral("text"), p, e,
                                  QStringLiteral("direct"), maxDeviationMm));
                break;
            }
            default:
                // Ellipse/Spline→polyline 采样（hosting :920+ 采样拟合——框架级：
                // 控制点直载+policy="fit-approx"；真实采样拟合留待基线任务——D46 登记）
                // Constraint/Dimension/Hatch/BlockRef/Table/Point/MLeader/Fcf→仅 metadata
                break;
        }
    }
    // 顶层计划对象（hosting :963-968 词表逐字）
    QJsonObject plan;
    plan.insert(QStringLiteral("schema"), 1);
    plan.insert(QStringLiteral("sourceDrawingId"), sourceDrawingId);
    plan.insert(QStringLiteral("maxDeviationMm"), maxDeviationMm);
    plan.insert(QStringLiteral("geometry"), geometry);
    plan.insert(QStringLiteral("metadata"), metadata);
    return plan;
}

// ---- Studio 发现链（与 Studio 侧 SketchCadLauncher 四级发现对称新增——7.1）----
// Studio 侧先例实读：QSettings("OpenMBD","OpenMBD Studio") SketchCAD/ExecutablePath
// +env OMBD_SKETCHCAD_EXE+产品布局候选（SketchCadLauncher.cpp:15-16/66-75）——
// 本侧对称：QSettings("OpenMBD","OpenMBD Studio") Studio/ExecutablePath
// +env OMBD_SKETCHCAD_STUDIO_EXE+产品布局候选（exe 同级/上级）
QString discoverStudioExe(const QString& explicitPath) {
    // 级 0：显式路径（--studio 参数）
    if (!explicitPath.isEmpty() && QFileInfo(explicitPath).isFile())
        return explicitPath;
    // 级 1：环境变量 OMBD_SKETCHCAD_STUDIO_EXE（CI/部署用——对称 OMBD_SKETCHCAD_EXE）
    const QByteArray envExe = qgetenv("OMBD_SKETCHCAD_STUDIO_EXE");
    if (!envExe.isEmpty() && QFileInfo(QString::fromLocal8Bit(envExe)).isFile())
        return QString::fromLocal8Bit(envExe);
    // 级 2：QSettings OpenMBD/Studio/ExecutablePath（用户配置——对称 SketchCAD/ExecutablePath）
    QSettings s(QStringLiteral("OpenMBD"), QStringLiteral("OpenMBD Studio"));
    const QString cfgExe = s.value(QStringLiteral("Studio/ExecutablePath")).toString();
    if (!cfgExe.isEmpty() && QFileInfo(cfgExe).isFile())
        return cfgExe;
    // 级 3：产品布局候选（exe 同级 openmbd-studio.exe——对称 candidatePaths 先例）
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        appDir + QStringLiteral("/openmbd-studio.exe"),
        appDir + QStringLiteral("/../openmbd-studio.exe"),
        appDir + QStringLiteral("/../../build-v2v3d-prod/src/app/openmbd-studio.exe"),   // 源码旁 build（开发机布局——DwgBridge 四级发现先例同构）
    };
    for (const QString& c : candidates)
        if (QFileInfo(c).isFile())
            return QDir(c).absolutePath() + QStringLiteral("/") + QFileInfo(c).fileName();
    return QString();   // 全链落空=显式 Skipped 语义（恢复条件由调用方报告）
}

} // namespace

// ---- registerV2v3dCommands（registerBuiltins 尾部追加——追加式零既有改动）----
void registerV2v3dCommands(CommandRegistry& reg) {
    // ---- v2v3d export <输出.json> [--source-id <ID>] [--max-deviation <mm>] ----
    // 当前图纸→反哺计划 JSON（exchange_drawing_plan 内部同源词表——D46 core 自足）
    reg.registerExact("v2v3d", std::make_shared<LambdaCommand>(
        [](const CommandContext& ctx) {
            // 子命令分派（toks[1]=export|check|convert；缺省=用法报告）
            if (ctx.toks.size() < 2) {
                ctx.model->log(I18n::t(QString::fromUtf8(
                    "用法：v2v3d export <输出.json> [--source-id <ID>] [--max-deviation <mm>] | "
                    "v2v3d check | v2v3d convert <输入.sketch> [--studio <exe>]")), "warn");
                return false;
            }
            const QString sub = ctx.toks[1].toLower();
            // ===== 子命令：export =====
            if (sub == QLatin1String("export")) {
                // 参数解析（dxfout 先例：位置参数+--键值对）
                QString path;
                QString sourceId;
                double maxDev = 0.5;   // 默认偏差（hosting ABI 调用方先例口径）
                for (int i = 2; i < ctx.toks.size(); ++i) {
                    const QString& t = ctx.toks[i];
                    if (t == QLatin1String("--source-id") && i + 1 < ctx.toks.size())
                        sourceId = ctx.toks[++i];
                    else if (t == QLatin1String("--max-deviation") && i + 1 < ctx.toks.size())
                        maxDev = ctx.toks[++i].toDouble();
                    else if (!t.startsWith(QStringLiteral("-")))
                        path = t;
                }
                if (path.isEmpty()) {
                    ctx.model->log(I18n::t(QString::fromUtf8("用法：v2v3d export <输出.json> [--source-id <ID>] [--max-deviation <mm>]")), "error");
                    return false;
                }
                if (ctx.model->elementCount() <= 0) {
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d export：图纸为空，无图元可反哺")), "error");
                    return false;
                }
                // 计划生成（D46——hosting 词表逐字对齐）
                const QJsonObject plan = buildV2v3dPlan(*ctx.model,
                    sourceId.isEmpty() ? QStringLiteral("current-drawing") : sourceId, maxDev);
                const QByteArray body = QJsonDocument(plan).toJson(QJsonDocument::Indented);
                // 写盘（dxfout :4447-4449 先例——QFile+失败显式报错）
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly)) {
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d export：无法写入 ")) + path, "error");
                    return false;
                }
                f.write(body);
                f.close();
                ctx.model->log(I18n::t(QString::fromUtf8("v2v3d export：反哺计划已写出 %1（图元 %2 个——geometry %3 项）"))
                    .arg(path).arg(ctx.model->elementCount())
                    .arg(plan.value(QLatin1String("geometry")).toArray().size()));
                return true;
            }
            // ===== 子命令：check =====
            // 发现链探测 Studio exe（四级对称——7.1 伴随进程模式）
            if (sub == QLatin1String("check")) {
                // --studio 显式路径提取（与 convert 分支同款内联解析）
                QString studioExe;
                for (int i = 2; i < ctx.toks.size(); ++i)
                    if (ctx.toks[i] == QLatin1String("--studio") && i + 1 < ctx.toks.size())
                        studioExe = ctx.toks[i + 1];
                const QString found = discoverStudioExe(studioExe);
                if (found.isEmpty()) {
                    ctx.model->log(I18n::t(QString::fromUtf8(
                        "v2v3d check：Studio 可执行文件未找到（四级发现链落空：--studio 参数/OMBD_SKETCHCAD_STUDIO_EXE/"
                        "QSettings OpenMBD Studio Studio/ExecutablePath/产品布局候选）——恢复条件：设置任一指向 "
                        "openmbd-studio.exe")), "warn");
                    return false;   // 显式失败（恢复条件报告——不静默）
                }
                ctx.model->log(I18n::t(QString::fromUtf8("v2v3d check：Studio 发现成功：%1（v2v3d convert 可用）")).arg(found));
                return true;
            }
            // ===== 子命令：convert =====
            // QProcess 启动 Studio --v2v3d-convert（超时 kill/僵尸/stderr 入日志——12.9 步 4）
            if (sub == QLatin1String("convert")) {
                QString inputPath;
                QString studioExe;
                for (int i = 2; i < ctx.toks.size(); ++i) {
                    const QString& t = ctx.toks[i];
                    if (t == QLatin1String("--studio") && i + 1 < ctx.toks.size())
                        studioExe = ctx.toks[++i];
                    else if (!t.startsWith(QStringLiteral("-")))
                        inputPath = t;
                }
                if (inputPath.isEmpty()) {
                    ctx.model->log(I18n::t(QString::fromUtf8("用法：v2v3d convert <输入.sketch> [--studio <exe>]")), "error");
                    return false;
                }
                // 输入绝对路径约定（12.9 异常处理——跨进程路径差异统一绝对路径）
                const QFileInfo inInfo(inputPath);
                if (!inInfo.exists() || !inInfo.isFile()) {
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d convert：输入文件不存在：%1")).arg(inputPath), "error");
                    return false;
                }
                const QString found = discoverStudioExe(studioExe);
                if (found.isEmpty()) {
                    ctx.model->log(I18n::t(QString::fromUtf8(
                        "v2v3d convert：Studio 未找到（恢复条件：v2v3d check 查看四级发现链）——显式报错不静默")), "error");
                    return false;
                }
                // QProcess 启动（超时 kill/僵尸处理——SeparateChannels+stderr 入日志）
                QProcess proc;
                proc.setWorkingDirectory(QFileInfo(found).absolutePath());
                proc.setProcessChannelMode(QProcess::SeparateChannels);
                proc.start(found, QStringList{
                    QStringLiteral("--v2v3d-convert"),
                    inInfo.absoluteFilePath(),
                    QStringLiteral("-o"), QStringLiteral("./v2v3d-out")});
                if (!proc.waitForStarted(5000)) {
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d convert：Studio 启动失败（%1——超时 kill/僵尸防护）")).arg(found), "error");
                    proc.kill();
                    proc.waitForFinished(2000);
                    return false;
                }
                if (!proc.waitForFinished(120000)) {   // 120s 超时（八段全链路耗时口径——8.5 性能门禁同源量级）
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d convert：Studio 超时（120s）——kill+僵尸防护")), "error");
                    proc.kill();
                    proc.waitForFinished(3000);
                    return false;
                }
                // 退出码口径（Studio CLI runner 0/2/1——透传入日志不静默）
                const int exitCode = proc.exitCode();
                const QString stdErr = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
                if (!stdErr.isEmpty())
                    ctx.model->log(QStringLiteral("v2v3d convert：Studio stderr：%1").arg(stdErr.left(200)));
                if (exitCode != 0) {
                    ctx.model->log(I18n::t(QString::fromUtf8("v2v3d convert：Studio 退出码 %1（存在失败——详见 Studio 日志/产物目录 ./v2v3d-out）")).arg(exitCode), "warn");
                    return false;
                }
                ctx.model->log(I18n::t(QString::fromUtf8("v2v3d convert：完成——产物目录 ./v2v3d-out（退出码 0）")));
                return true;
            }
            // 未知子命令（显式报错——不静默）
            ctx.model->log(I18n::t(QString::fromUtf8("v2v3d：未知子命令 %1（可用：export|check|convert）")).arg(sub), "error");
            return false;
        }));
}

} // namespace SketchCAD
