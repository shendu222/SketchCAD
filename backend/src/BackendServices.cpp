#include "BackendServices.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>
#include <vector>

#ifndef SKETCHCAD_BACKEND_VERSION
#define SKETCHCAD_BACKEND_VERSION "1.0.0"
#endif
#ifndef SKETCHCAD_BACKEND_CATALOG_PATH
#define SKETCHCAD_BACKEND_CATALOG_PATH "config/command_catalog.json"
#endif
#ifndef SKETCHCAD_BACKEND_STDPART_PATH
#define SKETCHCAD_BACKEND_STDPART_PATH "data/stdpart/stdpart_catalog.json"
#endif
#ifndef SKETCHCAD_BACKEND_USERS_PATH
#define SKETCHCAD_BACKEND_USERS_PATH "backend/config/test_users.json"
#endif

using sketchcad::collab::AuditRecord;
using sketchcad::collab::CollabResult;
using sketchcad::collab::CollabSessionInfo;
using sketchcad::collab::CollabStatus;
using sketchcad::collab::ExportFormat;
using sketchcad::collab::ExportRequest;
using sketchcad::collab::MainClientInfo;
using sketchcad::collab::UserIdentity;
using sketchcad::server::ExportRecord;
using sketchcad::server::FormalVersion;
using sketchcad::server::PendingChangeRecord;

namespace {
QString stringValue(const QJsonObject& object, const QString& key,
                    const QString& fallback = QString()) {
    const QJsonValue value = object.value(key);
    return value.isString() ? value.toString() : fallback;
}

int intValue(const QJsonObject& object, const QString& key, int fallback = 0) {
    const QJsonValue value = object.value(key);
    return value.isDouble() ? static_cast<int>(value.toInt()) : fallback;
}

QJsonObject collabResultObject(const CollabResult& result) {
    QJsonObject object;
    object.insert("status", result.ok() ? "ok" : "error");
    object.insert("code", static_cast<int>(result.status));
    object.insert("message", QString::fromStdString(result.message));
    return object;
}
}  // namespace

BackendServices::BackendServices()
    : commands_(QStringLiteral(SKETCHCAD_BACKEND_CATALOG_PATH), coreAdapter_),
      ai_(commands_, aiProvider_),
      collab_(repository_) {}

bool BackendServices::initialize(QString* error) {
    // 核心 CommandCatalog 与网关命令目录必须同源；后端统一从编译期路径读取。
    qputenv("SKETCHCAD_COMMAND_CATALOG", QByteArray(SKETCHCAD_BACKEND_CATALOG_PATH));

    QString commandError;
    QString stdpartError;
    QString usersError;
    if (!commands_.loadCatalog(&commandError)) {
        if (error) *error = commandError;
        return false;
    }
    if (!stdpart_.load(QStringLiteral(SKETCHCAD_BACKEND_STDPART_PATH), &stdpartError)) {
        if (error) *error = stdpartError;
        return false;
    }
    if (!auth_.load(QStringLiteral(SKETCHCAD_BACKEND_USERS_PATH), &usersError)) {
        if (error) *error = usersError;
        return false;
    }

    FormalVersion seed;
    seed.drawingId = "drawing-1";
    seed.revision = 7;
    seed.geometryJson = R"({"elements":[]})";
    seed.contentHash = "hash-7";
    seed.createdBy = "seed";
    repository_.insertFormalVersion(seed);
    repository_.updateDrawingCurrentRevision("drawing-1", 7, "hash-7");
    return true;
}

QJsonObject BackendServices::errorObject(int code, const QString& message) {
    QJsonObject error;
    error.insert("code", code);
    error.insert("message", message);
    QJsonObject object;
    object.insert("status", "error");
    object.insert("error", error);
    return object;
}

QJsonObject BackendServices::forbidden(const QString& action) const {
    // 与 collabResultObject 一致：code 置于顶层（不进 error），HTTP 状态保持 200；
    // 业务码沿用既有契约 3=PermissionDenied，避免破坏三端错误码解析。
    QJsonObject object;
    object.insert("status", "error");
    object.insert("code", 3);
    object.insert("message", QStringLiteral("FORBIDDEN:") + action);
    return object;
}

bool BackendServices::isMainClientFor(const QString& token, const QString& sessionId,
                                      const QString& clientId) {
    const UserContext user = auth_.authenticateToken(token);
    if (!user.valid) return false;
    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) return false;
    return !clientId.isEmpty() &&
           clientId.toStdString() == session.mainClient.clientId &&
           user.userId.toStdString() == session.mainClient.userId;
}

QJsonObject BackendServices::health() const {
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("apiVersion", "v1");
    object.insert("backendVersion", QStringLiteral(SKETCHCAD_BACKEND_VERSION));
    object.insert("commandCount", commands_.commandNames().size());
    object.insert("stdpartVersion", stdpart_.version());
    object.insert("stdpartCategoryCount", stdpart_.categoryCount());
    return object;
}

QJsonObject BackendServices::requireUser(const QString& token) const {
    const UserContext user = auth_.authenticateToken(token);
    if (!user.valid) {
        return errorObject(401, "UNAUTHORIZED");
    }
    QJsonObject object;
    object.insert("valid", true);
    object.insert("userId", user.userId);
    object.insert("username", user.username);
    object.insert("role", user.role);
    object.insert("token", user.token);
    return object;
}

QJsonObject BackendServices::login(const QString& username,
                                   const QString& password) const {
    const UserContext user = auth_.login(username, password);
    if (!user.valid) {
        return errorObject(401, "INVALID_CREDENTIALS");
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("token", user.token);
    object.insert("userId", user.userId);
    object.insert("role", user.role);
    return object;
}

QJsonObject BackendServices::listCommands(const QString& token) const {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    QJsonArray commands;
    const QStringList names = commands_.commandNames();
    for (const QString& name : names) {
        commands.append(name);
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("apiVersion", "v1");
    object.insert("count", commands.size());
    object.insert("commands", commands);
    return object;
}

QJsonObject BackendServices::executeCommand(const QString& token,
                                            const QString& commandLine,
                                            bool confirmed) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "execute", false)) {
        return forbidden("execute");
    }

    const CommandExecutionResult result = commands_.execute(commandLine, confirmed);
    QJsonObject object = collabResultObject(CollabResult{
        result.ok ? CollabStatus::Ok : CollabStatus::InvalidArgument,
        result.message.toStdString()});
    object.insert("command", commandLine);
    if (result.ok) {
        object.insert("geometry", result.geometry);
    } else {
        object.insert("code", result.errorCode);
    }
    return object;
}

QJsonObject BackendServices::listStdPartTemplates(const QString& token) const {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    QJsonArray categories;
    const QJsonArray all = stdpart_.categories();
    for (int i = 0; i < all.size() && i < 10; ++i) {
        categories.append(all.at(i).toObject().value("name"));
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("catalogVersion", stdpart_.version());
    object.insert("categoryCount", stdpart_.categoryCount());
    object.insert("sampleCategories", categories);
    return object;
}

QJsonObject BackendServices::parsePoint(const QString& token, const QString& text,
                                        double baseX, double baseY) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    const QJsonObject parsed = coreAdapter_.parsePoint(text, baseX, baseY);
    QJsonObject object;
    object.insert("status", parsed.value("ok").toBool() ? QStringLiteral("ok") : QStringLiteral("error"));
    if (parsed.value("ok").toBool()) {
        object.insert("point", parsed.value("point"));
    } else {
        object.insert("code", parsed.value("errorCode").toString());
        object.insert("message", QStringLiteral("invalid point syntax"));
    }
    return object;
}

QJsonObject BackendServices::aiComplete(const QString& token,
                                        const QString& prompt,
                                        bool confirmed,
                                        bool resolveOnly) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "execute", false)) {
        return forbidden("execute");
    }

    // resolveOnly：三形态归一后只回传命令行，由前端统一 runToken 执行并走确认流程。
    if (resolveOnly) {
        const AiOrchestrationResult resolved = ai_.resolve(prompt);
        QJsonObject object;
        object.insert("status", resolved.ok ? QStringLiteral("ok") : QStringLiteral("error"));
        object.insert("source", resolved.source);
        object.insert("command", resolved.commandLine);
        object.insert("code", resolved.errorCode);
        object.insert("message", resolved.message);
        return object;
    }

    const AiOrchestrationResult result = ai_.run(prompt, confirmed);
    QJsonObject object;
    object.insert("status", result.ok ? "ok" : "error");
    object.insert("source", result.source);
    object.insert("command", result.commandLine);
    object.insert("code", result.errorCode);
    object.insert("message", result.message);
    if (result.ok) {
        object.insert("geometry", result.execution.geometry);
    }
    return object;
}

QJsonObject BackendServices::saveDocument(const QString& token,
                                          const QString& drawingId,
                                          int revision,
                                          const QString& geometryJson,
                                          const QString& contentHash) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "save", false)) {
        return forbidden("save");
    }

    FormalVersion version;
    version.drawingId = drawingId.toStdString();
    version.revision = revision;
    version.geometryJson = geometryJson.toStdString();
    version.contentHash = contentHash.toStdString();
    version.createdBy = user.value("userId").toString().toStdString();

    if (!repository_.insertFormalVersion(version) ||
        !repository_.updateDrawingCurrentRevision(version.drawingId, revision,
                                                   version.contentHash)) {
        return errorObject(409, "VERSION_CONFLICT");
    }

    QJsonObject object;
    object.insert("status", "ok");
    object.insert("drawingId", drawingId);
    object.insert("revision", revision);
    object.insert("contentHash", contentHash);
    return object;
}

QJsonObject BackendServices::getVersion(const QString& token,
                                        const QString& drawingId,
                                        int revision) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    FormalVersion version;
    if (!repository_.getFormalVersion(drawingId.toStdString(), revision, version)) {
        return errorObject(404, "VERSION_NOT_FOUND");
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("drawingId", drawingId);
    object.insert("revision", version.revision);
    object.insert("geometryJson", QString::fromStdString(version.geometryJson));
    object.insert("contentHash", QString::fromStdString(version.contentHash));
    object.insert("createdBy", QString::fromStdString(version.createdBy));
    return object;
}

QJsonObject BackendServices::createSession(const QString& token,
                                           const QString& sessionId,
                                           const QString& drawingId,
                                           const QString& mainClientId,
                                           const QString& mainUserId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "session", false)) {
        return forbidden("session");
    }

    FormalVersion current;
    if (!repository_.getLatestFormalVersion(drawingId.toStdString(), current)) {
        return errorObject(404, "DRAWING_NOT_FOUND");
    }

    CollabSessionInfo session;
    session.sessionId = sessionId.toStdString();
    session.drawingId = drawingId.toStdString();
    session.version.drawingId = drawingId.toStdString();
    session.version.revision = current.revision;
    session.version.contentHash = current.contentHash;
    session.role = sketchcad::collab::SessionRole::Editor;
    session.mainClient.clientId = mainClientId.toStdString();
    session.mainClient.userId = mainUserId.toStdString();
    session.mainClient.grantedAt = "server-generated";

    if (!repository_.upsertSessionInfo(session)) {
        return errorObject(400, "INVALID_SESSION");
    }

    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", sessionId);
    object.insert("drawingId", drawingId);
    object.insert("revision", static_cast<int>(current.revision));
    object.insert("mainClientId", mainClientId);
    object.insert("mainUserId", mainUserId);
    return object;
}

QJsonObject BackendServices::submitChange(const QString& token,
                                          const QString& sessionId,
                                          const QJsonObject& change) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "submit", false)) {
        return forbidden("submit");
    }

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    // P9/M9：提交前显式校验四字段齐全，缺失返回 InvalidArgument（业务码 2）。
    if (!change.contains("changeId") || !change.contains("idempotencyKey") ||
        !change.contains("expectedRevision") || !change.contains("contentHash")) {
        QJsonObject invalid;
        invalid.insert("status", "error");
        invalid.insert("code", 2);
        invalid.insert("message",
                       "changeId, idempotencyKey, expectedRevision and contentHash are required");
        return invalid;
    }

    UserIdentity identity;
    identity.userId = user.value("userId").toString().toStdString();
    identity.clientId = stringValue(change, "clientId").toStdString();
    identity.displayName = user.value("username").toString().toStdString();

    PendingChangeRecord record;
    record.sessionId = sessionId.toStdString();
    record.changeId = stringValue(change, "changeId").toStdString();
    record.layerId = stringValue(change, "layerId").toStdString();
    record.authorUserId = identity.userId;
    record.authorClientId = identity.clientId;
    record.payloadJson = stringValue(change, "payloadJson").toStdString();
    record.contentHash = stringValue(change, "contentHash").toStdString();
    record.idempotencyKey = stringValue(change, "idempotencyKey").toStdString();
    record.expectedRevision = static_cast<int64_t>(intValue(change, "expectedRevision"));

    std::string outChangeId;
    const CollabResult result = collab_.submitChange(session, identity, record, outChangeId);
    QJsonObject object = collabResultObject(result);
    object.insert("changeId", QString::fromStdString(outChangeId));
    return object;
}

QJsonObject BackendServices::confirmChange(const QString& token,
                                           const QString& sessionId,
                                           const QString& changeId,
                                           const QString& clientId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    const UserContext context = auth_.authenticateToken(token);
    const bool isMain = isMainClientFor(token, sessionId, clientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "confirm", isMain || adminOverride)) {
        return forbidden("confirm");
    }

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    MainClientInfo reviewer;
    reviewer.userId = context.userId.toStdString();
    reviewer.clientId = clientId.toStdString();
    reviewer.grantedAt = session.mainClient.grantedAt;

    QJsonObject result = collabResultObject(
        collab_.confirmChange(session, changeId.toStdString(), reviewer, adminOverride));
    if (result.value("status").toString() == "ok") {
        FormalVersion latest;
        if (repository_.getLatestFormalVersion(session.drawingId, latest)) {
            CollabSessionInfo updated = session;
            updated.version.revision = latest.revision;
            updated.version.contentHash = latest.contentHash;
            repository_.upsertSessionInfo(updated);
        }
    }
    return result;
}

QJsonObject BackendServices::rejectChange(const QString& token,
                                          const QString& sessionId,
                                          const QString& changeId,
                                          const QString& clientId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    const UserContext context = auth_.authenticateToken(token);
    const bool isMain = isMainClientFor(token, sessionId, clientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "reject", isMain || adminOverride)) {
        return forbidden("reject");
    }

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    MainClientInfo reviewer;
    reviewer.userId = context.userId.toStdString();
    reviewer.clientId = clientId.toStdString();
    reviewer.grantedAt = session.mainClient.grantedAt;

    return collabResultObject(
        collab_.rejectChange(session, changeId.toStdString(), reviewer, adminOverride));
}

QJsonObject BackendServices::getSession(const QString& token,
                                        const QString& sessionId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", QString::fromStdString(session.sessionId));
    object.insert("drawingId", QString::fromStdString(session.drawingId));
    object.insert("revision", static_cast<int>(session.version.revision));
    object.insert("mainClientId", QString::fromStdString(session.mainClient.clientId));
    object.insert("mainUserId", QString::fromStdString(session.mainClient.userId));
    return object;
}

QJsonObject BackendServices::listPendingChanges(const QString& token,
                                                const QString& sessionId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    std::vector<PendingChangeRecord> changes;
    if (!repository_.listPendingChanges(sessionId.toStdString(), changes)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    QJsonArray items;
    for (const PendingChangeRecord& change : changes) {
        QJsonObject item;
        item.insert("changeId", QString::fromStdString(change.changeId));
        item.insert("layerId", QString::fromStdString(change.layerId));
        item.insert("authorUserId", QString::fromStdString(change.authorUserId));
        item.insert("authorClientId", QString::fromStdString(change.authorClientId));
        item.insert("payloadJson", QString::fromStdString(change.payloadJson));
        item.insert("contentHash", QString::fromStdString(change.contentHash));
        item.insert("idempotencyKey", QString::fromStdString(change.idempotencyKey));
        item.insert("expectedRevision", static_cast<int>(change.expectedRevision));
        item.insert("status", QString::fromStdString(change.status));
        items.append(item);
    }

    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", sessionId);
    object.insert("count", items.size());
    object.insert("changes", items);
    return object;
}

QJsonObject BackendServices::transferMainClient(const QString& token,
                                                const QString& sessionId,
                                                const QJsonObject& request) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    const UserContext context = auth_.authenticateToken(token);
    const QString callerClientId = stringValue(request, "clientId");
    const bool isMain = isMainClientFor(token, sessionId, callerClientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "transfer", isMain || adminOverride)) {
        return forbidden("transfer");
    }

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    MainClientInfo reviewer;
    reviewer.userId = context.userId.toStdString();
    reviewer.clientId = callerClientId.toStdString();
    reviewer.grantedAt = session.mainClient.grantedAt;

    MainClientInfo next;
    next.userId = stringValue(request, "newUserId").toStdString();
    next.clientId = stringValue(request, "newClientId").toStdString();
    next.grantedAt = "server-generated";

    return collabResultObject(
        collab_.transferMainClient(session, reviewer, next, adminOverride));
}

QJsonObject BackendServices::queryAudit(const QString& token,
                                        const QString& sessionId) {
    return queryAudit(token, sessionId, QJsonObject());
}

QJsonObject BackendServices::exportVersion(const QString& token,
                                           const QJsonObject& request) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "export", false)) {
        return forbidden("export");
    }

    CollabSessionInfo session;
    const std::string sessionId = stringValue(request, "sessionId").toStdString();
    if (!repository_.getSessionInfo(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    ExportRequest exportRequest;
    exportRequest.drawingId = stringValue(request, "drawingId").toStdString();
    exportRequest.revision = static_cast<int64_t>(intValue(request, "revision"));
    exportRequest.format = static_cast<ExportFormat>(intValue(request, "format"));
    exportRequest.destination = stringValue(request, "destination").toStdString();
    exportRequest.requestedBy = user.value("userId").toString().toStdString();

    ExportRecord record;
    const CollabResult result = collab_.exportFormalVersion(session, exportRequest, record);
    QJsonObject object = collabResultObject(result);
    if (result.ok()) {
        object.insert("exportId", QString::fromStdString(record.exportId));
        object.insert("revision", static_cast<int>(record.revision));
        object.insert("contentHash", QString::fromStdString(record.contentHash));
    }
    return object;
}

QJsonObject BackendServices::listVersions(const QString& token,
                                          const QString& drawingId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "history", false)) {
        return forbidden("history");
    }

    std::vector<FormalVersion> versions;
    repository_.listFormalVersions(drawingId.toStdString(), versions);
    QJsonArray items;
    for (const FormalVersion& version : versions) {
        QJsonObject item;
        item.insert("revision", static_cast<int>(version.revision));
        item.insert("contentHash", QString::fromStdString(version.contentHash));
        item.insert("createdBy", QString::fromStdString(version.createdBy));
        item.insert("geometryJson", QString::fromStdString(version.geometryJson));
        item.insert("immutable", true);
        items.append(item);
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("drawingId", drawingId);
    object.insert("count", items.size());
    object.insert("versions", items);
    return object;
}

QJsonObject BackendServices::versionDiff(const QString& token,
                                         const QString& drawingId,
                                         int fromRevision, int toRevision) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "history", false)) {
        return forbidden("history");
    }

    FormalVersion from;
    FormalVersion to;
    if (!repository_.getFormalVersion(drawingId.toStdString(), fromRevision, from) ||
        !repository_.getFormalVersion(drawingId.toStdString(), toRevision, to)) {
        return errorObject(404, "VERSION_NOT_FOUND");
    }

    QJsonObject object;
    object.insert("status", "ok");
    object.insert("drawingId", drawingId);
    object.insert("fromRevision", fromRevision);
    object.insert("toRevision", toRevision);
    object.insert("fromHash", QString::fromStdString(from.contentHash));
    object.insert("toHash", QString::fromStdString(to.contentHash));
    object.insert("identical", from.contentHash == to.contentHash);
    object.insert("fromGeometry", QString::fromStdString(from.geometryJson));
    object.insert("toGeometry", QString::fromStdString(to.geometryJson));
    object.insert("readOnly", true);
    return object;
}

QJsonObject BackendServices::permissionMatrix(const QString& token) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    QJsonObject matrix;
    const QStringList roles{"readonly", "editor", "main_client", "admin"};
    const QStringList actions{"read", "execute", "save", "submit", "confirm",
                              "reject", "transfer", "export", "history", "audit",
                              "join", "session"};
    for (const QString& role : roles) {
        QJsonObject row;
        for (const QString& action : actions) {
            bool allowed = false;
            if (role == "readonly") {
                allowed = action == "read" || action == "history" ||
                          action == "audit" || action == "join";
            } else if (role == "editor") {
                allowed = action != "confirm" && action != "reject" && action != "transfer";
            } else {
                allowed = true;  // main_client / admin
            }
            row.insert(action, allowed);
        }
        matrix.insert(role, row);
    }

    QJsonObject object;
    object.insert("status", "ok");
    object.insert("matrix", matrix);
    object.insert("userRole", user.value("role").toString());
    return object;
}

QJsonObject BackendServices::sessionRole(const QString& token,
                                         const QString& sessionId,
                                         const QString& clientId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    CollabSessionInfo session;
    if (!repository_.getSessionInfo(sessionId.toStdString(), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    const bool mainClient = isMainClientFor(token, sessionId, clientId);
    const UserContext context = auth_.authenticateToken(token);
    AccessRole role = PermissionService::globalRole(context);
    if (mainClient && role == AccessRole::Editor) {
        role = AccessRole::MainClient;
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", sessionId);
    object.insert("userId", user.value("userId").toString());
    object.insert("clientId", clientId);
    object.insert("role", QString::fromLatin1(PermissionService::roleName(role)));
    object.insert("isMainClient", mainClient);
    object.insert("canConfirm", PermissionService::can(context, "confirm", mainClient));
    object.insert("canReject", PermissionService::can(context, "reject", mainClient));
    object.insert("canTransfer", PermissionService::can(context, "transfer", mainClient));
    object.insert("canSubmit", PermissionService::can(context, "submit", false));
    object.insert("canSave", PermissionService::can(context, "save", false));
    object.insert("canExport", PermissionService::can(context, "export", false));
    return object;
}

QJsonObject BackendServices::queryAudit(const QString& token,
                                        const QString& sessionId,
                                        const QJsonObject& filters) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(auth_.authenticateToken(token), "audit", false)) {
        return forbidden("audit");
    }

    const QString actionFilter = stringValue(filters, "action");
    const QString actorFilter = stringValue(filters, "actorUserId");
    const QString targetFilter = stringValue(filters, "targetId");
    bool okAction = true;
    const int actionNumber = actionFilter.isEmpty() ? -1 : actionFilter.toInt(&okAction);
    if (!actionFilter.isEmpty() && !okAction) {
        return errorObject(400, "INVALID_ACTION_FILTER");
    }

    QJsonArray records;
    for (const AuditRecord& record : repository_.auditRecords()) {
        if (record.sessionId != sessionId.toStdString()) continue;
        if (actionNumber >= 0 && static_cast<int>(record.action) != actionNumber) continue;
        if (!actorFilter.isEmpty() &&
            QString::fromStdString(record.actorUserId) != actorFilter) continue;
        if (!targetFilter.isEmpty() &&
            !QString::fromStdString(record.targetId).contains(targetFilter)) continue;

        QJsonObject item;
        item.insert("auditId", QString::fromStdString(record.auditId));
        item.insert("action", static_cast<int>(record.action));
        item.insert("actorUserId", QString::fromStdString(record.actorUserId));
        item.insert("actorClientId", QString::fromStdString(record.actorClientId));
        item.insert("targetId", QString::fromStdString(record.targetId));
        item.insert("timestamp", QString::fromStdString(record.timestamp));
        item.insert("detail", QString::fromStdString(record.detail));
        records.append(item);
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", sessionId);
    object.insert("count", records.size());
    object.insert("filters", filters);
    object.insert("records", records);
    return object;
}
