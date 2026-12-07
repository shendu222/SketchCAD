#include "BackendServices.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <vector>

#include "../src/core/DbConfigManager.h"
#include "../src/core/DrawingDb.h"
#include "MySQLClient.h"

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
      ai_(commands_, aiProvider_) {
    // M11：默认内存仓库；initDatabase() 按配置可切换到 MySQL 仓库。
    memoryRepository_ = std::make_unique<sketchcad::server::InMemoryCollabRepository>();
    activeRepository_ = memoryRepository_.get();
    collabOwned_ = std::make_unique<sketchcad::server::CollabServerService>(*activeRepository_);
    collab_ = collabOwned_.get();
}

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
    activeRepository_->insertFormalVersion(seed);
    activeRepository_->updateDrawingCurrentRevision("drawing-1", 7, "hash-7");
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
    const UserContext user = authenticate(token);
    if (!user.valid) return false;
    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) return false;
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
    object.insert("repositoryKind", repositoryKind_);
    return object;
}

QJsonObject BackendServices::requireUser(const QString& token) const {
    const UserContext user = authenticate(token);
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
    // 先尝试本地 JSON 用户（test_users.json 回退）
    UserContext user = auth_.login(username, password);
    if (!user.valid) {
        // 未命中 JSON 用户 → 尝试 MySQL users 表校验
        const UserContext mysqlUser = loginFromMySQL(username, password);
        if (mysqlUser.valid) {
            user = mysqlUser;
        }
    }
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

UserContext BackendServices::loginFromMySQL(const QString& username, const QString& password) const {
    UserContext result;
    MySQLClient& mysql = MySQLClient::instance();
    if (!mysql.isConnected()) {
        return result;
    }
    const QString sql = QStringLiteral(
        "SELECT user_id, role FROM users WHERE username='%1' AND password='%2'")
        .arg(mysql.escape(username), mysql.escape(password));
    const QVector<QStringList> rows = mysql.query(sql);
    if (!rows.isEmpty()) {
        result.valid = true;
        result.userId = rows.first().value(0);
        result.username = username;
        result.role = rows.first().value(1);
        // 与 JSON 用户一致：MySQL 用户使用 username 作为 token（HTTP 层以 token 反查）
        result.token = username;
    }
    return result;
}

UserContext BackendServices::authenticate(const QString& token) const {
    // 1) JSON 测试用户（既有路径）——注意此处必须是 auth_.authenticateToken，
    //    调 authenticate() 会造成无限递归（栈溢出崩溃）。
    UserContext user = auth_.authenticateToken(token);
    if (user.valid) return user;
    // 2) MySQL 通道：loginFromMySQL 生成 token = username，按 username 回源
    MySQLClient& mysql = MySQLClient::instance();
    if (!mysql.isConnected() || token.isEmpty()) return UserContext{};
    const QVector<QStringList> rows = mysql.query(QStringLiteral(
        "SELECT user_id, username, role FROM users WHERE username='%1'")
        .arg(mysql.escape(token)));
    if (rows.isEmpty()) return UserContext{};
    UserContext restored;
    restored.valid = true;
    restored.userId = rows.first().value(0);
    restored.username = rows.first().value(1);
    restored.role = rows.first().value(2);
    restored.token = token;
    return restored;
}

void BackendServices::initDatabase() {
    // 1) DrawingDb（QSqlDatabase 路径）：读取 ~/SketchCAD/db_config.json 并连接，
    //    供图档/模板存档使用。QMYSQL 插件缺失时 connect() 失败并静默降级。
    SketchCAD::DrawingDb* db = SketchCAD::DrawingDb::instance();
    if (!db->loadConfigFromFile()) {
        qInfo() << "[INFO] db config absent/invalid, default SQLite:"
                << SketchCAD::DrawingDb::defaultDbPath();
    }
    if (db->connect()) {
        qInfo() << "[INFO] drawing db connected:" << db->driver() << db->dbName() << db->dbPath();
    } else {
        qWarning() << "[WARN] drawing db connect failed (degrade to file storage):"
                   << db->lastError();
    }

    // 2) 协同工作库（collab 段）：从【工具>选项>数据库配置】的统一配置读取，
    //    与图纸库分离；仅 enabled=true 且 QMYSQL 时启用，缺配置/连接失败则优雅降级。
    SketchCAD::DbConfigManager* config = SketchCAD::DbConfigManager::instance();
    const SketchCAD::DbConnectionConfig& collabCfg = config->collab();
    if (!collabCfg.enabled || collabCfg.driver != QStringLiteral("QMYSQL")) {
        qInfo() << "[INFO] collab database disabled (degrade to JSON users / in-memory repository)";
        return;
    }
    MySQLClient& mysql = MySQLClient::instance();
    QString err;
    if (!mysql.open(collabCfg.host, collabCfg.port, collabCfg.dbName,
                    collabCfg.user, collabCfg.pass, &err)) {
        qWarning() << "[WARN] mysql auth channel unavailable (degrade to JSON users):" << err;
        return;
    }
    qInfo() << "[INFO] collab database connected:"
            << collabCfg.host << collabCfg.port << collabCfg.dbName;

    // 协同数据库启用时即使用 MySQL 仓库（统一配置驱动）；
    // 环境变量 SKETCHCAD_COLLAB_REPOSITORY=mysql 保留为向后兼容开关。
    // 切换失败 → 保持内存仓库（既有降级行为不变）。
    const QByteArray repoChoice = qgetenv("SKETCHCAD_COLLAB_REPOSITORY");
    if (collabCfg.enabled || repoChoice == "mysql") {
        mysqlRepository_ = std::make_unique<sketchcad::server::MySQLCollabRepository>();
        QString schemaError;
        if (!mysqlRepository_->ensureSchema(&schemaError)) {
            qWarning() << "[WARN] mysql collab repository schema failed (stay memory):" << schemaError;
        } else {
            activeRepository_ = mysqlRepository_.get();
            collabOwned_ = std::make_unique<sketchcad::server::CollabServerService>(*activeRepository_);
    collab_ = collabOwned_.get();
            repositoryKind_ = QStringLiteral("mysql");
            // 迁移后的 drawing-1 若尚无正式版本，补种 seed（不覆盖历史版本）。
            sketchcad::server::FormalVersion seed;
            if (!activeRepository_->getLatestFormalVersion("drawing-1", seed)) {
                seed.drawingId = "drawing-1";
                seed.revision = 7;
                seed.geometryJson = R"({"elements":[]})";
                seed.contentHash = "hash-7";
                seed.createdBy = "seed";
                activeRepository_->insertFormalVersion(seed);
                activeRepository_->updateDrawingCurrentRevision("drawing-1", 7, "hash-7");
            }
            qInfo() << "[INFO] collab repository switched to MySQL (immutable history enabled)";
        }
    }

    // 建表与 schema 调和（users / collab_sessions）。
    // 001 迁移的规范列为 snake_case（user_id/session_id/...），认证通道历史实现曾用
    // camelCase（userId/sessionId/...），同库双 schema 按先建者生效、另一侧查询与外键落空
    // （FK → users(user_id) / collab_sessions(session_id) 报 3734/1054）。统一策略：
    // 规范列名为唯一事实，认证所需列守卫补列，迁移先建与认证先建两种顺序均收敛到同一 schema。
    mysql.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS users ("
        "user_id VARCHAR(64) NOT NULL PRIMARY KEY,"
        "display_name VARCHAR(255) NOT NULL DEFAULT '',"
        "username VARCHAR(64) NOT NULL UNIQUE,"
        "password VARCHAR(128) NOT NULL DEFAULT '',"
        "role VARCHAR(20) NOT NULL DEFAULT 'viewer',"
        "created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4"));
    // 已存在的 001 式 users 表（无认证列）：守卫补列。username 以 NULL 唯一补列，
    // 既有行不冲突（多 NULL 不违反唯一约束）；display_name 放宽默认值供种子 INSERT 使用。
    auto columnExists = [&mysql](const QString& table, const QString& column) {
        return mysql.queryScalar(QStringLiteral(
            "SELECT COUNT(*) FROM information_schema.COLUMNS "
            "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '%1' AND COLUMN_NAME = '%2'")
            .arg(table, column)) != QStringLiteral("0");
    };
    if (!columnExists(QStringLiteral("users"), QStringLiteral("username")))
        mysql.exec(QStringLiteral("ALTER TABLE users ADD COLUMN username VARCHAR(64) NULL UNIQUE"));
    if (!columnExists(QStringLiteral("users"), QStringLiteral("password")))
        mysql.exec(QStringLiteral("ALTER TABLE users ADD COLUMN password VARCHAR(128) NOT NULL DEFAULT ''"));
    if (!columnExists(QStringLiteral("users"), QStringLiteral("role")))
        mysql.exec(QStringLiteral("ALTER TABLE users ADD COLUMN role VARCHAR(20) NOT NULL DEFAULT 'viewer'"));
    if (columnExists(QStringLiteral("users"), QStringLiteral("display_name")))
        mysql.exec(QStringLiteral("ALTER TABLE users MODIFY COLUMN display_name VARCHAR(255) NOT NULL DEFAULT ''"));
    // collab_sessions：列名/类型与 001 对齐（session_id VARCHAR(64) 等），认证通道先建表时
    // 后续 001 外键不因名称/长度错位失败。此处不建外键（全新库 drawings/users 可能尚不
    // 存在）；迁移先建时由 001 的 CREATE 提供完整约束，本语句自动让位。
    mysql.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS collab_sessions ("
        "session_id VARCHAR(64) NOT NULL PRIMARY KEY,"
        "drawing_id VARCHAR(64) NOT NULL,"
        "main_client_id VARCHAR(64) NOT NULL,"
        "main_user_id VARCHAR(64) NOT NULL,"
        "created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "updated_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,"
        "KEY idx_sessions_drawing (drawing_id)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4"));

    // users 表为空时种子三端测试账号（userId 与 JSON 测试用户一致，协同外键 main_user_id 可命中）
    const QString count = mysql.queryScalar(QStringLiteral("SELECT COUNT(*) FROM users"));
    if (count == QStringLiteral("0")) {
        mysql.exec(QStringLiteral(
            "INSERT INTO users (user_id, username, password, role) VALUES "
            "('u-admin','admin','test-admin','admin'),"
            "('u-editor','editor','test-editor','editor'),"
            "('u-viewer','viewer','test-viewer','viewer'),"
            "('u-sketchcad','sketchcad_user','123456','viewer')"));
        qInfo() << "[INFO] seeded default users into MySQL users table";
    }
}

bool BackendServices::ensureSession(const QString& sessionId,
                                    CollabSessionInfo& outSession) {
    // 1) 内存优先
    if (activeRepository_->getSessionInfo(sessionId.toStdString(), outSession)) {
        return true;
    }
    // 2) 内存未命中 → MySQL collab_sessions 回源（后端重启恢复 / 跨端共享）
    MySQLClient& mysql = MySQLClient::instance();
    if (!mysql.isConnected()) {
        return false;
    }
    const QVector<QStringList> rows = mysql.query(QStringLiteral(
        "SELECT session_id, drawing_id, main_client_id, main_user_id FROM collab_sessions "
        "WHERE session_id='%1'").arg(mysql.escape(sessionId)));
    if (rows.isEmpty()) {
        return false;
    }
    CollabSessionInfo session;
    session.sessionId = rows.first().value(0).toStdString();
    session.drawingId = rows.first().value(1).toStdString();
    session.mainClient.clientId = rows.first().value(2).toStdString();
    session.mainClient.userId = rows.first().value(3).toStdString();
    session.mainClient.grantedAt = "mysql-restored";
    // 版本信息以内存正式版本表的最新记录为准（collab_sessions 不含 revision 序列）
    FormalVersion latest;
    if (activeRepository_->getLatestFormalVersion(session.drawingId, latest)) {
        session.version.drawingId = latest.drawingId;
        session.version.revision = latest.revision;
        session.version.contentHash = latest.contentHash;
    }
    session.role = sketchcad::collab::SessionRole::Editor;
    // 回填内存，后续请求直接命中
    activeRepository_->upsertSessionInfo(session);
    outSession = session;
    return true;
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
    if (!PermissionService::can(authenticate(token), "execute", false)) {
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
    if (!PermissionService::can(authenticate(token), "execute", false)) {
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
    if (!PermissionService::can(authenticate(token), "save", false)) {
        return forbidden("save");
    }

    FormalVersion version;
    version.drawingId = drawingId.toStdString();
    version.revision = revision;
    version.geometryJson = geometryJson.toStdString();
    version.contentHash = contentHash.toStdString();
    version.createdBy = user.value("userId").toString().toStdString();

    if (!activeRepository_->insertFormalVersion(version) ||
        !activeRepository_->updateDrawingCurrentRevision(version.drawingId, revision,
                                                   version.contentHash)) {
        return errorObject(409, "VERSION_CONFLICT");
    }

    // M10：正式版本变更广播（无会话归属，广播给所有 SSE 客户端）
    {
        QJsonObject payload;
        payload.insert(QStringLiteral("drawingId"), drawingId);
        payload.insert(QStringLiteral("revision"), revision);
        payload.insert(QStringLiteral("contentHash"), contentHash);
        payload.insert(QStringLiteral("createdBy"), user.value(QStringLiteral("userId")));
        events_.publish(QString(), CollabEventBus::Version, payload);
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
    if (!activeRepository_->getFormalVersion(drawingId.toStdString(), revision, version)) {
        return errorObject(404, "VERSION_NOT_FOUND");
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("drawingId", drawingId);
    object.insert("revision", static_cast<int>(version.revision));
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
    if (!PermissionService::can(authenticate(token), "session", false)) {
        return forbidden("session");
    }

    FormalVersion current;
    if (!activeRepository_->getLatestFormalVersion(drawingId.toStdString(), current)) {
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

    if (!activeRepository_->upsertSessionInfo(session)) {
        return errorObject(400, "INVALID_SESSION");
    }

    // ── MySQL 持久化同步：会话创建后将关键信息写入 collab_sessions 表（snake_case 规范列，
    //    与 001/MySQL 仓库一致；规范 schema 无 status 列，去除。MySQL 仓库模式下上行
    //    upsertSessionInfo 已写全字段，此处 ON DUPLICATE 仅同值刷新，无冲突）──
    MySQLClient& mysql = MySQLClient::instance();
    if (mysql.isConnected()) {
        mysql.exec(QStringLiteral(
            "INSERT INTO collab_sessions (session_id, drawing_id, main_client_id, main_user_id) "
            "VALUES ('%1','%2','%3','%4') "
            "ON DUPLICATE KEY UPDATE drawing_id=VALUES(drawing_id), "
            "main_client_id=VALUES(main_client_id), main_user_id=VALUES(main_user_id)")
            .arg(mysql.escape(sessionId), mysql.escape(drawingId),
                 mysql.escape(mainClientId), mysql.escape(mainUserId)));
    }
    // ────────────────────────────────────────────────────────────────────────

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
    if (!PermissionService::can(authenticate(token), "submit", false)) {
        return forbidden("submit");
    }

    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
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
    const CollabResult result = collab_->submitChange(session, identity, record, outChangeId);
    QJsonObject object = collabResultObject(result);
    object.insert("changeId", QString::fromStdString(outChangeId));
    if (result.ok()) {
        // M10：待确认提交广播——B 端无需等 1200ms 轮询即可看到图层。
        QJsonObject payload;
        payload.insert(QStringLiteral("changeId"), object.value(QStringLiteral("changeId")));
        payload.insert(QStringLiteral("authorUserId"), user.value(QStringLiteral("userId")));
        payload.insert(QStringLiteral("authorClientId"), stringValue(change, QStringLiteral("clientId")));
        payload.insert(QStringLiteral("layerId"), stringValue(change, QStringLiteral("layerId")));
        payload.insert(QStringLiteral("expectedRevision"), intValue(change, QStringLiteral("expectedRevision")));
        events_.publish(sessionId, CollabEventBus::Pending, payload);
    }
    return object;
}

QJsonObject BackendServices::confirmChange(const QString& token,
                                           const QString& sessionId,
                                           const QString& changeId,
                                           const QString& clientId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    const UserContext context = authenticate(token);
    const bool isMain = isMainClientFor(token, sessionId, clientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "confirm", isMain || adminOverride)) {
        return forbidden("confirm");
    }

    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    MainClientInfo reviewer;
    reviewer.userId = context.userId.toStdString();
    reviewer.clientId = clientId.toStdString();
    reviewer.grantedAt = session.mainClient.grantedAt;

    QJsonObject result = collabResultObject(
        collab_->confirmChange(session, changeId.toStdString(), reviewer, adminOverride));
    if (result.value("status").toString() == "ok") {
        int64_t newRevision = session.version.revision + 1;
        FormalVersion latest;
        if (activeRepository_->getLatestFormalVersion(session.drawingId, latest)) {
            newRevision = latest.revision;   // 权威：confirm 已推进的正式版本
            CollabSessionInfo updated = session;
            updated.version.revision = latest.revision;
            updated.version.contentHash = latest.contentHash;
            activeRepository_->upsertSessionInfo(updated);
        }
        // M10：确认 + 正式版本变更广播；三端可即时追平 revision。
        QJsonObject confirmPayload;
        confirmPayload.insert(QStringLiteral("changeId"), changeId);
        confirmPayload.insert(QStringLiteral("reviewerUserId"), user.value(QStringLiteral("userId")));
        confirmPayload.insert(QStringLiteral("revision"), static_cast<int>(newRevision));
        events_.publish(sessionId, CollabEventBus::Confirm, confirmPayload);
        QJsonObject versionPayload;
        versionPayload.insert(QStringLiteral("drawingId"),
                              QString::fromStdString(session.drawingId));
        versionPayload.insert(QStringLiteral("revision"), static_cast<int>(newRevision));
        events_.publish(sessionId, CollabEventBus::Version, versionPayload);
    }
    return result;
}

QJsonObject BackendServices::rejectChange(const QString& token,
                                          const QString& sessionId,
                                          const QString& changeId,
                                          const QString& clientId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    const UserContext context = authenticate(token);
    const bool isMain = isMainClientFor(token, sessionId, clientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "reject", isMain || adminOverride)) {
        return forbidden("reject");
    }

    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    MainClientInfo reviewer;
    reviewer.userId = context.userId.toStdString();
    reviewer.clientId = clientId.toStdString();
    reviewer.grantedAt = session.mainClient.grantedAt;

    QJsonObject result = collabResultObject(
        collab_->rejectChange(session, changeId.toStdString(), reviewer, adminOverride));
    if (result.value(QStringLiteral("status")).toString() == QStringLiteral("ok")) {
        QJsonObject payload;
        payload.insert(QStringLiteral("changeId"), changeId);
        payload.insert(QStringLiteral("reviewerUserId"), user.value(QStringLiteral("userId")));
        events_.publish(sessionId, CollabEventBus::Reject, payload);
    }
    return result;
}

QJsonObject BackendServices::getSession(const QString& token,
                                        const QString& sessionId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    // M10：revision 以仓库正式版本为权威——saveDocument 直接推进正式版本时，
    // session.version 缓存不更新，若在此返回缓存会让客户端重新追平到旧 revision，
    // 进而用过期 expectedRevision 提交而误报 Conflict。
    int64_t authoritativeRevision = session.version.revision;
    FormalVersion latest;
    if (activeRepository_->getLatestFormalVersion(session.drawingId, latest)) {
        authoritativeRevision = latest.revision;
    }
    QJsonObject object;
    object.insert("status", "ok");
    object.insert("sessionId", QString::fromStdString(session.sessionId));
    object.insert("drawingId", QString::fromStdString(session.drawingId));
    object.insert("revision", static_cast<int>(authoritativeRevision));
    object.insert("mainClientId", QString::fromStdString(session.mainClient.clientId));
    object.insert("mainUserId", QString::fromStdString(session.mainClient.userId));
    return object;
}

QJsonObject BackendServices::listPendingChanges(const QString& token,
                                                const QString& sessionId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;

    std::vector<PendingChangeRecord> changes;
    if (!activeRepository_->listPendingChanges(sessionId.toStdString(), changes)) {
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
    const UserContext context = authenticate(token);
    const QString callerClientId = stringValue(request, "clientId");
    const bool isMain = isMainClientFor(token, sessionId, callerClientId);
    const bool adminOverride =
        !isMain && PermissionService::globalRole(context) == AccessRole::Admin;
    if (!PermissionService::can(context, "transfer", isMain || adminOverride)) {
        return forbidden("transfer");
    }

    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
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

    QJsonObject result = collabResultObject(
        collab_->transferMainClient(session, reviewer, next, adminOverride));
    if (result.value(QStringLiteral("status")).toString() == QStringLiteral("ok")) {
        QJsonObject payload;
        payload.insert(QStringLiteral("sessionId"), sessionId);
        payload.insert(QStringLiteral("mainClientId"),
                       QString::fromStdString(next.clientId));
        payload.insert(QStringLiteral("mainUserId"), QString::fromStdString(next.userId));
        payload.insert(QStringLiteral("previousClientId"),
                       QString::fromStdString(reviewer.clientId));
        events_.publish(sessionId, CollabEventBus::Transfer, payload);
    }
    return result;
}

QJsonObject BackendServices::queryAudit(const QString& token,
                                        const QString& sessionId) {
    return queryAudit(token, sessionId, QJsonObject());
}

QJsonObject BackendServices::exportVersion(const QString& token,
                                           const QJsonObject& request) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(authenticate(token), "export", false)) {
        return forbidden("export");
    }

    CollabSessionInfo session;
    const std::string sessionId = stringValue(request, "sessionId").toStdString();
    if (!ensureSession(QString::fromStdString(sessionId), session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }

    ExportRequest exportRequest;
    exportRequest.drawingId = stringValue(request, "drawingId").toStdString();
    exportRequest.revision = static_cast<int64_t>(intValue(request, "revision"));
    exportRequest.format = static_cast<ExportFormat>(intValue(request, "format"));
    exportRequest.destination = stringValue(request, "destination").toStdString();
    exportRequest.requestedBy = user.value("userId").toString().toStdString();

    ExportRecord record;
    const CollabResult result = collab_->exportFormalVersion(session, exportRequest, record);
    QJsonObject object = collabResultObject(result);
    if (result.ok()) {
        object.insert("exportId", QString::fromStdString(record.exportId));
        object.insert("revision", static_cast<int>(record.revision));
        object.insert("contentHash", QString::fromStdString(record.contentHash));
        object.insert("source", QString::fromStdString(record.source));
        object.insert("exportedAt", QString::fromStdString(record.exportedAt));
        object.insert("requestedBy", QString::fromStdString(record.requestedBy));
        QJsonObject payload;
        payload.insert(QStringLiteral("exportId"), object.value(QStringLiteral("exportId")));
        payload.insert(QStringLiteral("revision"), object.value(QStringLiteral("revision")));
        payload.insert(QStringLiteral("format"), static_cast<int>(exportRequest.format));
        payload.insert(QStringLiteral("requestedBy"), user.value(QStringLiteral("userId")));
        events_.publish(QString::fromStdString(sessionId), CollabEventBus::Export, payload);
    }
    return object;
}

QJsonObject BackendServices::listVersions(const QString& token,
                                          const QString& drawingId) {
    const QJsonObject user = requireUser(token);
    if (!user.value("valid").toBool()) return user;
    if (!PermissionService::can(authenticate(token), "history", false)) {
        return forbidden("history");
    }

    std::vector<FormalVersion> versions;
    activeRepository_->listFormalVersions(drawingId.toStdString(), versions);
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
    if (!PermissionService::can(authenticate(token), "history", false)) {
        return forbidden("history");
    }

    FormalVersion from;
    FormalVersion to;
    if (!activeRepository_->getFormalVersion(drawingId.toStdString(), fromRevision, from) ||
        !activeRepository_->getFormalVersion(drawingId.toStdString(), toRevision, to)) {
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
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    const bool mainClient = isMainClientFor(token, sessionId, clientId);
    const UserContext context = authenticate(token);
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
    if (!PermissionService::can(authenticate(token), "audit", false)) {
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
    const std::vector<AuditRecord> auditRows = activeRepository_->listAudits(sessionId.toStdString());
    for (const AuditRecord& record : auditRows) {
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

// ---------------------------------------------------------------------------
// M10：presence 可见性（易失内存态，不入正式版本、不产生审计）
// ---------------------------------------------------------------------------
QJsonObject BackendServices::getPresence(const QString& token, const QString& sessionId) {
    if (!requireUser(token).value(QStringLiteral("valid")).toBool()) {
        return errorObject(401, "UNAUTHORIZED");
    }
    QJsonObject object = events_.getPresence(sessionId);
    object.insert(QStringLiteral("status"), QStringLiteral("ok"));
    object.insert(QStringLiteral("sessionId"), sessionId);
    object.insert(QStringLiteral("memberCount"), events_.memberCount(sessionId));
    return object;
}

QJsonObject BackendServices::publishPresence(const QString& token, const QString& sessionId,
                                             const QJsonObject& presence) {
    const QJsonObject user = requireUser(token);
    if (!user.value(QStringLiteral("valid")).toBool()) {
        return errorObject(401, "UNAUTHORIZED");
    }
    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    // clientId 取 cursors/selections/drafts 中任一条的 self clientId；
    // 若前端只上报 members，则回退为 userId（同一用户多端以 userId 合并）。
    QString clientId;
    for (const QString& key : {QStringLiteral("cursors"), QStringLiteral("selections"),
                               QStringLiteral("drafts")}) {
        const QJsonArray items = presence.value(key).toArray();
        if (!items.isEmpty()) {
            clientId = items.first().toObject().value(QStringLiteral("clientId")).toString();
            break;
        }
    }
    if (clientId.isEmpty()) clientId = presence.value(QStringLiteral("members")).toArray().first().toString();
    if (clientId.isEmpty()) clientId = user.value(QStringLiteral("userId")).toString();
    events_.setPresence(sessionId, clientId, presence);
    QJsonObject object;
    object.insert(QStringLiteral("status"), QStringLiteral("ok"));
    object.insert(QStringLiteral("sessionId"), sessionId);
    object.insert(QStringLiteral("clientId"), clientId);
    return object;
}

QJsonObject BackendServices::publishDraft(const QString& token, const QString& sessionId,
                                          const QString& clientId, const QJsonArray& elements) {
    const QJsonObject user = requireUser(token);
    if (!user.value(QStringLiteral("valid")).toBool()) {
        return errorObject(401, "UNAUTHORIZED");
    }
    CollabSessionInfo session;
    if (!ensureSession(sessionId, session)) {
        return errorObject(404, "SESSION_NOT_FOUND");
    }
    if (clientId.isEmpty()) {
        return errorObject(400, "CLIENT_ID_REQUIRED");
    }
    events_.setDraft(sessionId, clientId, elements);
    QJsonObject object;
    object.insert(QStringLiteral("status"), QStringLiteral("ok"));
    object.insert(QStringLiteral("sessionId"), sessionId);
    object.insert(QStringLiteral("clientId"), clientId);
    object.insert(QStringLiteral("elementCount"), elements.size());
    return object;
}
