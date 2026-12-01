#pragma once

#include <QString>
#include <string>
#include <vector>

#include "CollabApiClient.h"
#include "CollabRuntimeConfig.h"
#include "ICollabAdapter.h"

namespace sketchcad {
namespace collab {

struct CollabUiContext {
    QString userId;
    QString clientId;
    QString sessionId;
    QString drawingId;
    QString mainClientId;
    int64_t revision = 0;
};

class HttpCollabAdapter final : public ICollabAdapter {
public:
    explicit HttpCollabAdapter(CollabRuntimeConfig config);

    bool isEnabled() const override;
    CollabResult joinSession(const CollabSessionInfo& session,
                             const UserIdentity& user) override;
    CollabResult fetchFormalDrawing(const std::string& sessionId,
                                    DrawingVersion& outVersion) override;
    CollabResult submitPendingChange(const std::string& sessionId,
                                     const PendingChange& change,
                                     std::string& outChangeId) override;
    CollabResult listPendingLayers(const std::string& sessionId,
                                   std::vector<PendingLayer>& outLayers) override;
    CollabResult confirmChange(const std::string& sessionId,
                               const std::string& changeId,
                               const MainClientInfo& reviewer) override;
    CollabResult rejectChange(const std::string& sessionId,
                              const std::string& changeId,
                              const MainClientInfo& reviewer) override;
    CollabResult transferMainClient(const std::string& sessionId,
                                    const MainClientInfo& newMainClient) override;
    CollabResult queryAudit(const std::string& sessionId,
                            std::vector<AuditRecord>& outRecords) override;
    CollabResult requestExport(const std::string& sessionId,
                               const ExportRequest& request) override;

    CollabResult fetchFormalGeometry(const std::string& sessionId,
                                     std::string& outGeometryJson);
    CollabUiContext uiContext() const;
    QString lastError() const { return lastError_; }

private:
    CollabResult ensureLogin();
    CollabResult refreshSession(const std::string& sessionId);
    CollabResult fromReply(const CollabApiReply& reply, const char* operation);
    QString sessionPath(const std::string& sessionId) const;

    CollabRuntimeConfig config_;
    CollabApiClient api_;
    QString lastError_;
    QString loggedInUserId_;
    CollabSessionInfo sessionCache_;
    std::string lastGeometryJson_;
};

}  // namespace collab
}  // namespace sketchcad
