#include "CommandGateway.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
QString extractCatalogCommandName(const QJsonObject& item) {
    const QString key = item.value("key").toString();
    if (!key.isEmpty()) {
        return key;
    }
    const QJsonArray parameters = item.value("parameters").toArray();
    for (const QJsonValue& parameter : parameters) {
        const QJsonObject object = parameter.toObject();
        if (object.value("name").toString() == "name") {
            return object.value("value").toString();
        }
    }
    return QString();
}
}  // namespace

CommandGateway::CommandGateway(const QString& catalogPath, ICoreEngineAdapter& adapter)
    : catalogPath_(catalogPath), adapter_(adapter) {
    dangerousCommands_.insert("delete");
    dangerousCommands_.insert("clear");
    dangerousCommands_.insert("purge");
    dangerousCommands_.insert("drop");
    dangerousCommands_.insert("overwrite");
}

bool CommandGateway::loadCatalog(QString* error) {
    QFile file(catalogPath_);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QString("cannot open command catalog: %1").arg(catalogPath_);
        }
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = QString("invalid command catalog JSON: %1")
                         .arg(parseError.errorString());
        }
        return false;
    }

    knownCommands_.clear();
    const QJsonArray commands = document.object().value("commands").toArray();
    for (const QJsonValue& value : commands) {
        const QString name = extractCatalogCommandName(value.toObject());
        if (!name.isEmpty()) {
            knownCommands_.insert(name);
        }
    }
    return true;
}

QStringList CommandGateway::commandNames() const {
    return QStringList(knownCommands_.values());
}

QString CommandGateway::commandName(const QString& commandLine) {
    const QString trimmed = commandLine.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    return trimmed.split(' ', Qt::SkipEmptyParts).first();
}

bool CommandGateway::isKnownCommand(const QString& commandLine) const {
    return knownCommands_.contains(commandName(commandLine));
}

bool CommandGateway::isDangerous(const QString& commandLine) const {
    return dangerousCommands_.contains(commandName(commandLine));
}

CommandExecutionResult CommandGateway::execute(const QString& commandLine, bool confirmed) {
    CommandExecutionResult result;
    result.commandLine = commandLine;

    const QString name = commandName(commandLine);
    if (name.isEmpty()) {
        result.errorCode = "INVALID_COMMAND";
        result.message = "empty command";
        return result;
    }
    if (!knownCommands_.contains(name)) {
        result.errorCode = "UNKNOWN_COMMAND";
        result.message = QString("command not registered: %1").arg(name);
        return result;
    }
    if (dangerousCommands_.contains(name) && !confirmed) {
        result.errorCode = "CONFIRMATION_REQUIRED";
        result.message = QString("dangerous command requires confirmation: %1").arg(name);
        return result;
    }
    return adapter_.execute(commandLine);
}
