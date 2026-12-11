#pragma once
#include <string>

namespace PsoBuild {
inline constexpr const char* Required = "17";
inline constexpr const char* LauncherVersion = "15";

inline bool ValidTarget(const std::string& target, const char* version = Required) {
    const auto q = target.find('?');
    if (q == std::string::npos) return false;
    bool found = false;
    for (std::size_t pos = q + 1; pos <= target.size();) {
        const auto end = target.find('&', pos);
        const auto pair = target.substr(pos, end == std::string::npos ? end : end - pos);
        const auto eq = pair.find('=');
        if (pair.substr(0, eq) == "v") {
            if (found || eq == std::string::npos || pair.substr(eq + 1) != version) return false;
            found = true;
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return found;
}

inline bool Protected(const std::string& path) {
    const char* paths[] = {
        "/PSO-Login1-6", "/internal/vds-login", "/PSO-LoginMP1-6-4", "/PSO-RequestServerList",
        "/PSO-CreateGameSession", "/PSO-JoinGameSession", "/api/lobbies",
        "/api/host/register", "/api/host/heartbeat", "/api/host/bootstrap",
        "/api/dynamic/config", "/api/cosmetics/catalog", "/api/security/anticheat",
        "/api/ranked/search", "/api/ranked/cancel", "/api/ranked/leaderboards"
    };
    for (const auto* p : paths) if (path == p) return true;
    return false;
}
}
