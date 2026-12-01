#include "CollabFeatureSwitch.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace sketchcad {
namespace collab {

namespace {

std::string trim(const std::string& input) {
    const char* whitespace = " \t\r\n";
    const std::string::size_type first = input.find_first_not_of(whitespace);
    if (first == std::string::npos) {
        return "";
    }
    const std::string::size_type last = input.find_last_not_of(whitespace);
    return input.substr(first, last - first + 1);
}

std::string resolveConfigPath(const std::string& configured) {
    if (!configured.empty()) {
        return configured;
    }
    if (const char* fromEnv = std::getenv(CollabFeatureSwitch::EnvVar)) {
        return std::string(fromEnv);
    }
    return std::string(CollabFeatureSwitch::DefaultConfig);
}

}  // namespace

CollabFeatureSwitch::CollabFeatureSwitch(std::string configPath)
    : configPath_(resolveConfigPath(configPath)) {
    reload();
}

bool CollabFeatureSwitch::enabled() const {
    return enabled_;
}

void CollabFeatureSwitch::reload() {
    enabled_ = false;
    std::ifstream stream(configPath_);
    if (!stream) {
        return;
    }

    std::ostringstream buffer;
    buffer << stream.rdbuf();
    const std::string text = buffer.str();
    const std::string::size_type key = text.find("\"enabled\"");
    if (key == std::string::npos) {
        return;
    }
    const std::string::size_type colon = text.find(':', key);
    if (colon == std::string::npos) {
        return;
    }
    const std::string::size_type value = text.find("true", colon + 1);
    const std::string::size_type comma = text.find(',', colon + 1);
    const std::string::size_type brace = text.find('}', colon + 1);
    const std::string::size_type end = comma < brace ? comma : brace;
    if (value != std::string::npos && (end == std::string::npos || value < end)) {
        enabled_ = true;
    }
}

}  // namespace collab
}  // namespace sketchcad
