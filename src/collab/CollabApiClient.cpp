#include "CollabApiClient.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>

namespace sketchcad {
namespace collab {

CollabApiClient::CollabApiClient(QString baseUrl, int timeoutMs)
    : baseUrl_(std::move(baseUrl)), timeoutMs_(timeoutMs) {}

CollabApiReply CollabApiClient::request(const QString& method,
                                        const QString& path,
                                        const QJsonObject& body) {
    CollabApiReply reply;
    const QUrl url(baseUrl_ + path);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    if (!token_.isEmpty()) {
        request.setRawHeader("Authorization", ("Bearer " + token_).toUtf8());
    }

    QByteArray data;
    if (!body.isEmpty()) {
        data = QJsonDocument(body).toJson(QJsonDocument::Compact);
    }

    QNetworkReply* networkReply = manager_.sendCustomRequest(request, method.toUtf8(), data);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(networkReply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs_);
    loop.exec();

    if (!networkReply->isFinished()) {
        networkReply->abort();
        reply.error = "network timeout";
        networkReply->deleteLater();
        return reply;
    }
    reply.status = networkReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (networkReply->error() != QNetworkReply::NoError && reply.status == 0) {
        reply.error = networkReply->errorString();
        networkReply->deleteLater();
        return reply;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(networkReply->readAll(), &parseError);
    if (parseError.error == QJsonParseError::NoError && document.isObject()) {
        reply.payload = document.object();
    }
    networkReply->deleteLater();
    return reply;
}

}  // namespace collab
}  // namespace sketchcad
