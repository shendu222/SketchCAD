#pragma once

#include <cstdint>
#include <string>

#include "../collab/CollabTypes.h"

namespace sketchcad {
namespace server {

struct FormalVersion {
    std::string drawingId;
    int64_t revision = 0;
    std::string geometryJson;
    std::string contentHash;
    std::string createdBy;
};

struct PendingChangeRecord {
    std::string changeId;
    std::string sessionId;
    std::string layerId;
    std::string authorUserId;
    std::string authorClientId;
    std::string payloadJson;
    std::string contentHash;
    std::string idempotencyKey;
    int64_t expectedRevision = 0;
    std::string status = "pending";
};

struct ExportRecord {
    std::string exportId;
    std::string drawingId;
    int64_t revision = 0;
    sketchcad::collab::ExportFormat format = sketchcad::collab::ExportFormat::Json;
    std::string destination;
    std::string requestedBy;
    std::string contentHash;
};

}  // namespace server
}  // namespace sketchcad
