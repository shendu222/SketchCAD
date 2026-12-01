#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QString>
#include <QUrl>

namespace sketchcad {
namespace collab {

struct CollabApiReply {
    int status = 0;
    QJsonObject payload;
    QString error;

    bool ok() const { return status >= 200 && status < 300 && error.isEmpty(); }
};

class CollabApiClient {
public:
    explicit CollabApiClient(QString baseUrl, int timeoutMs = 5000);

    void setToken(const QString& token) { token_ = token; }
    QString token() const { return token_; }

    CollabApiReply request(const QString& method,
                           const QString& path,
                           const QJsonObject& body = QJsonObject());

private:
    QString baseUrl_;
    int timeoutMs_;
    QString token_;
    QNetworkAccessManager manager_;
};

}  // namespace collab
}  // namespace sketchcad
