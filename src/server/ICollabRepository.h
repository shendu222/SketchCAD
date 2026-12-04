#pragma once

#include <string>
#include <vector>

#include "CollabServerTypes.h"

namespace sketchcad {
namespace server {

class ICollabRepository {
public:
    virtual ~ICollabRepository() = default;

    virtual bool beginTransaction() = 0;
    virtual bool commit() = 0;
    virtual bool rollback() = 0;

    virtual bool upsertSessionInfo(const sketchcad::collab::CollabSessionInfo& session) = 0;
    virtual bool getSessionInfo(const std::string& sessionId,
                                sketchcad::collab::CollabSessionInfo& outSession) = 0;

    virtual bool getFormalVersion(const std::string& drawingId,
                                  int64_t revision,
                                  FormalVersion& outVersion) = 0;
    virtual bool getLatestFormalVersion(const std::string& drawingId,
                                        FormalVersion& outVersion) = 0;
    virtual bool listFormalVersions(const std::string& drawingId,
                                    std::vector<FormalVersion>& outVersions) = 0;
    // 历史版本只追加：已存在的 (drawingId, revision) 必须插入失败，不提供 update/delete。
    virtual bool insertFormalVersion(const FormalVersion& version) = 0;
    virtual bool updateDrawingCurrentRevision(const std::string& drawingId,
                                              int64_t revision,
                                              const std::string& contentHash) = 0;

    virtual bool insertPendingChange(const PendingChangeRecord& change) = 0;
    virtual bool getPendingChange(const std::string& changeId,
                                  PendingChangeRecord& outChange) = 0;
    virtual bool setPendingStatus(const std::string& changeId,
                                  const std::string& status) = 0;
    virtual bool listPendingChanges(const std::string& sessionId,
                                    std::vector<PendingChangeRecord>& outChanges) = 0;

    virtual bool appendAudit(const sketchcad::collab::AuditRecord& record) = 0;
    // M11：按 session 读取审计（只追加、按时间升序）；默认空实现保持既有仓库兼容。
    virtual std::vector<sketchcad::collab::AuditRecord> listAudits(
        const std::string& sessionId) {
        (void)sessionId;
        return {};
    }
    virtual bool insertExportRecord(const ExportRecord& record) = 0;
};

}  // namespace server
}  // namespace sketchcad
