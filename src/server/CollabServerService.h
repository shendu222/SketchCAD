#pragma once

#include <string>

#include "../collab/CollabTypes.h"
#include "ICollabRepository.h"

namespace sketchcad {
namespace server {

class CollabServerService {
public:
    explicit CollabServerService(ICollabRepository& repository);

    collab::CollabResult submitChange(const collab::CollabSessionInfo& session,
                                      const collab::UserIdentity& user,
                                      const PendingChangeRecord& change,
                                      std::string& outChangeId);

    // P9-08：adminOverride 由上层（BackendServices）在通过全局权限校验后传入，
    // 表示当前调用者经管理员覆盖而非会话主客户端身份；服务端不据此伪造主客户端，
    // 仅在审计 detail 写入 "admin override" 标记。
    collab::CollabResult confirmChange(const collab::CollabSessionInfo& session,
                                       const std::string& changeId,
                                       const collab::MainClientInfo& reviewer,
                                       bool adminOverride = false);

    collab::CollabResult rejectChange(const collab::CollabSessionInfo& session,
                                      const std::string& changeId,
                                      const collab::MainClientInfo& reviewer,
                                      bool adminOverride = false);

    collab::CollabResult transferMainClient(const collab::CollabSessionInfo& session,
                                            const collab::MainClientInfo& reviewer,
                                            const collab::MainClientInfo& newMainClient,
                                            bool adminOverride = false);

    collab::CollabResult exportFormalVersion(const collab::CollabSessionInfo& session,
                                             const collab::ExportRequest& request,
                                             ExportRecord& outRecord);

private:
    static bool isMainClient(const collab::CollabSessionInfo& session,
                             const collab::MainClientInfo& reviewer);

    collab::CollabResult fail(collab::CollabStatus status, const char* message) const;
    collab::CollabResult ok(const char* message) const;

    std::string nextAuditId(const char* prefix);
    // P9-08：为审计记录打 UTC 时间戳，供图层审计按时间过滤。
    static void stampAudit(collab::AuditRecord& record);

    ICollabRepository& repository_;
    int auditSequence_ = 0;
};

}  // namespace server
}  // namespace sketchcad
