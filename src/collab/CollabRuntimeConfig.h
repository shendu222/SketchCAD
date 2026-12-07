#pragma once

#include <cstdint>
#include <string>

namespace sketchcad {
namespace collab {

struct CollabRuntimeConfig {
    bool enabled = false;
    std::string mode = "disabled";
    std::string apiBaseUrl;
    std::string username;
    std::string password;
    std::string clientId;
    std::string drawingId;
    std::string sessionId;
    int32_t timeoutMs = 5000;
};

class CollabRuntimeConfigLoader {
public:
    static CollabRuntimeConfig load(const std::string& path);
    // 保存协同运行时配置到 JSON（QSaveFile 原子写）；失败返回 false。
    static bool save(const std::string& path, const CollabRuntimeConfig& config);

private:
    static std::string resolve(const std::string& value);
};

}  // namespace collab
}  // namespace sketchcad
