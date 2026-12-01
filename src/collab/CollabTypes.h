#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sketchcad {
namespace collab {

enum class CollabStatus {
    Ok = 0,
    NotImplemented = 1,
    InvalidArgument = 2,
    PermissionDenied = 3,
    Conflict = 4,
    NotFound = 5,
    NetworkError = 6,
    InternalError = 7
};

struct CollabResult {
    CollabStatus status = CollabStatus::NotImplemented;
    std::string message;

    bool ok() const { return status == CollabStatus::Ok; }
};

enum class SessionRole {
    ReadOnly = 0,
    Editor = 1,
    MainClient = 2,
    Admin = 3
};

struct UserIdentity {
    std::string userId;
    std::string displayName;
    std::string clientId;
};

struct DrawingVersion {
    std::string drawingId;
    int64_t revision = 0;
    std::string contentHash;
};

struct MainClientInfo {
    std::string clientId;
    std::string userId;
    std::string grantedAt;
};

struct CollabSessionInfo {
    std::string sessionId;
    std::string drawingId;
    DrawingVersion version;
    SessionRole role = SessionRole::ReadOnly;
    MainClientInfo mainClient;
};

struct PendingChange {
    std::string changeId;
    std::string authorUserId;
    std::string authorClientId;
    std::string layerId;
    std::string payload;
    std::string createdAt;
    std::string idempotencyKey;
};

struct PendingLayer {
    std::string layerId;
    std::string ownerUserId;
    std::string ownerClientId;
    std::string displayName;
    std::string color;
    std::string lineStyle;
    std::vector<std::string> changeIds;
};

enum class AuditAction {
    Join = 0,
    SubmitPending = 1,
    Confirm = 2,
    Reject = 3,
    TransferMainClient = 4,
    Export = 5,
    VersionCreated = 6
};

struct AuditRecord {
    std::string auditId;
    std::string sessionId;
    AuditAction action = AuditAction::Join;
    std::string actorUserId;
    std::string actorClientId;
    std::string targetId;
    std::string timestamp;
    std::string detail;
};

enum class ExportFormat {
    Json = 0,
    Dxf = 1,
    Dwg = 2,
    Step = 3,
    Pdf = 4
};

struct ExportRequest {
    std::string drawingId;
    int64_t revision = 0;
    ExportFormat format = ExportFormat::Json;
    std::string destination;
    std::string requestedBy;
};

inline const char* statusName(CollabStatus status) {
    switch (status) {
        case CollabStatus::Ok: return "Ok";
        case CollabStatus::NotImplemented: return "NotImplemented";
        case CollabStatus::InvalidArgument: return "InvalidArgument";
        case CollabStatus::PermissionDenied: return "PermissionDenied";
        case CollabStatus::Conflict: return "Conflict";
        case CollabStatus::NotFound: return "NotFound";
        case CollabStatus::NetworkError: return "NetworkError";
        case CollabStatus::InternalError: return "InternalError";
    }
    return "Unknown";
}

}  // namespace collab
}  // namespace sketchcad
