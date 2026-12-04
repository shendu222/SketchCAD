#include "CollabServerService.h"

#include <chrono>
#include <ctime>
#include <fstream>
#include <utility>

namespace sketchcad {
namespace server {

CollabServerService::CollabServerService(ICollabRepository& repository)
    : repository_(repository) {}

collab::CollabResult CollabServerService::fail(collab::CollabStatus status,
                                                const char* message) const {
    return collab::CollabResult{status, message};
}

collab::CollabResult CollabServerService::ok(const char* message) const {
    return collab::CollabResult{collab::CollabStatus::Ok, message};
}

std::string CollabServerService::nextAuditId(const char* prefix) {
    return std::string(prefix) + "-" + std::to_string(++auditSequence_);
}

void CollabServerService::stampAudit(collab::AuditRecord& record) {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &utc);
    record.timestamp = buffer;
}

bool CollabServerService::isMainClient(const collab::CollabSessionInfo& session,
                                       const collab::MainClientInfo& reviewer) {
    return !reviewer.clientId.empty() &&
           reviewer.clientId == session.mainClient.clientId &&
           reviewer.userId == session.mainClient.userId;
}

collab::CollabResult CollabServerService::submitChange(
    const collab::CollabSessionInfo& session,
    const collab::UserIdentity& user,
    const PendingChangeRecord& change,
    std::string& outChangeId) {
    // P9/M9：变更四字段齐全才可提交；contentHash 缺失意味着几何载荷不完整，
    // 必须显式拒绝而非静默接受空哈希。
    if (change.changeId.empty() || change.idempotencyKey.empty() ||
        change.contentHash.empty()) {
        return fail(collab::CollabStatus::InvalidArgument,
                    "changeId, idempotencyKey, expectedRevision and contentHash are required");
    }
    if (change.authorUserId != user.userId || change.authorClientId != user.clientId) {
        return fail(collab::CollabStatus::PermissionDenied, "change author does not match session user");
    }

    FormalVersion current;
    if (!repository_.getLatestFormalVersion(session.drawingId, current)) {
        return fail(collab::CollabStatus::Conflict, "formal drawing version not found");
    }
    if (change.expectedRevision != current.revision) {
        return fail(collab::CollabStatus::Conflict, "expected revision does not match server revision");
    }

    if (!repository_.beginTransaction()) {
        return fail(collab::CollabStatus::InternalError, "cannot begin transaction");
    }
    if (!repository_.insertPendingChange(change)) {
        repository_.rollback();
        return fail(collab::CollabStatus::Conflict, "duplicate change or idempotency key");
    }

    collab::AuditRecord audit;
    audit.auditId = nextAuditId("audit-submit");
    audit.sessionId = session.sessionId;
    audit.action = collab::AuditAction::SubmitPending;
    audit.actorUserId = user.userId;
    audit.actorClientId = user.clientId;
    audit.targetId = change.changeId;
    audit.detail = "pending change submitted";
    stampAudit(audit);
    if (!repository_.appendAudit(audit)) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot append audit record");
    }

    if (!repository_.commit()) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot commit transaction");
    }

    outChangeId = change.changeId;
    return ok("pending change accepted");
}

collab::CollabResult CollabServerService::confirmChange(
    const collab::CollabSessionInfo& session,
    const std::string& changeId,
    const collab::MainClientInfo& reviewer,
    bool adminOverride) {
    const bool asMainClient = isMainClient(session, reviewer);
    if (!asMainClient && !adminOverride) {
        return fail(collab::CollabStatus::PermissionDenied, "only main client can confirm changes");
    }

    if (!repository_.beginTransaction()) {
        return fail(collab::CollabStatus::InternalError, "cannot begin transaction");
    }

    PendingChangeRecord change;
    if (!repository_.getPendingChange(changeId, change)) {
        repository_.rollback();
        return fail(collab::CollabStatus::NotFound, "pending change not found");
    }
    // M9：确认/拒绝与提交统一要求四字段齐全（历史脏数据缺字段时显式失败，
    // 绝不把不完整载荷提升为正式版本）。
    if (change.changeId.empty() || change.idempotencyKey.empty() ||
        change.contentHash.empty() || change.expectedRevision < 0) {
        repository_.rollback();
        return fail(collab::CollabStatus::InvalidArgument,
                    "stored change lacks required fields (changeId/idempotencyKey/expectedRevision/contentHash)");
    }
    if (change.status != "pending") {
        repository_.rollback();
        return fail(collab::CollabStatus::Conflict, "pending change already resolved");
    }

    FormalVersion current;
    if (!repository_.getLatestFormalVersion(session.drawingId, current)) {
        repository_.rollback();
        return fail(collab::CollabStatus::Conflict, "formal drawing version not found");
    }
    if (change.expectedRevision != current.revision) {
        repository_.rollback();
        return fail(collab::CollabStatus::Conflict,
                    "version conflict: reload before confirming");
    }

    FormalVersion nextVersion;
    nextVersion.drawingId = session.drawingId;
    nextVersion.revision = current.revision + 1;
    nextVersion.geometryJson = change.payloadJson;
    nextVersion.contentHash = change.contentHash;
    nextVersion.createdBy = reviewer.userId;

    if (!repository_.insertFormalVersion(nextVersion) ||
        !repository_.updateDrawingCurrentRevision(session.drawingId,
                                                   nextVersion.revision,
                                                   nextVersion.contentHash) ||
        !repository_.setPendingStatus(changeId, "confirmed")) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot merge pending change");
    }

    collab::AuditRecord confirmAudit;
    confirmAudit.auditId = nextAuditId("audit-confirm");
    confirmAudit.sessionId = session.sessionId;
    confirmAudit.action = collab::AuditAction::Confirm;
    confirmAudit.actorUserId = reviewer.userId;
    confirmAudit.actorClientId = reviewer.clientId;
    confirmAudit.targetId = changeId;
    confirmAudit.detail = asMainClient
        ? "pending change confirmed by main client"
        : "pending change confirmed (admin override)";
    stampAudit(confirmAudit);

    collab::AuditRecord versionAudit;
    versionAudit.auditId = nextAuditId("audit-version");
    versionAudit.sessionId = session.sessionId;
    versionAudit.action = collab::AuditAction::VersionCreated;
    versionAudit.actorUserId = reviewer.userId;
    versionAudit.actorClientId = reviewer.clientId;
    versionAudit.targetId = session.drawingId + "|" + std::to_string(nextVersion.revision);
    versionAudit.detail = "formal version created";
    stampAudit(versionAudit);

    if (!repository_.appendAudit(confirmAudit) ||
        !repository_.appendAudit(versionAudit) ||
        !repository_.commit()) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot commit confirmed merge");
    }

    return ok("change confirmed and formal version created");
}

collab::CollabResult CollabServerService::rejectChange(
    const collab::CollabSessionInfo& session,
    const std::string& changeId,
    const collab::MainClientInfo& reviewer,
    bool adminOverride) {
    const bool asMainClient = isMainClient(session, reviewer);
    if (!asMainClient && !adminOverride) {
        return fail(collab::CollabStatus::PermissionDenied, "only main client can reject changes");
    }

    if (!repository_.beginTransaction()) {
        return fail(collab::CollabStatus::InternalError, "cannot begin transaction");
    }
    PendingChangeRecord change;
    if (!repository_.getPendingChange(changeId, change)) {
        repository_.rollback();
        return fail(collab::CollabStatus::NotFound, "pending change not found");
    }
    // M9：拒绝前同样校验四字段（与 submit/confirm 统一契约）。
    if (change.changeId.empty() || change.idempotencyKey.empty() ||
        change.contentHash.empty() || change.expectedRevision < 0) {
        repository_.rollback();
        return fail(collab::CollabStatus::InvalidArgument,
                    "stored change lacks required fields (changeId/idempotencyKey/expectedRevision/contentHash)");
    }
    if (!repository_.setPendingStatus(changeId, "rejected")) {
        repository_.rollback();
        return fail(collab::CollabStatus::NotFound, "pending change not found");
    }

    collab::AuditRecord audit;
    audit.auditId = nextAuditId("audit-reject");
    audit.sessionId = session.sessionId;
    audit.action = collab::AuditAction::Reject;
    audit.actorUserId = reviewer.userId;
    audit.actorClientId = reviewer.clientId;
    audit.targetId = changeId;
    audit.detail = asMainClient
        ? "pending change rejected; no formal version created"
        : "pending change rejected (admin override); no formal version created";
    stampAudit(audit);
    if (!repository_.appendAudit(audit) || !repository_.commit()) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot commit rejection");
    }
    return ok("change rejected without modifying formal drawing");
}

collab::CollabResult CollabServerService::transferMainClient(
    const collab::CollabSessionInfo& session,
    const collab::MainClientInfo& reviewer,
    const collab::MainClientInfo& newMainClient,
    bool adminOverride) {
    const bool asMainClient = isMainClient(session, reviewer);
    if (!asMainClient && !adminOverride) {
        return fail(collab::CollabStatus::PermissionDenied, "only main client can transfer");
    }
    if (newMainClient.clientId.empty() || newMainClient.userId.empty()) {
        return fail(collab::CollabStatus::InvalidArgument, "new main client is incomplete");
    }

    if (!repository_.beginTransaction()) {
        return fail(collab::CollabStatus::InternalError, "cannot begin transaction");
    }
    collab::CollabSessionInfo updated = session;
    updated.mainClient = newMainClient;
    if (!repository_.upsertSessionInfo(updated)) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot update session");
    }

    // P9-08：审计 detail 同时记录新旧双方主客户端身份；管理员覆盖时附加标记。
    collab::AuditRecord audit;
    audit.auditId = nextAuditId("audit-transfer");
    audit.sessionId = session.sessionId;
    audit.action = collab::AuditAction::TransferMainClient;
    audit.actorUserId = reviewer.userId;
    audit.actorClientId = reviewer.clientId;
    audit.targetId = newMainClient.clientId;
    audit.detail = std::string("main client transferred from ") +
                   session.mainClient.clientId + "/" + session.mainClient.userId +
                   " to " + newMainClient.clientId + "/" + newMainClient.userId +
                   (asMainClient ? "" : " (admin override)");
    stampAudit(audit);
    if (!repository_.appendAudit(audit) || !repository_.commit()) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot commit transfer");
    }
    return ok("main client transferred");
}

collab::CollabResult CollabServerService::exportFormalVersion(
    const collab::CollabSessionInfo& session,
    const collab::ExportRequest& request,
    ExportRecord& outRecord) {
    if (request.drawingId != session.drawingId || request.destination.empty()) {
        return fail(collab::CollabStatus::InvalidArgument, "invalid export request");
    }

    FormalVersion version;
    if (!repository_.getFormalVersion(request.drawingId, request.revision, version)) {
        return fail(collab::CollabStatus::NotFound, "formal version not found for export");
    }

    std::ofstream output(request.destination, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(collab::CollabStatus::InternalError, "cannot open export destination");
    }
    output << version.geometryJson;
    output.close();
    if (!output) {
        return fail(collab::CollabStatus::InternalError, "cannot write export file");
    }

    if (!repository_.beginTransaction()) {
        return fail(collab::CollabStatus::InternalError, "cannot begin transaction");
    }

    ExportRecord record;
    record.exportId = "export-" + request.drawingId + "-" + std::to_string(request.revision) +
                      "-" + std::to_string(++auditSequence_);
    record.drawingId = request.drawingId;
    record.revision = request.revision;
    record.format = request.format;
    record.destination = request.destination;
    record.requestedBy = request.requestedBy;
    // M11：导出严格引用服务端正式版本的 revision/contentHash，不读取任何 pending 图层。
    record.contentHash = version.contentHash;
    record.source = "formal_version";
    {
        collab::AuditRecord timeProbe;
        stampAudit(timeProbe);
        record.exportedAt = timeProbe.timestamp;
    }

    collab::AuditRecord audit;
    audit.auditId = nextAuditId("audit-export");
    audit.sessionId = session.sessionId;
    audit.action = collab::AuditAction::Export;
    audit.actorUserId = request.requestedBy;
    audit.actorClientId = "";
    audit.targetId = record.exportId;
    audit.detail = "formal version exported";
    stampAudit(audit);

    if (!repository_.insertExportRecord(record) || !repository_.appendAudit(audit) ||
        !repository_.commit()) {
        repository_.rollback();
        return fail(collab::CollabStatus::InternalError, "cannot commit export audit");
    }

    outRecord = std::move(record);
    return ok("formal version exported with audit record");
}

}  // namespace server
}  // namespace sketchcad
