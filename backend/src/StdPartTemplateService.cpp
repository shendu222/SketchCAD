#include "StdPartTemplateService.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>

bool StdPartTemplateService::load(const QString& catalogPath, QString* error) {
    QFile file(catalogPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QString("cannot open stdpart catalog: %1").arg(catalogPath);
        }
        return false;
    }

    raw_ = file.readAll();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(raw_, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = QString("invalid stdpart catalog JSON: %1")
                         .arg(parseError.errorString());
        }
        return false;
    }

    catalog_ = document.object();
    version_ = QString(QCryptographicHash::hash(raw_, QCryptographicHash::Sha256).toHex())
                   .left(16);
    return true;
}

QString StdPartTemplateService::version() const {
    return version_;
}

int StdPartTemplateService::categoryCount() const {
    return catalog_.value("categories").toArray().size();
}

QJsonArray StdPartTemplateService::categories() const {
    return catalog_.value("categories").toArray();
}

QJsonObject StdPartTemplateService::describe(const QString& type,
                                             const QString& specification) const {
    QJsonObject result;
    result.insert("type", type);
    result.insert("specification", specification);
    result.insert("catalogVersion", version_);
    result.insert("templateVersion", version_);
    result.insert("categoryCount", categoryCount());
    result.insert("deterministic", true);
    result.insert("note", "模板由服务端按版本加载；生成通过统一命令体系执行");
    return result;
}
