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
};

/// 直接调用 PC 核心 CommandInterpreter 的后端适配器。
/// 命令语义、图元类型与几何均由 sketchcad_core 产生，本类只做 JSON 投影。
class CoreEngineAdapter final : public ICoreEngineAdapter {
public:
    CoreEngineAdapter();
    ~CoreEngineAdapter() override;

    CommandExecutionResult execute(const QString& commandLine) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
