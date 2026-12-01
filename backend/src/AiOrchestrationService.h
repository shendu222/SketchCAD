#pragma once

#include <QString>

#include "CommandGateway.h"
#include "CoreEngineAdapter.h"

class IAiProvider {
public:
    virtual ~IAiProvider() = default;
    virtual QString complete(const QString& prompt) = 0;
};

class MockAiProvider final : public IAiProvider {
public:
    QString complete(const QString& prompt) override;
};

struct AiOrchestrationResult {
    bool ok = false;
    QString source;
    QString commandLine;
    QString errorCode;
    QString message;
    CommandExecutionResult execution;
};

class AiOrchestrationService {
public:
    AiOrchestrationService(CommandGateway& gateway, IAiProvider& provider);

    // 只做三形态归一，不执行命令（Web 统一命令入口使用）。
    AiOrchestrationResult resolve(const QString& prompt);
    AiOrchestrationResult run(const QString& prompt, bool confirmed = false);

private:
    CommandGateway& gateway_;
    IAiProvider& provider_;
};
