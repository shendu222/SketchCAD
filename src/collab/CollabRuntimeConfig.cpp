#include "CollabRuntimeConfig.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>
#include <QDir>
#include <QFileInfo>
#include <cstdlib>
#include <regex>

namespace sketchcad {
namespace collab {

std::string CollabRuntimeConfigLoader::resolve(const std::string& value) {
    static const std::regex pattern(R"(\$\{([A-Z0-9_]+)\})");
    std::string result = value;
    std::smatch match;
    while (std::regex_search(result, match, pattern)) {
        const char* env = std::getenv(match[1].str().c_str());
        const std::string replacement = env ? env : "";
        result.replace(match.position(), match.length(), replacement);
    }
    return result;
}

CollabRuntimeConfig CollabRuntimeConfigLoader::load(const std::string& path) {
    CollabRuntimeConfig config;
    QFile file(QString::fromStdString(path));
    if (!file.open(QIODevice::ReadOnly)) {
        return config;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return config;
    }

    const QJsonObject object = document.object();
    config.enabled = object.value("enabled").toBool(false);
    config.mode = object.value("mode").toString("disabled").toStdString();
    config.apiBaseUrl = resolve(object.value("apiBaseUrl").toString().toStdString());
    config.username = resolve(object.value("username").toString().toStdString());
    config.password = resolve(object.value("password").toString().toStdString());
    config.clientId = resolve(object.value("clientId").toString().toStdString());
    config.drawingId = resolve(object.value("drawingId").toString().toStdString());
    config.sessionId = resolve(object.value("sessionId").toString().toStdString());
    config.timeoutMs = static_cast<int32_t>(object.value("timeoutMs").toInt(5000));
    return config;
}

bool CollabRuntimeConfigLoader::save(const std::string& path,
                                     const CollabRuntimeConfig& config) {
    const QString qpath = QString::fromStdString(path);
    const QFileInfo info(qpath);
    if (!info.absoluteDir().exists())
        info.absoluteDir().mkpath(info.absolutePath());
    QJsonObject o;
    o[QStringLiteral("schemaVersion")] = 1;
    o[QStringLiteral("enabled")]  = config.enabled;
    o[QStringLiteral("mode")]     = QString::fromStdString(config.mode);
    o[QStringLiteral("apiBaseUrl")] = QString::fromStdString(config.apiBaseUrl);
    o[QStringLiteral("username")] = QString::fromStdString(config.username);
    o[QStringLiteral("password")] = QString::fromStdString(config.password);
    o[QStringLiteral("clientId")] = QString::fromStdString(config.clientId);
    o[QStringLiteral("drawingId")] = QString::fromStdString(config.drawingId);
    o[QStringLiteral("sessionId")] = QString::fromStdString(config.sessionId);
    o[QStringLiteral("timeoutMs")] = config.timeoutMs;
    QSaveFile f(qpath);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

}  // namespace collab
}  // namespace sketchcad
