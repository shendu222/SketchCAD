#pragma once

#include <string>
#include <vector>

#include "CollabTypes.h"

namespace sketchcad {
namespace collab {

class ICollabAdapter {
public:
    virtual ~ICollabAdapter() = default;

    virtual bool isEnabled() const = 0;

    virtual CollabResult joinSession(const CollabSessionInfo& session,
                                     const UserIdentity& user) = 0;

    virtual CollabResult fetchFormalDrawing(const std::string& sessionId,
                                            DrawingVersion& outVersion) = 0;

    virtual CollabResult submitPendingChange(const std::string& sessionId,
                                             const PendingChange& change,
                                             std::string& outChangeId) = 0;

    virtual CollabResult listPendingLayers(const std::string& sessionId,
                                           std::vector<PendingLayer>& outLayers) = 0;

    virtual CollabResult confirmChange(const std::string& sessionId,
                                       const std::string& changeId,
                                       const MainClientInfo& reviewer) = 0;

    virtual CollabResult rejectChange(const std::string& sessionId,
                                      const std::string& changeId,
                                      const MainClientInfo& reviewer) = 0;

    virtual CollabResult transferMainClient(const std::string& sessionId,
                                            const MainClientInfo& newMainClient) = 0;

    virtual CollabResult queryAudit(const std::string& sessionId,
                                    std::vector<AuditRecord>& outRecords) = 0;

    virtual CollabResult requestExport(const std::string& sessionId,
                                       const ExportRequest& request) = 0;
};

}  // namespace collab
}  // namespace sketchcad
