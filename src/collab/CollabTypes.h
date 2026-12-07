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

// M13：面向用户的中文错误文案（桌面面板经 I18n::t 转英文）。
// 与 statusName 的内部错误码解耦：NetworkError 等网络类错误有可读提示，
// 避免面板直接暴露 "NetworkError" 这类内部枚举名。
inline const char* statusTextZh(CollabStatus status) {
    switch (status) {
        case CollabStatus::Ok: return "成功";
        case CollabStatus::NotImplemented: return "功能尚未实现";
        case CollabStatus::InvalidArgument: return "参数无效";
        case CollabStatus::PermissionDenied: return "无操作权限";
        case CollabStatus::Conflict: return "版本冲突，请重新加载后再试";
        case CollabStatus::NotFound: return "对象不存在";
        case CollabStatus::NetworkError: return "网络错误，请检查连接后重试";
        case CollabStatus::InternalError: return "服务内部错误";
    }
    return "未知错误";
}

}  // namespace collab
}  // namespace sketchcad
