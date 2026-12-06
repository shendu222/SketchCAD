#include "MySQLCollabRepository.h"

#include <QDateTime>
#include <QDebug>
#include <QSqlDatabase>

#include "MySQLClient.h"

namespace sketchcad {
namespace server {

namespace {
QString q(const std::string& s) { return QString::fromStdString(s); }
QString escapeText(MySQLClient& db, const QString& s) { return "'" + db.escape(s) + "'"; }
QString actionToString(int action) { return QString::number(action); }
int actionFromString(const QString& s) { return s.toInt(); }
// 审计/导出时间戳来自 CollabServerService::stampAudit 的 ISO 8601 带 Z 后缀字符串
// （如 2026-12-05T12:34:56Z），MySQL DATETIME 严格模式拒收（错误 1292）。
// 在持久化边界去掉 Z 后缀归一化；T 分隔符 MySQL 接受，无需转换。
QString toMysqlDateTime(const QString& timestamp) {
    QString out = timestamp;
    if (!out.isEmpty() && (out.back() == QLatin1Char('Z') || out.back() == QLatin1Char('z'))) {
        out.chop(1);
    }
    return out;
}
}

MySQLCollabRepository::MySQLCollabRepository() = default;
MySQLCollabRepository::~MySQLCollabRepository() = default;

bool MySQLCollabRepository::isUsable() const {
    return MySQLClient::instance().isConnected();
}

bool MySQLCollabRepository::exec(const QString& sql) {
    QString err;
    if (!MySQLClient::instance().exec(sql, &err)) {
        lastError_ = err.isEmpty() ? sql : err;
        return false;
    }
    return true;
}

QVector<QStringList> MySQLCollabRepository::select(const QString& sql) {
    QString err;
    QVector<QStringList> rows = MySQLClient::instance().query(sql, &err);
    if (!err.isEmpty()) lastError_ = err;
    return rows;
}

QString MySQLCollabRepository::scalar(const QString& sql) {
    return MySQLClient::instance().queryScalar(sql);
}

bool MySQLCollabRepository::ensureSchema(QString* error) {
    if (!isUsable()) {
        if (error) *error = QStringLiteral("MySQL client not connected");
        return false;
    }
    // 001/002 已定义主体；这里只补充后端运行时需要的列（幂等 ADD COLUMN）。
    // 用 information_schema 判断，避免重复 ALTER 报错。
    auto addColumn = [this](const QString& table, const QString& column,
                            const QString& definition) -> bool {
        const QString check = QStringLiteral(
            "SELECT COUNT(*) FROM information_schema.COLUMNS "
            "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = '%1' AND COLUMN_NAME = '%2'")
            .arg(table, column);
        if (scalar(check) != QStringLiteral("0")) return true;
        return exec(QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, column, definition));
    };
    // 会话版本快照（getSession 权威 revision 的来源）
    if (!addColumn(QStringLiteral("collab_sessions"), QStringLiteral("revision"),
                   QStringLiteral("BIGINT NOT NULL DEFAULT 0"))) { if (error) *error = lastError_; return false; }
    if (!addColumn(QStringLiteral("collab_sessions"), QStringLiteral("content_hash"),
                   QStringLiteral("VARCHAR(128) NOT NULL DEFAULT ''"))) { if (error) *error = lastError_; return false; }
    if (!addColumn(QStringLiteral("collab_sessions"), QStringLiteral("granted_at"),
                   QStringLiteral("VARCHAR(64) NOT NULL DEFAULT ''"))) { if (error) *error = lastError_; return false; }
    if (!addColumn(QStringLiteral("collab_sessions"), QStringLiteral("role"),
                   QStringLiteral("VARCHAR(32) NOT NULL DEFAULT 'editor'"))) { if (error) *error = lastError_; return false; }
    // pending_changes 的 content_hash（M9 四字段契约）
    if (!addColumn(QStringLiteral("pending_changes"), QStringLiteral("content_hash"),
                   QStringLiteral("VARCHAR(128) NOT NULL DEFAULT ''"))) { if (error) *error = lastError_; return false; }
    // formal_geometry 的 created_by（复核审计字段）
    if (!addColumn(QStringLiteral("formal_geometry"), QStringLiteral("created_by"),
                   QStringLiteral("VARCHAR(64) NOT NULL DEFAULT ''"))) { if (error) *error = lastError_; return false; }
    // 导出来源（M11：区分正式版本导出与待确认图层）
    if (!addColumn(QStringLiteral("export_records"), QStringLiteral("source"),
                   QStringLiteral("VARCHAR(32) NOT NULL DEFAULT 'formal_version'"))) { if (error) *error = lastError_; return false; }
    return true;
}

bool MySQLCollabRepository::beginTransaction() {
    if (inTransaction_ || !isUsable()) return false;
    if (!exec(QStringLiteral("START TRANSACTION"))) return false;
    inTransaction_ = true;
    return true;
}

bool MySQLCollabRepository::commit() {
    if (!inTransaction_) return false;
    if (!exec(QStringLiteral("COMMIT"))) return false;
    inTransaction_ = false;
    ++commitCount_;
    return true;
}

bool MySQLCollabRepository::rollback() {
    if (!inTransaction_) return false;
    if (!exec(QStringLiteral("ROLLBACK"))) return false;
    inTransaction_ = false;
    ++rollbackCount_;
    return true;
}

bool MySQLCollabRepository::ensureParents(const QString& drawingId, const QString& sessionId) {
    MySQLClient& db = MySQLClient::instance();
    if (!exec(QStringLiteral("INSERT IGNORE INTO drawings (drawing_id, title, current_revision, content_hash) VALUES (")
              + escapeText(db, drawingId) + QStringLiteral(", ")
              + escapeText(db, drawingId) + QStringLiteral(", 0, '')"))) return false;
    // drawing-1 的 seed revision=7 由 BackendServices 在初始化时写入，这里不覆盖。
    if (sessionId.isEmpty()) return true;
    // session 父行在 upsertSessionInfo 内插入；这里仅保证 drawing 存在。
    return true;
}

bool MySQLCollabRepository::upsertSessionInfo(const sketchcad::collab::CollabSessionInfo& session) {
    MySQLClient& db = MySQLClient::instance();
    const QString sid = q(session.sessionId);
    const QString did = q(session.drawingId);
    if (sid.isEmpty() || !ensureParents(did, sid)) return false;
    const QString sql = QStringLiteral(
        "INSERT INTO collab_sessions (session_id, drawing_id, main_client_id, main_user_id, "
        "revision, content_hash, granted_at, role) VALUES (")
        + escapeText(db, sid) + QStringLiteral(",") + escapeText(db, did) + QStringLiteral(",")
        + escapeText(db, q(session.mainClient.clientId)) + QStringLiteral(",")
        + escapeText(db, q(session.mainClient.userId)) + QStringLiteral(",")
        + QString::number(session.version.revision) + QStringLiteral(",")
        + escapeText(db, q(session.version.contentHash)) + QStringLiteral(",")
        + escapeText(db, q(session.mainClient.grantedAt)) + QStringLiteral(",")
        + escapeText(db, QStringLiteral("editor")) + QStringLiteral(") ")
        + QStringLiteral("ON DUPLICATE KEY UPDATE drawing_id=VALUES(drawing_id), "
                         "main_client_id=VALUES(main_client_id), main_user_id=VALUES(main_user_id), "
                         "revision=VALUES(revision), content_hash=VALUES(content_hash), "
                         "granted_at=VALUES(granted_at)");
    return exec(sql);
}

bool MySQLCollabRepository::getSessionInfo(const std::string& sessionId,
                                           sketchcad::collab::CollabSessionInfo& out) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT session_id, drawing_id, main_client_id, main_user_id, revision, content_hash, granted_at "
        "FROM collab_sessions WHERE session_id = ") + escapeText(db, q(sessionId)));
    if (rows.isEmpty() || rows.first().size() < 7) return false;
    const QStringList& r = rows.first();
    out.sessionId = r[0].toStdString();
    out.drawingId = r[1].toStdString();
    out.mainClient.clientId = r[2].toStdString();
    out.mainClient.userId = r[3].toStdString();
    out.version.drawingId = r[1].toStdString();
    out.version.revision = r[4].toLongLong();
    out.version.contentHash = r[5].toStdString();
    out.mainClient.grantedAt = r[6].toStdString();
    out.role = sketchcad::collab::SessionRole::Editor;
    return true;
}

bool MySQLCollabRepository::getFormalVersion(const std::string& drawingId, int64_t revision,
                                             FormalVersion& out) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT g.drawing_id, g.revision, g.geometry_json, g.content_hash, COALESCE(g.created_by, '') "
        "FROM formal_geometry g WHERE g.drawing_id = ") + escapeText(db, q(drawingId))
        + QStringLiteral(" AND g.revision = ") + QString::number(revision));
    if (rows.isEmpty() || rows.first().size() < 5) return false;
    const QStringList& r = rows.first();
    out.drawingId = r[0].toStdString();
    out.revision = r[1].toLongLong();
    out.geometryJson = r[2].toStdString();
    out.contentHash = r[3].toStdString();
    out.createdBy = r[4].toStdString();
    return true;
}

bool MySQLCollabRepository::getLatestFormalVersion(const std::string& drawingId,
                                                   FormalVersion& out) {
    MySQLClient& db = MySQLClient::instance();
    const QString rev = scalar(QStringLiteral("SELECT current_revision FROM drawings WHERE drawing_id = ")
                               + escapeText(db, q(drawingId)));
    if (rev.isEmpty()) return false;
    return getFormalVersion(drawingId, rev.toLongLong(), out);
}

bool MySQLCollabRepository::listFormalVersions(const std::string& drawingId,
                                               std::vector<FormalVersion>& out) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT g.drawing_id, g.revision, g.geometry_json, g.content_hash, COALESCE(g.created_by, '') "
        "FROM formal_geometry g WHERE g.drawing_id = ") + escapeText(db, q(drawingId))
        + QStringLiteral(" ORDER BY g.revision ASC"));
    out.clear();
    for (const QStringList& r : rows) {
        if (r.size() < 5) continue;
        FormalVersion v;
        v.drawingId = r[0].toStdString();
        v.revision = r[1].toLongLong();
        v.geometryJson = r[2].toStdString();
        v.contentHash = r[3].toStdString();
        v.createdBy = r[4].toStdString();
        out.push_back(v);
    }
    return true;
}

bool MySQLCollabRepository::insertFormalVersion(const FormalVersion& version) {
    MySQLClient& db = MySQLClient::instance();
    const QString did = q(version.drawingId);
    if (!ensureParents(did, QString())) return false;
    const QString versionId = QStringLiteral("ver-%1-%2").arg(did).arg(version.revision);
    const QString geometryId = QStringLiteral("geo-%1-%2").arg(did).arg(version.revision);
    // 双重保证：① UNIQUE(drawing_id, revision)；② 触发器禁止 UPDATE/DELETE。
    // version_id/geometry_id 也唯一：重复插入整条事务失败，上层回滚。
    if (!exec(QStringLiteral(
        "INSERT INTO drawing_versions (version_id, drawing_id, revision, created_by) VALUES (")
        + escapeText(db, versionId) + QStringLiteral(",") + escapeText(db, did)
        + QStringLiteral(",") + QString::number(version.revision) + QStringLiteral(",")
        + escapeText(db, q(version.createdBy)) + QStringLiteral(")"))) return false;
    if (!exec(QStringLiteral(
        "INSERT INTO formal_geometry (geometry_id, drawing_id, revision, geometry_json, content_hash, created_by) VALUES (")
        + escapeText(db, geometryId) + QStringLiteral(",") + escapeText(db, did)
        + QStringLiteral(",") + QString::number(version.revision) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(version.geometryJson)) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(version.contentHash)) + QStringLiteral(",")
        + escapeText(db, q(version.createdBy)) + QStringLiteral(")"))) return false;
    return true;
}

bool MySQLCollabRepository::updateDrawingCurrentRevision(const std::string& drawingId,
                                                         int64_t revision,
                                                         const std::string& contentHash) {
    MySQLClient& db = MySQLClient::instance();
    const QString did = q(drawingId);
    const QString current = scalar(QStringLiteral("SELECT current_revision FROM drawings WHERE drawing_id = ")
                                   + escapeText(db, did));
    if (!current.isEmpty() && current.toLongLong() >= revision) return false; // 版本只前进
    return exec(QStringLiteral("UPDATE drawings SET current_revision = ") + QString::number(revision)
                + QStringLiteral(", content_hash = ") + escapeText(db, QString::fromStdString(contentHash))
                + QStringLiteral(" WHERE drawing_id = ") + escapeText(db, did));
}

bool MySQLCollabRepository::insertPendingChange(const PendingChangeRecord& change) {
    MySQLClient& db = MySQLClient::instance();
    // 幂等键去重（与内存仓库同语义：sessionId|idempotencyKey）
    const QString dup = scalar(QStringLiteral(
        "SELECT COUNT(*) FROM pending_changes WHERE session_id = ") + escapeText(db, q(change.sessionId))
        + QStringLiteral(" AND idempotency_key = ") + escapeText(db, q(change.idempotencyKey)));
    if (dup != QStringLiteral("0")) return false;
    const QString layerId = q(change.layerId);
    // 父行 pending_layers：以 layerId 为主键，若不存在则补建（layer 信息持久化）。
    exec(QStringLiteral(
        "INSERT IGNORE INTO pending_layers (layer_id, session_id, owner_user_id, owner_client_id, display_name) VALUES (")
        + escapeText(db, layerId) + QStringLiteral(",") + escapeText(db, q(change.sessionId))
        + QStringLiteral(",") + escapeText(db, q(change.authorUserId)) + QStringLiteral(",")
        + escapeText(db, q(change.authorClientId)) + QStringLiteral(",")
        + escapeText(db, layerId) + QStringLiteral(")"));
    return exec(QStringLiteral(
        "INSERT INTO pending_changes (change_id, session_id, layer_id, author_user_id, author_client_id, "
        "payload_json, idempotency_key, expected_revision, content_hash, status) VALUES (")
        + escapeText(db, q(change.changeId)) + QStringLiteral(",")
        + escapeText(db, q(change.sessionId)) + QStringLiteral(",")
        + escapeText(db, layerId) + QStringLiteral(",")
        + escapeText(db, q(change.authorUserId)) + QStringLiteral(",")
        + escapeText(db, q(change.authorClientId)) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(change.payloadJson)) + QStringLiteral(",")
        + escapeText(db, q(change.idempotencyKey)) + QStringLiteral(",")
        + QString::number(change.expectedRevision) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(change.contentHash)) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(change.status)) + QStringLiteral(")"));
}

bool MySQLCollabRepository::getPendingChange(const std::string& changeId,
                                             PendingChangeRecord& out) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT change_id, session_id, layer_id, author_user_id, author_client_id, payload_json, "
        "idempotency_key, expected_revision, content_hash, status FROM pending_changes WHERE change_id = ")
        + escapeText(db, q(changeId)));
    if (rows.isEmpty() || rows.first().size() < 10) return false;
    const QStringList& r = rows.first();
    out.changeId = r[0].toStdString();
    out.sessionId = r[1].toStdString();
    out.layerId = r[2].toStdString();
    out.authorUserId = r[3].toStdString();
    out.authorClientId = r[4].toStdString();
    out.payloadJson = r[5].toStdString();
    out.idempotencyKey = r[6].toStdString();
    out.expectedRevision = r[7].toLongLong();
    out.contentHash = r[8].toStdString();
    out.status = r[9].toStdString();
    return true;
}

bool MySQLCollabRepository::setPendingStatus(const std::string& changeId,
                                             const std::string& status) {
    MySQLClient& db = MySQLClient::instance();
    return exec(QStringLiteral("UPDATE pending_changes SET status = ")
                + escapeText(db, QString::fromStdString(status))
                + QStringLiteral(", resolved_at = CURRENT_TIMESTAMP WHERE change_id = ")
                + escapeText(db, q(changeId)));
}

bool MySQLCollabRepository::listPendingChanges(const std::string& sessionId,
                                               std::vector<PendingChangeRecord>& out) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT change_id, session_id, layer_id, author_user_id, author_client_id, payload_json, "
        "idempotency_key, expected_revision, content_hash, status FROM pending_changes WHERE session_id = ")
        + escapeText(db, q(sessionId)) + QStringLiteral(" ORDER BY change_id"));
    out.clear();
    for (const QStringList& r : rows) {
        if (r.size() < 10) continue;
        PendingChangeRecord c;
        c.changeId = r[0].toStdString();
        c.sessionId = r[1].toStdString();
        c.layerId = r[2].toStdString();
        c.authorUserId = r[3].toStdString();
        c.authorClientId = r[4].toStdString();
        c.payloadJson = r[5].toStdString();
        c.idempotencyKey = r[6].toStdString();
        c.expectedRevision = r[7].toLongLong();
        c.contentHash = r[8].toStdString();
        c.status = r[9].toStdString();
        out.push_back(c);
    }
    return true;
}

bool MySQLCollabRepository::appendAudit(const sketchcad::collab::AuditRecord& record) {
    MySQLClient& db = MySQLClient::instance();
    return exec(QStringLiteral(
        "INSERT INTO audit_records (audit_id, session_id, action, actor_user_id, actor_client_id, target_id, detail_json, created_at) VALUES (")
        + escapeText(db, q(record.auditId)) + QStringLiteral(",")
        + escapeText(db, q(record.sessionId)) + QStringLiteral(",")
        + escapeText(db, actionToString(static_cast<int>(record.action))) + QStringLiteral(",")
        + escapeText(db, q(record.actorUserId)) + QStringLiteral(",")
        + escapeText(db, q(record.actorClientId)) + QStringLiteral(",")
        + escapeText(db, q(record.targetId)) + QStringLiteral(",")
        + escapeText(db, q(record.detail)) + QStringLiteral(",")
        + escapeText(db, toMysqlDateTime(q(record.timestamp))) + QStringLiteral(")"));
}

std::vector<sketchcad::collab::AuditRecord> MySQLCollabRepository::listAudits(
    const std::string& sessionId) {
    MySQLClient& db = MySQLClient::instance();
    const auto rows = select(QStringLiteral(
        "SELECT audit_id, session_id, action, actor_user_id, actor_client_id, target_id, detail_json, created_at "
        "FROM audit_records WHERE session_id = ") + escapeText(db, q(sessionId))
        + QStringLiteral(" ORDER BY created_at"));
    std::vector<sketchcad::collab::AuditRecord> out;
    for (const QStringList& r : rows) {
        if (r.size() < 8) continue;
        sketchcad::collab::AuditRecord a;
        a.auditId = r[0].toStdString();
        a.sessionId = r[1].toStdString();
        a.action = static_cast<sketchcad::collab::AuditAction>(actionFromString(r[2]));
        a.actorUserId = r[3].toStdString();
        a.actorClientId = r[4].toStdString();
        a.targetId = r[5].toStdString();
        a.detail = r[6].toStdString();
        a.timestamp = r[7].toStdString();
        out.push_back(a);
    }
    return out;
}

bool MySQLCollabRepository::insertExportRecord(const ExportRecord& record) {
    MySQLClient& db = MySQLClient::instance();
    const QString did = q(record.drawingId);
    // 导出只引用正式版本：外键 (drawing_id, revision) → drawing_versions。
    if (!ensureParents(did, QString())) return false;
    if (!exec(QStringLiteral(
        "INSERT IGNORE INTO drawing_versions (version_id, drawing_id, revision, created_by) "
        "SELECT CONCAT('ver-', '%1', '-', '%2'), '%1', %2, '' "
        "FROM formal_geometry WHERE drawing_id = '%1' AND revision = %2")
        .arg(did).arg(QString::number(record.revision)))) return false;
    return exec(QStringLiteral(
        "INSERT INTO export_records (export_id, drawing_id, revision, format, destination, requested_by, content_hash, exported_at, source) VALUES (")
        + escapeText(db, q(record.exportId)) + QStringLiteral(",")
        + escapeText(db, did) + QStringLiteral(",")
        + QString::number(record.revision) + QStringLiteral(",")
        + escapeText(db, actionToString(static_cast<int>(record.format))) + QStringLiteral(",")
        + escapeText(db, q(record.destination)) + QStringLiteral(",")
        + escapeText(db, q(record.requestedBy)) + QStringLiteral(",")
        + escapeText(db, QString::fromStdString(record.contentHash)) + QStringLiteral(",")
        + escapeText(db, record.exportedAt.empty()
                             ? QDateTime::currentDateTimeUtc()
                                   .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                             : toMysqlDateTime(q(record.exportedAt)))
        + QStringLiteral(",") + escapeText(db, q(record.source)) + QStringLiteral(")"));
}

}  // namespace server
}  // namespace sketchcad
