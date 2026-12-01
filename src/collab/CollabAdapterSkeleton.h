#pragma once

#include <string>

#include "CollabFeatureSwitch.h"
#include "ICollabAdapter.h"

namespace sketchcad {
namespace collab {

class CollabAdapterSkeleton final : public ICollabAdapter {
public:
    explicit CollabAdapterSkeleton(std::string configPath = "");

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

private:
    static CollabResult notImplemented(const char* operation);

    CollabFeatureSwitch featureSwitch_;
};

}  // namespace collab
}  // namespace sketchcad
