#include "AiOrchestrationService.h"

#include <QJsonDocument>
#include <QJsonObject>

QString MockAiProvider::complete(const QString& prompt) {
    if (prompt.contains("tool")) {
        return QStringLiteral(
            "{\"tool\":\"runSketchCommand\","
            "\"arguments\":{\"line\":\"stdpart T形槽用螺栓 M10X100\"}}");
    }
    if (prompt.contains("json")) {
        return QStringLiteral("{\"command\":\"line 0,0 10,0\"}");
    }
    return QStringLiteral("stdpart T形槽用螺栓 M10X100");
}

AiOrchestrationService::AiOrchestrationService(CommandGateway& gateway,
                                               IAiProvider& provider)
    : gateway_(gateway), provider_(provider) {}

AiOrchestrationResult AiOrchestrationService::resolve(const QString& prompt) {
    AiOrchestrationResult result;
    const QString response = provider_.complete(prompt).trimmed();

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(response.toUtf8(), &parseError);
    if (parseError.error == QJsonParseError::NoError && document.isObject()) {
        const QJsonObject object = document.object();
        if (object.value("tool").toString() == "runSketchCommand") {
            result.source = "tool_call";
            result.commandLine = object.value("arguments").toObject()
                                     .value("line").toString();
        } else if (!object.value("command").toString().isEmpty()) {
            result.source = "structured_json";
            result.commandLine = object.value("command").toString();
        } else {
            result.errorCode = "AI_UNSUPPORTED_SHAPE";
            result.message = "AI response has no runnable command";
            return result;
        }
    } else {
        result.source = "bare_command";
        result.commandLine = response;
    }

    result.ok = !result.commandLine.isEmpty();
    if (!result.ok) {
        result.errorCode = "AI_UNSUPPORTED_SHAPE";
        result.message = "AI response has no runnable command";
    }
    return result;
}

AiOrchestrationResult AiOrchestrationService::run(const QString& prompt, bool confirmed) {
    AiOrchestrationResult result = resolve(prompt);
    if (!result.ok) return result;
    result.execution = gateway_.execute(result.commandLine, confirmed);
    result.ok = result.execution.ok;
    result.errorCode = result.execution.errorCode;
    result.message = result.execution.message;
    return result;
}
