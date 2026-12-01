#include "HttpServer.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>
#include <QTcpSocket>

namespace {
QString reasonPhrase(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        default: return "Internal Server Error";
    }
}

int statusFromPayload(const QJsonObject& payload) {
    const QJsonValue error = payload.value("error");
    if (error.isObject()) {
        return error.toObject().value("code").toInt(400);
    }
    return 200;
}
}  // namespace

HttpServer::HttpServer(BackendServices& services, QObject* parent)
    : QTcpServer(parent), services_(services) {}

bool HttpServer::start(const QString& host, quint16 port, QString* error) {
    const QHostAddress address = host == "0.0.0.0" ? QHostAddress::Any
                                                    : QHostAddress(host);
    if (!listen(address, port)) {
        if (error) *error = errorString();
        return false;
    }
    return true;
}

void HttpServer::incomingConnection(qintptr handle) {
    QTcpSocket* socket = new QTcpSocket(this);
    if (!socket->setSocketDescriptor(handle)) {
        delete socket;
        return;
    }
    buffers_.insert(socket, QByteArray());
    connect(socket, &QTcpSocket::readyRead, this, &HttpServer::onReadyRead);
    connect(socket, &QTcpSocket::disconnected, this, &HttpServer::onDisconnected);
}

void HttpServer::onDisconnected() {
    QTcpSocket* socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;
    buffers_.remove(socket);
    socket->deleteLater();
}

void HttpServer::onReadyRead() {
    QTcpSocket* socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;

    QByteArray& buffer = buffers_[socket];
    buffer.append(socket->readAll());
    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) return;

    const QByteArray headerBytes = buffer.left(headerEnd);
    const QStringList lines = QString::fromUtf8(headerBytes).split("\r\n");
    if (lines.isEmpty()) return;

    const QStringList requestLine = lines.first().split(' ', Qt::SkipEmptyParts);
    if (requestLine.size() < 2) return;
    const QString method = requestLine.at(0);
    const QString path = requestLine.at(1);

    int contentLength = 0;
    QString authorization;
    for (int i = 1; i < lines.size(); ++i) {
        const QString line = lines.at(i);
        const int colon = line.indexOf(':');
        if (colon < 0) continue;
        const QString name = line.left(colon).trimmed().toLower();
        const QString value = line.mid(colon + 1).trimmed();
        if (name == "content-length") {
            contentLength = value.toInt();
        } else if (name == "authorization") {
            authorization = value;
        }
    }

    const int bodyStart = headerEnd + 4;
    if (buffer.size() < bodyStart + contentLength) return;

    const QByteArray bodyBytes = buffer.mid(bodyStart, contentLength);
    buffer.remove(0, bodyStart + contentLength);

    QJsonParseError parseError;
    QJsonObject body;
    if (!bodyBytes.isEmpty()) {
        const QJsonDocument document = QJsonDocument::fromJson(bodyBytes, &parseError);
        if (parseError.error == QJsonParseError::NoError && document.isObject()) {
            body = document.object();
        }
    }

    handleRequest(socket, method, path, body, authorization);
}

void HttpServer::handleRequest(QTcpSocket* socket,
                               const QString& method,
                               const QString& path,
                               const QJsonObject& body,
                               const QString& authorization) {
    const QUrl url(path);
    const QString route = url.path();
    if (method == "OPTIONS") {
        QJsonObject preflight;
        preflight.insert("status", "ok");
        sendResponse(socket, 200, preflight);
        return;
    }
    QString token;
    if (authorization.startsWith("Bearer ", Qt::CaseInsensitive)) {
        token = authorization.mid(7).trimmed();
    }

    QJsonObject response;
    if (route == "/health" && method == "GET") {
        response = services_.health();
    } else if (route == "/v1/auth/login" && method == "POST") {
        response = services_.login(body.value("username").toString(),
                                   body.value("password").toString());
    } else if (route == "/v1/commands" && method == "GET") {
        response = services_.listCommands(token);
    } else if (route == "/v1/commands/execute" && method == "POST") {
        response = services_.executeCommand(token,
                                            body.value("command").toString(),
                                            body.value("confirmed").toBool());
    } else if (route == "/v1/commands/parse-point" && method == "POST") {
        response = services_.parsePoint(token, body.value("text").toString(),
                                        body.value("baseX").toDouble(),
                                        body.value("baseY").toDouble());
    } else if (route == "/v1/stdpart/templates" && method == "GET") {
        response = services_.listStdPartTemplates(token);
    } else if (route == "/v1/ai/completions" && method == "POST") {
        response = services_.aiComplete(token,
                                        body.value("prompt").toString(),
                                        body.value("confirmed").toBool(),
                                        body.value("resolveOnly").toBool());
    } else if (route == "/v1/documents/save" && method == "POST") {
        response = services_.saveDocument(token,
                                          body.value("drawingId").toString(),
                                          body.value("revision").toInt(),
                                          body.value("geometryJson").toString(),
                                          body.value("contentHash").toString());
    } else if (route.startsWith("/v1/documents/") && route.contains("/versions/") &&
               route.endsWith("/diff") && method == "GET") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString drawingId = parts.size() >= 3 ? parts.at(2) : QString();
        const int toRevision = parts.size() >= 5 ? parts.at(4).toInt() : 0;
        const int fromRevision = QUrlQuery(url).queryItemValue("base").toInt();
        response = services_.versionDiff(token, drawingId, fromRevision, toRevision);
    } else if (route.startsWith("/v1/documents/") && route.endsWith("/versions") &&
               method == "GET") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString drawingId = parts.size() >= 3 ? parts.at(2) : QString();
        const QUrlQuery query(url);
        if (query.hasQueryItem("revision")) {
            const int revision = query.queryItemValue("revision").toInt();
            response = services_.getVersion(token, drawingId, revision);
        } else {
            response = services_.listVersions(token, drawingId);
        }
    } else if (route == "/v1/permissions/matrix" && method == "GET") {
        response = services_.permissionMatrix(token);
    } else if (route == "/v1/sessions" && method == "POST") {
        response = services_.createSession(token,
                                           body.value("sessionId").toString(),
                                           body.value("drawingId").toString(),
                                           body.value("mainClientId").toString(),
                                           body.value("mainUserId").toString());
    } else if (route.startsWith("/v1/sessions/") && route.endsWith("/role") &&
               method == "GET") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        response = services_.sessionRole(
            token, sessionId, QUrlQuery(url).queryItemValue("clientId"));
    } else if (route.startsWith("/v1/sessions/") && method == "GET" &&
               route.split('/', Qt::SkipEmptyParts).size() == 3) {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        response = services_.getSession(token, parts.at(2));
    } else if (route.endsWith("/changes") && method == "GET") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        response = services_.listPendingChanges(token, sessionId);
    } else if (route.endsWith("/main-client/transfer") && method == "POST") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        response = services_.transferMainClient(token, sessionId, body);
    } else if (route.endsWith("/changes") && method == "POST") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        response = services_.submitChange(token, sessionId, body.value("change").toObject());
    } else if (route.contains("/changes/") && route.endsWith("/confirm") &&
               method == "POST") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        const QString changeId = parts.size() >= 5 ? parts.at(4) : QString();
        response = services_.confirmChange(token, sessionId, changeId,
                                           body.value("clientId").toString());
    } else if (route.contains("/changes/") && route.endsWith("/reject") &&
               method == "POST") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        const QString changeId = parts.size() >= 5 ? parts.at(4) : QString();
        response = services_.rejectChange(token, sessionId, changeId,
                                          body.value("clientId").toString());
    } else if (route.endsWith("/audit") && method == "GET") {
        const QStringList parts = route.split('/', Qt::SkipEmptyParts);
        const QString sessionId = parts.size() >= 3 ? parts.at(2) : QString();
        const QUrlQuery query(url);
        QJsonObject filters;
        if (query.hasQueryItem("action")) {
            filters.insert("action", query.queryItemValue("action"));
        }
        if (query.hasQueryItem("actorUserId")) {
            filters.insert("actorUserId", query.queryItemValue("actorUserId"));
        }
        if (query.hasQueryItem("targetId")) {
            filters.insert("targetId", query.queryItemValue("targetId"));
        }
        response = services_.queryAudit(token, sessionId, filters);
    } else if (route == "/v1/export" && method == "POST") {
        response = services_.exportVersion(token, body);
    } else {
        response = QJsonObject{{"status", "error"},
                               {"error", QJsonObject{{"code", 404},
                                                     {"message", "ROUTE_NOT_FOUND"}}}};
    }

    sendResponse(socket, statusFromPayload(response), response);
}

void HttpServer::sendResponse(QTcpSocket* socket,
                              int statusCode,
                              const QJsonObject& payload) {
    if (!socket) return;
    const QByteArray body = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QString header =
        QString("HTTP/1.1 %1 %2\r\n"
                "Content-Type: application/json; charset=utf-8\r\n"
                "Access-Control-Allow-Origin: *\r\n"
                "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
                "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                "Content-Length: %3\r\n"
                "Connection: close\r\n\r\n")
            .arg(statusCode)
            .arg(reasonPhrase(statusCode))
            .arg(body.size());
    socket->write(header.toUtf8());
    socket->write(body);
    socket->flush();
    socket->disconnectFromHost();
}
