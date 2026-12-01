#pragma once

#include <string>

namespace sketchcad {
namespace collab {

class CollabFeatureSwitch {
public:
    static constexpr const char* EnvVar = "SKETCHCAD_COLLAB_CONFIG";
    static constexpr const char* DefaultConfig = "config/collab_adapter.json";

    explicit CollabFeatureSwitch(std::string configPath = "");

    bool enabled() const;
    void reload();

private:
    std::string configPath_;
    bool enabled_ = false;
};

}  // namespace collab
}  // namespace sketchcad
