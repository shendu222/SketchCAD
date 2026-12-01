#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

#include "CoreEngineAdapter.h"

class CommandGateway {
public:
    CommandGateway(const QString& catalogPath, ICoreEngineAdapter& adapter);

    bool loadCatalog(QString* error = nullptr);
    QStringList commandNames() const;
    bool isKnownCommand(const QString& commandLine) const;
    bool isDangerous(const QString& commandLine) const;
    CommandExecutionResult execute(const QString& commandLine, bool confirmed = false);

    static QString commandName(const QString& commandLine);

private:
    QString catalogPath_;
    ICoreEngineAdapter& adapter_;
    QSet<QString> knownCommands_;
    QSet<QString> dangerousCommands_;
};
