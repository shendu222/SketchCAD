#include "InMemoryCollabRepository.h"

#include <algorithm>

namespace sketchcad {
namespace server {

std::string InMemoryCollabRepository::versionKey(const std::string& drawingId,
                                                  int64_t revision) {
    return drawingId + "|" + std::to_string(revision);
}

std::string InMemoryCollabRepository::idempotencyKey(const std::string& sessionId,
                                                      const std::string& key) {
    return sessionId + "|" + key;
}

InMemoryCollabRepository::Snapshot InMemoryCollabRepository::capture() const {
    Snapshot snapshot;
    snapshot.sessions = sessions_;
    snapshot.versions = versions_;
    snapshot.pending = pending_;
    snapshot.idempotencyKeys = idempotencyKeys_;
    snapshot.currentRevisions = currentRevisions_;
    snapshot.audits = audits_;
    snapshot.exports = exports_;
    return snapshot;
}

void InMemoryCollabRepository::restore(const Snapshot& snapshot) {
    sessions_ = snapshot.sessions;
    versions_ = snapshot.versions;
    pending_ = snapshot.pending;
    idempotencyKeys_ = snapshot.idempotencyKeys;
    currentRevisions_ = snapshot.currentRevisions;
    audits_ = snapshot.audits;
    exports_ = snapshot.exports;
}

bool InMemoryCollabRepository::beginTransaction() {
    // 事务级互斥：持有锁直到 commit/rollback，串行化并发请求的读改写序列。
    txMutex_.lock();
    if (inTransaction_) {
        txMutex_.unlock();
        return false;
    }
    snapshot_ = std::make_unique<Snapshot>(capture());
    inTransaction_ = true;
    return true;
}

bool InMemoryCollabRepository::commit() {
    if (!inTransaction_) {
        return false;
    }
    inTransaction_ = false;
    snapshot_.reset();
    ++commitCount_;
    txMutex_.unlock();
    return true;
}

bool InMemoryCollabRepository::rollback() {
    if (!inTransaction_) {
        return false;
    }
    restore(*snapshot_);
    inTransaction_ = false;
    snapshot_.reset();
    ++rollbackCount_;
    txMutex_.unlock();
    return true;
}

bool InMemoryCollabRepository::upsertSessionInfo(
    const sketchcad::collab::CollabSessionInfo& session) {
    if (session.sessionId.empty()) {
        return false;
    }
    sessions_[session.sessionId] = session;
    return true;
}

bool InMemoryCollabRepository::getSessionInfo(
    const std::string& sessionId,
    sketchcad::collab::CollabSessionInfo& outSession) {
    const auto it = sessions_.find(sessionId);
    if (it == sessions_.end()) {
        return false;
    }
    outSession = it->second;
    return true;
}

bool InMemoryCollabRepository::getFormalVersion(const std::string& drawingId,
                                                 int64_t revision,
                                                 FormalVersion& outVersion) {
    const auto it = versions_.find(versionKey(drawingId, revision));
    if (it == versions_.end()) {
        return false;
    }
    outVersion = it->second;
    return true;
}

bool InMemoryCollabRepository::getLatestFormalVersion(const std::string& drawingId,
                                                       FormalVersion& outVersion) {
    const auto current = currentRevisions_.find(drawingId);
    if (current == currentRevisions_.end()) {
        return false;
    }
    return getFormalVersion(drawingId, current->second, outVersion);
}

bool InMemoryCollabRepository::listFormalVersions(const std::string& drawingId,
                                                  std::vector<FormalVersion>& outVersions) {
    outVersions.clear();
    for (const auto& entry : versions_) {
        if (entry.second.drawingId == drawingId) {
            outVersions.push_back(entry.second);
        }
    }
    std::sort(outVersions.begin(), outVersions.end(),
              [](const FormalVersion& a, const FormalVersion& b) {
                  return a.revision < b.revision;
              });
    return true;
}

bool InMemoryCollabRepository::insertFormalVersion(const FormalVersion& version) {
    const std::string key = versionKey(version.drawingId, version.revision);
    // 历史版本只读：同 drawingId+revision 已存在时拒绝覆盖，不修改既有记录。
    if (versions_.find(key) != versions_.end()) {
        return false;
    }
    versions_[key] = version;
    return true;
}

bool InMemoryCollabRepository::updateDrawingCurrentRevision(const std::string& drawingId,
                                                            int64_t revision,
                                                            const std::string& contentHash) {
    const auto current = currentRevisions_.find(drawingId);
    if (current != currentRevisions_.end() && current->second >= revision) {
        return false;
    }
    // 历史版本不可变：此处仅推进“当前版本指针”，不再回写已存在的版本记录。
    currentRevisions_[drawingId] = revision;
    return true;
}

bool InMemoryCollabRepository::insertPendingChange(const PendingChangeRecord& change) {
    const std::string key = idempotencyKey(change.sessionId, change.idempotencyKey);
    if (idempotencyKeys_.find(key) != idempotencyKeys_.end()) {
        return false;
    }
    if (pending_.find(change.changeId) != pending_.end()) {
        return false;
    }
    idempotencyKeys_.insert(key);
    pending_[change.changeId] = change;
    return true;
}

bool InMemoryCollabRepository::getPendingChange(const std::string& changeId,
                                                 PendingChangeRecord& outChange) {
    const auto it = pending_.find(changeId);
    if (it == pending_.end()) {
        return false;
    }
    outChange = it->second;
    return true;
}

bool InMemoryCollabRepository::setPendingStatus(const std::string& changeId,
                                                 const std::string& status) {
    const auto it = pending_.find(changeId);
    if (it == pending_.end()) {
        return false;
    }
    it->second.status = status;
    return true;
}

bool InMemoryCollabRepository::listPendingChanges(const std::string& sessionId,
                                                   std::vector<PendingChangeRecord>& outChanges) {
    outChanges.clear();
    for (const auto& item : pending_) {
        if (item.second.sessionId == sessionId) {
            outChanges.push_back(item.second);
        }
    }
    return true;
}

bool InMemoryCollabRepository::appendAudit(const sketchcad::collab::AuditRecord& record) {
    audits_.push_back(record);
    return true;
}

std::vector<sketchcad::collab::AuditRecord> InMemoryCollabRepository::listAudits(
    const std::string& sessionId) {
    std::vector<sketchcad::collab::AuditRecord> out;
    for (const auto& record : audits_) {
        if (record.sessionId == sessionId) out.push_back(record);
    }
    return out;
}

bool InMemoryCollabRepository::insertExportRecord(const ExportRecord& record) {
    exports_.push_back(record);
    return true;
}

int64_t InMemoryCollabRepository::currentRevision(const std::string& drawingId) const {
    const auto it = currentRevisions_.find(drawingId);
    return it == currentRevisions_.end() ? 0 : it->second;
}

}  // namespace server
}  // namespace sketchcad
