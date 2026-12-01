#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

class StdPartTemplateService {
public:
    bool load(const QString& catalogPath, QString* error = nullptr);

    QString version() const;
    int categoryCount() const;
    QJsonArray categories() const;
    QJsonObject describe(const QString& type, const QString& specification) const;

private:
    QByteArray raw_;
    QJsonObject catalog_;
    QString version_;
};
