#pragma once

// MySQLCollabRepository — ICollabRepository 的 MySQL 持久化实现（M11）。
//
// 语义与 InMemoryCollabRepository 完全一致：
//  * 正式版本只追加（数据库触发器 + 仓库层双重保证，重复 (drawing_id, revision) 失败）；
//  * 幂等键 sessionId|idempotencyKey 去重；
//  * 事务内完成版本写入 + pending 状态 + 审计；
//  * 审计只追加，不提供 update/delete 接口。
//
// 连接复用 backend/src/MySQLClient（运行时加载 libmysql.dll，无需 Qt SQL 插件）。
// 若连接不可用，所有方法返回 false，由 BackendServices 决定是否降级到内存仓库。

#include "ICollabRepository.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>
#include <string>

namespace sketchcad {
namespace server {

class MySQLCollabRepository final : public ICollabRepository {
public:
    // 不自行连接：使用 MySQLClient 单例已建立的连接（由 BackendServices::initDatabase 打开）。
    MySQLCollabRepository();
    ~MySQLCollabRepository() override;

    bool isUsable() const;
    QString lastError() const { return lastError_; }

    // 确保 001/002 迁移所需的表与触发器存在（幂等；不修改历史数据）。
    bool ensureSchema(QString* error = nullptr);

    // ---- ICollabRepository ----
    bool beginTransaction() override;
    bool commit() override;
    bool rollback() override;

    bool upsertSessionInfo(const sketchcad::collab::CollabSessionInfo& session) override;
    bool getSessionInfo(const std::string& sessionId,
                        sketchcad::collab::CollabSessionInfo& outSession) override;

    bool getFormalVersion(const std::string& drawingId, int64_t revision,
                          FormalVersion& outVersion) override;
    bool getLatestFormalVersion(const std::string& drawingId,
                                FormalVersion& outVersion) override;
    bool listFormalVersions(const std::string& drawingId,
                            std::vector<FormalVersion>& outVersions) override;
    bool insertFormalVersion(const FormalVersion& version) override;
    bool updateDrawingCurrentRevision(const std::string& drawingId, int64_t revision,
                                      const std::string& contentHash) override;

    bool insertPendingChange(const PendingChangeRecord& change) override;
    bool getPendingChange(const std::string& changeId,
                          PendingChangeRecord& outChange) override;
    bool setPendingStatus(const std::string& changeId,
                          const std::string& status) override;
    bool listPendingChanges(const std::string& sessionId,
                            std::vector<PendingChangeRecord>& outChanges) override;

    bool appendAudit(const sketchcad::collab::AuditRecord& record) override;
    std::vector<sketchcad::collab::AuditRecord> listAudits(
        const std::string& sessionId) override;
    bool insertExportRecord(const ExportRecord& record) override;

private:
    bool exec(const QString& sql);
    QVector<QStringList> select(const QString& sql);
    QString scalar(const QString& sql);
    QString sqlText(const std::string& s) const { return QString::fromStdString(s); }

    // 使 session/drawing 等父行存在，满足 001 迁移的外键约束。
    bool ensureParents(const QString& drawingId, const QString& sessionId);

    QString lastError_;
    bool inTransaction_ = false;
    int commitCount_ = 0;
    int rollbackCount_ = 0;

public:
    int commitCount() const { return commitCount_; }
    int rollbackCount() const { return rollbackCount_; }
};

}  // namespace server
}  // namespace sketchcad
