#include "HttpCollabAdapter.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QUrlQuery>
#include <utility>

namespace sketchcad {
namespace collab {

namespace {

CollabStatus statusFromCode(int code) {
    switch (code) {
        case static_cast<int>(CollabStatus::Ok): return CollabStatus::Ok;
        case static_cast<int>(CollabStatus::NotImplemented): return CollabStatus::NotImplemented;
        case static_cast<int>(CollabStatus::InvalidArgument): return CollabStatus::InvalidArgument;
        case static_cast<int>(CollabStatus::PermissionDenied): return CollabStatus::PermissionDenied;
        case static_cast<int>(CollabStatus::Conflict): return CollabStatus::Conflict;
        case static_cast<int>(CollabStatus::NotFound): return CollabStatus::NotFound;
        case static_cast<int>(CollabStatus::NetworkError): return CollabStatus::NetworkError;
        case static_cast<int>(CollabStatus::InternalError): return CollabStatus::InternalError;
        default: return CollabStatus::InternalError;
    }
}

QString textValue(const QJsonObject& object, const QString& key) {
    const QJsonValue value = object.value(key);
    return value.isString() ? value.toString() : QString();
}

int intValue(const QJsonObject& object, const QString& key, int fallback = 0) {
    const QJsonValue value = object.value(key);
    return value.isDouble() ? value.toInt() : fallback;
}

std::string stableHash(const std::string& payload, const std::string& key) {
    const QByteArray bytes = QByteArray::fromStdString(payload + "|" + key);
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().toStdString();
}

AuditAction auditActionFromInt(int value) {
    switch (value) {
        case 0: return AuditAction::Join;
        case 1: return AuditAction::SubmitPending;
        case 2: return AuditAction::Confirm;
        case 3: return AuditAction::Reject;
        case 4: return AuditAction::TransferMainClient;
        case 5: return AuditAction::Export;
        case 6: return AuditAction::VersionCreated;
        default: return AuditAction::Join;
    }
}

}  // namespace

HttpCollabAdapter::HttpCollabAdapter(CollabRuntimeConfig config)
    : config_(std::move(config)),
      api_(QString::fromStdString(config_.apiBaseUrl), config_.timeoutMs) {}

bool HttpCollabAdapter::isEnabled() const {
    return config_.enabled && config_.mode == "http" && !config_.apiBaseUrl.empty();
}

CollabUiContext HttpCollabAdapter::uiContext() const {
    CollabUiContext context;
    context.userId = loggedInUserId_;
    context.clientId = QString::fromStdString(config_.clientId);
    context.sessionId = QString::fromStdString(sessionCache_.sessionId.empty()
                                                   ? config_.sessionId
                                                   : sessionCache_.sessionId);
    context.drawingId = QString::fromStdString(sessionCache_.drawingId.empty()
                                                   ? config_.drawingId
                                                   : sessionCache_.drawingId);
    context.mainClientId = QString::fromStdString(sessionCache_.mainClient.clientId);
    context.revision = sessionCache_.version.revision;
    return context;
}

QString HttpCollabAdapter::sessionPath(const std::string& sessionId) const {
    return QStringLiteral("/v1/sessions/") +
           QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(sessionId)));
}

CollabResult HttpCollabAdapter::fromReply(const CollabApiReply& reply,
                                          const char* operation) {
    if (!reply.error.isEmpty()) {
        lastError_ = QString::fromUtf8(operation) + ": " + reply.error;
        return {CollabStatus::NetworkError, lastError_.toStdString()};
    }
    if (reply.status < 200 || reply.status >= 300) {
        lastError_ = QString::fromUtf8(operation) + ": HTTP " +
                     QString::number(reply.status);
        return {reply.status == 401 || reply.status == 403
                    ? CollabStatus::PermissionDenied
                    : reply.status == 404 ? CollabStatus::NotFound
                                          : reply.status == 409 ? CollabStatus::Conflict
                                                                : CollabStatus::InternalError,
                lastError_.toStdString()};
    }

    const QJsonObject payload = reply.payload;
    if (textValue(payload, "status") == QStringLiteral("error")) {
        const QJsonObject error = payload.value("error").toObject();
        const bool hasErrorObject = !error.isEmpty();
        const QString message = hasErrorObject ? textValue(error, "message")
                                               : textValue(payload, "message");
        lastError_ = QString::fromUtf8(operation) + ": " +
                     (message.isEmpty() ? QStringLiteral("unknown error") : message);
        if (hasErrorObject) {
            const int code = intValue(error, "code", reply.status);
            if (code == 401 || code == 403) {
                return {CollabStatus::PermissionDenied, lastError_.toStdString()};
            }
            if (code == 404) {
                return {CollabStatus::NotFound, lastError_.toStdString()};
            }
            if (code == 409) {
                return {CollabStatus::Conflict, lastError_.toStdString()};
            }
            return {CollabStatus::InternalError, lastError_.toStdString()};
        }
        return {statusFromCode(intValue(payload, "code", 7)), lastError_.toStdString()};
    }
    return {CollabStatus::Ok, "ok"};
}

CollabResult HttpCollabAdapter::ensureLogin() {
    if (!api_.token().isEmpty()) {
        return {CollabStatus::Ok, "already authenticated"};
    }
    if (config_.apiBaseUrl.empty() || config_.username.empty()) {
        lastError_ = QStringLiteral("协同配置缺少 apiBaseUrl 或 username");
        return {CollabStatus::InvalidArgument, lastError_.toStdString()};
    }

    QJsonObject body;
    body.insert("username", QString::fromStdString(config_.username));
    body.insert("password", QString::fromStdString(config_.password));
    const CollabApiReply reply = api_.request("POST", "/v1/auth/login", body);
    const CollabResult result = fromReply(reply, "login");
    if (!result.ok()) return result;

    api_.setToken(textValue(reply.payload, "token"));
    loggedInUserId_ = textValue(reply.payload, "userId");
    if (api_.token().isEmpty()) {
        lastError_ = QStringLiteral("login 未返回 token");
        return {CollabStatus::InternalError, lastError_.toStdString()};
    }
    return {CollabStatus::Ok, "login ok"};
}

CollabResult HttpCollabAdapter::refreshSession(const std::string& sessionId) {
    const CollabResult login = ensureLogin();
    if (!login.ok()) return login;
    if (sessionId.empty() && config_.sessionId.empty()) {
        lastError_ = QStringLiteral("协同配置缺少 sessionId");
        return {CollabStatus::InvalidArgument, lastError_.toStdString()};
    }
    const std::string id = sessionId.empty() ? config_.sessionId : sessionId;
    const CollabApiReply reply = api_.request("GET", sessionPath(id));
    if (reply.status == 404) {
        QJsonObject body;
        body.insert("sessionId", QString::fromStdString(id));
        body.insert("drawingId", QString::fromStdString(config_.drawingId));
        body.insert("mainClientId", QString::fromStdString(config_.clientId));
        body.insert("mainUserId", loggedInUserId_);
        const CollabApiReply created = api_.request("POST", "/v1/sessions", body);
        const CollabResult createResult = fromReply(created, "createSession");
        if (!createResult.ok()) return createResult;
        sessionCache_.sessionId = id;
        sessionCache_.drawingId = config_.drawingId;
        sessionCache_.version.revision = intValue(created.payload, "revision");
        sessionCache_.mainClient.clientId = config_.clientId;
        sessionCache_.mainClient.userId = loggedInUserId_.toStdString();
        return {CollabStatus::Ok, "session created"};
    }

    const CollabResult result = fromReply(reply, "getSession");
    if (!result.ok()) return result;
    sessionCache_.sessionId = textValue(reply.payload, "sessionId").toStdString();
    sessionCache_.drawingId = textValue(reply.payload, "drawingId").toStdString();
    sessionCache_.version.drawingId = sessionCache_.drawingId;
    sessionCache_.version.revision = intValue(reply.payload, "revision");
    sessionCache_.mainClient.clientId = textValue(reply.payload, "mainClientId").toStdString();
    sessionCache_.mainClient.userId = textValue(reply.payload, "mainUserId").toStdString();
    return {CollabStatus::Ok, "session loaded"};
}

CollabResult HttpCollabAdapter::joinSession(const CollabSessionInfo& session,
                                            const UserIdentity& user) {
    const CollabResult login = ensureLogin();
    if (!login.ok()) return login;

    if (!user.clientId.empty()) config_.clientId = user.clientId;
    if (!user.userId.empty()) loggedInUserId_ = QString::fromStdString(user.userId);
    if (!session.sessionId.empty()) config_.sessionId = session.sessionId;
    if (!session.drawingId.empty()) config_.drawingId = session.drawingId;

    return refreshSession(config_.sessionId);
}

CollabResult HttpCollabAdapter::fetchFormalDrawing(const std::string& sessionId,
                                                   DrawingVersion& outVersion) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    if (sessionCache_.sessionId.empty() || sessionCache_.drawingId.empty()) {
        lastError_ = QStringLiteral("会话缺少 drawingId");
        return {CollabStatus::InvalidArgument, lastError_.toStdString()};
    }

    const QString path =
        QStringLiteral("/v1/documents/") +
        QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(sessionCache_.drawingId))) +
        QStringLiteral("/versions?revision=") +
        QString::number(sessionCache_.version.revision);
    const CollabApiReply reply = api_.request("GET", path);
    const CollabResult result = fromReply(reply, "getVersion");
    if (!result.ok()) return result;

    outVersion.drawingId = textValue(reply.payload, "drawingId").toStdString();
    outVersion.revision = static_cast<int64_t>(intValue(reply.payload, "revision"));
    outVersion.contentHash = textValue(reply.payload, "contentHash").toStdString();
    sessionCache_.version = outVersion;
    lastGeometryJson_ = textValue(reply.payload, "geometryJson").toStdString();
    return {CollabStatus::Ok, "formal drawing loaded"};
}

CollabResult HttpCollabAdapter::fetchFormalGeometry(const std::string& sessionId,
                                                    std::string& outGeometryJson) {
    DrawingVersion version;
    const CollabResult result = fetchFormalDrawing(sessionId, version);
    if (!result.ok()) return result;
    outGeometryJson = lastGeometryJson_;
    return {CollabStatus::Ok, "formal geometry loaded"};
}

CollabResult HttpCollabAdapter::submitPendingChange(const std::string& sessionId,
                                                    const PendingChange& change,
                                                    std::string& outChangeId) {
    if (change.changeId.empty() || change.layerId.empty() ||
        change.idempotencyKey.empty() || change.payload.empty()) {
        lastError_ = QStringLiteral("待确认变更缺少必填字段");
        return {CollabStatus::InvalidArgument, lastError_.toStdString()};
    }
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;

    QJsonObject item;
    item.insert("changeId", QString::fromStdString(change.changeId));
    item.insert("clientId", QString::fromStdString(change.authorClientId.empty()
                                                       ? config_.clientId
                                                       : change.authorClientId));
    item.insert("layerId", QString::fromStdString(change.layerId));
    item.insert("payloadJson", QString::fromStdString(change.payload));
    item.insert("contentHash", QString::fromStdString(
                                   stableHash(change.payload, change.idempotencyKey)));
    item.insert("idempotencyKey", QString::fromStdString(change.idempotencyKey));
    item.insert("expectedRevision", static_cast<int>(sessionCache_.version.revision));

    QJsonObject body;
    body.insert("change", item);
    const CollabApiReply reply =
        api_.request("POST", sessionPath(sessionCache_.sessionId) + "/changes", body);
    const CollabResult result = fromReply(reply, "submitChange");
    if (!result.ok()) return result;
    outChangeId = textValue(reply.payload, "changeId").toStdString();
    if (outChangeId.empty()) outChangeId = change.changeId;
    return {CollabStatus::Ok, "pending change submitted"};
}

CollabResult HttpCollabAdapter::listPendingLayers(const std::string& sessionId,
                                                  std::vector<PendingLayer>& outLayers) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    const CollabApiReply reply =
        api_.request("GET", sessionPath(sessionCache_.sessionId) + "/changes");
    const CollabResult result = fromReply(reply, "listPendingChanges");
    if (!result.ok()) return result;

    const QJsonArray changes = reply.payload.value("changes").toArray();
    for (const QJsonValue& value : changes) {
        const QJsonObject item = value.toObject();
        if (textValue(item, "status") != QStringLiteral("pending")) continue;

        PendingLayer layer;
        layer.layerId = textValue(item, "layerId").toStdString();
        layer.ownerUserId = textValue(item, "authorUserId").toStdString();
        layer.ownerClientId = textValue(item, "authorClientId").toStdString();
        layer.displayName = "待确认-" + layer.ownerClientId;
        layer.color = "#FF8C00";
        layer.lineStyle = "dash";
        layer.changeIds.push_back(textValue(item, "changeId").toStdString());
        outLayers.push_back(std::move(layer));
    }
    return {CollabStatus::Ok, "pending layers loaded"};
}

CollabResult HttpCollabAdapter::confirmChange(const std::string& sessionId,
                                              const std::string& changeId,
                                              const MainClientInfo& reviewer) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    QJsonObject body;
    body.insert("clientId", QString::fromStdString(reviewer.clientId.empty()
                                                       ? sessionCache_.mainClient.clientId
                                                       : reviewer.clientId));
    const CollabApiReply reply = api_.request(
        "POST",
        sessionPath(sessionCache_.sessionId) + "/changes/" +
            QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(changeId))) +
            "/confirm",
        body);
    const CollabResult result = fromReply(reply, "confirmChange");
    if (!result.ok()) return result;
    sessionCache_.version.revision += 1;
    return {CollabStatus::Ok, "change confirmed"};
}

CollabResult HttpCollabAdapter::rejectChange(const std::string& sessionId,
                                             const std::string& changeId,
                                             const MainClientInfo& reviewer) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    QJsonObject body;
    body.insert("clientId", QString::fromStdString(reviewer.clientId.empty()
                                                       ? sessionCache_.mainClient.clientId
                                                       : reviewer.clientId));
    const CollabApiReply reply = api_.request(
        "POST",
        sessionPath(sessionCache_.sessionId) + "/changes/" +
            QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(changeId))) +
            "/reject",
        body);
    return fromReply(reply, "rejectChange");
}

CollabResult HttpCollabAdapter::transferMainClient(const std::string& sessionId,
                                                   const MainClientInfo& newMainClient) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    QJsonObject body;
    body.insert("newClientId", QString::fromStdString(newMainClient.clientId));
    body.insert("newUserId", QString::fromStdString(newMainClient.userId));
    const CollabApiReply reply = api_.request(
        "POST", sessionPath(sessionCache_.sessionId) + "/main-client/transfer", body);
    const CollabResult result = fromReply(reply, "transferMainClient");
    if (!result.ok()) return result;
    sessionCache_.mainClient = newMainClient;
    return {CollabStatus::Ok, "main client transferred"};
}

CollabResult HttpCollabAdapter::queryAudit(const std::string& sessionId,
                                           std::vector<AuditRecord>& outRecords) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    const CollabApiReply reply =
        api_.request("GET", sessionPath(sessionCache_.sessionId) + "/audit");
    const CollabResult result = fromReply(reply, "queryAudit");
    if (!result.ok()) return result;

    const QJsonArray records = reply.payload.value("records").toArray();
    for (const QJsonValue& value : records) {
        const QJsonObject item = value.toObject();
        AuditRecord record;
        record.auditId = textValue(item, "auditId").toStdString();
        record.sessionId = sessionCache_.sessionId;
        record.action = auditActionFromInt(intValue(item, "action"));
        record.actorUserId = textValue(item, "actorUserId").toStdString();
        record.targetId = textValue(item, "targetId").toStdString();
        record.detail = textValue(item, "detail").toStdString();
        outRecords.push_back(std::move(record));
    }
    return {CollabStatus::Ok, "audit records loaded"};
}

CollabResult HttpCollabAdapter::requestExport(const std::string& sessionId,
                                              const ExportRequest& request) {
    const CollabResult loaded = refreshSession(sessionId);
    if (!loaded.ok()) return loaded;
    QJsonObject body;
    body.insert("sessionId", QString::fromStdString(sessionCache_.sessionId));
    body.insert("drawingId", QString::fromStdString(request.drawingId.empty()
                                                        ? sessionCache_.drawingId
                                                        : request.drawingId));
    body.insert("revision", static_cast<int>(request.revision == 0
                                                 ? sessionCache_.version.revision
                                                 : request.revision));
    body.insert("format", static_cast<int>(request.format));
    body.insert("destination", QString::fromStdString(request.destination));
    const CollabApiReply reply = api_.request("POST", "/v1/export", body);
    return fromReply(reply, "requestExport");
}

}  // namespace collab
}  // namespace sketchcad
