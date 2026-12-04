#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "ICollabRepository.h"

namespace sketchcad {
namespace server {

class InMemoryCollabRepository final : public ICollabRepository {
public:
    bool beginTransaction() override;
    bool commit() override;
    bool rollback() override;

    bool upsertSessionInfo(const sketchcad::collab::CollabSessionInfo& session) override;
    bool getSessionInfo(const std::string& sessionId,
                        sketchcad::collab::CollabSessionInfo& outSession) override;

    bool getFormalVersion(const std::string& drawingId,
                          int64_t revision,
                          FormalVersion& outVersion) override;
    bool getLatestFormalVersion(const std::string& drawingId,
                                FormalVersion& outVersion) override;
    bool listFormalVersions(const std::string& drawingId,
                            std::vector<FormalVersion>& outVersions) override;
    bool insertFormalVersion(const FormalVersion& version) override;
    bool updateDrawingCurrentRevision(const std::string& drawingId,
                                      int64_t revision,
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

    int commitCount() const { return commitCount_; }
    int rollbackCount() const { return rollbackCount_; }
    std::size_t formalVersionCount() const { return versions_.size(); }
    std::size_t pendingChangeCount() const { return pending_.size(); }
    std::size_t auditCount() const { return audits_.size(); }
    std::size_t exportCount() const { return exports_.size(); }
    const std::vector<sketchcad::collab::AuditRecord>& auditRecords() const { return audits_; }
    const std::vector<ExportRecord>& exportRecords() const { return exports_; }
    int64_t currentRevision(const std::string& drawingId) const;

private:
    static std::string versionKey(const std::string& drawingId, int64_t revision);
    static std::string idempotencyKey(const std::string& sessionId,
                                      const std::string& key);

    // P9/M9：真实事务——beginTransaction 时对全部容器做快照，rollback 时整段恢复，
    // 使"正式版本写入 + pending 状态更新 + 审计"在同一事务内原子提交或整体回滚。
    struct Snapshot {
        std::map<std::string, sketchcad::collab::CollabSessionInfo> sessions;
        std::map<std::string, FormalVersion> versions;
        std::map<std::string, PendingChangeRecord> pending;
        std::set<std::string> idempotencyKeys;
        std::map<std::string, int64_t> currentRevisions;
        std::vector<sketchcad::collab::AuditRecord> audits;
        std::vector<ExportRecord> exports;
    };
    Snapshot capture() const;
    void restore(const Snapshot& snapshot);

    // 事务级互斥：并发请求在 beginTransaction 处串行化，避免两个确认同时推进版本。
    std::mutex txMutex_;
    std::unique_ptr<Snapshot> snapshot_;
    std::map<std::string, sketchcad::collab::CollabSessionInfo> sessions_;
    std::map<std::string, FormalVersion> versions_;
    std::map<std::string, PendingChangeRecord> pending_;
    std::set<std::string> idempotencyKeys_;
    std::map<std::string, int64_t> currentRevisions_;
    std::vector<sketchcad::collab::AuditRecord> audits_;
    std::vector<ExportRecord> exports_;
    bool inTransaction_ = false;
    int commitCount_ = 0;
    int rollbackCount_ = 0;
};

}  // namespace server
}  // namespace sketchcad
