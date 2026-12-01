#pragma once

#include <QJsonObject>
#include <QString>
#include <memory>

struct CommandExecutionResult {
    bool ok = false;
    QString commandLine;
    QJsonObject geometry;
    QString errorCode;
    QString message;
};

class ICoreEngineAdapter {
public:
    virtual ~ICoreEngineAdapter() = default;
    virtual CommandExecutionResult execute(const QString& commandLine) = 0;
    // 坐标语义唯一入口：透传 PC SketchModel::parsePointToWorld，
    // 供 Web 命令行把 x,y / @dx,dy / d<a / @d<a 注入交互状态机。
    virtual QJsonObject parsePoint(const QString&, double, double) {
        return QJsonObject{{QStringLiteral("ok"), false},
                           {QStringLiteral("errorCode"), QStringLiteral("INVALID_POINT")}};
    }
};

/// 直接调用 PC 核心 CommandInterpreter 的后端适配器。
/// 命令语义、图元类型与几何均由 sketchcad_core 产生，本类只做 JSON 投影。
class CoreEngineAdapter final : public ICoreEngineAdapter {
public:
    CoreEngineAdapter();
    ~CoreEngineAdapter() override;

    CommandExecutionResult execute(const QString& commandLine) override;
    QJsonObject parsePoint(const QString& text, double baseX, double baseY) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
