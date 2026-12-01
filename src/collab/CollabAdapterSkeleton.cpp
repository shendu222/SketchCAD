#include "CollabAdapterSkeleton.h"

#include <utility>

namespace sketchcad {
namespace collab {

CollabAdapterSkeleton::CollabAdapterSkeleton(std::string configPath)
    : featureSwitch_(std::move(configPath)) {}

bool CollabAdapterSkeleton::isEnabled() const {
    return featureSwitch_.enabled();
}

CollabResult CollabAdapterSkeleton::notImplemented(const char* operation) {
    return CollabResult{
        CollabStatus::NotImplemented,
        std::string(operation) + " 尚未接入真实协同服务"
    };
}

CollabResult CollabAdapterSkeleton::joinSession(const CollabSessionInfo&, const UserIdentity&) {
    return notImplemented("joinSession");
}

CollabResult CollabAdapterSkeleton::fetchFormalDrawing(const std::string&, DrawingVersion&) {
    return notImplemented("fetchFormalDrawing");
}

CollabResult CollabAdapterSkeleton::submitPendingChange(const std::string&,
                                                        const PendingChange&,
                                                        std::string&) {
    return notImplemented("submitPendingChange");
}

CollabResult CollabAdapterSkeleton::listPendingLayers(const std::string&,
                                                      std::vector<PendingLayer>&) {
    return notImplemented("listPendingLayers");
}

CollabResult CollabAdapterSkeleton::confirmChange(const std::string&,
                                                  const std::string&,
                                                  const MainClientInfo&) {
    return notImplemented("confirmChange");
}

CollabResult CollabAdapterSkeleton::rejectChange(const std::string&,
                                                 const std::string&,
                                                 const MainClientInfo&) {
    return notImplemented("rejectChange");
}

CollabResult CollabAdapterSkeleton::transferMainClient(const std::string&,
                                                       const MainClientInfo&) {
    return notImplemented("transferMainClient");
}

CollabResult CollabAdapterSkeleton::queryAudit(const std::string&,
                                               std::vector<AuditRecord>&) {
    return notImplemented("queryAudit");
}

CollabResult CollabAdapterSkeleton::requestExport(const std::string&,
                                                  const ExportRequest&) {
    return notImplemented("requestExport");
}

}  // namespace collab
}  // namespace sketchcad
