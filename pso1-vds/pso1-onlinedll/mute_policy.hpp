#pragma once
#include <string>
#include <unordered_map>
#include <cstdint>
#include <limits>
namespace PsoMutePolicy {
inline constexpr const char* Owner = "76561198988057990";
inline bool SteamId(const std::string& id) {
    if (id.size() != 17 || (id.compare(0, 7, "7656119") != 0 && id.front() != '9')) return false;
    return id.find_first_not_of("0123456789") == std::string::npos;
}
inline bool Timestamp(const std::string& s, std::int64_t& out) {
    if (s.empty() || s.size() > 19) return false;
    std::int64_t n = 0;
    for (const char c : s) {
        if (c < '0' || c > '9' || n > ((std::numeric_limits<std::int64_t>::max)() - (c - '0')) / 10) return false;
        n = n * 10 + (c - '0');
    }
    out = n; return true;
}
struct Record { std::string reason; std::int64_t expires = 0; };
inline bool Decode(const std::string& filename, const std::unordered_map<std::string, std::string>& fields,
                   std::string& id, Record& record) {
    const auto get = [&](const char* k) -> std::string {
        const auto it = fields.find(k); return it == fields.end() ? std::string{} : it->second;
    };
    id = get("steamid");
    if (!SteamId(id) || id == Owner || filename != "s-" + id + ".json") return false;
    const auto reason = get("reason"); std::int64_t created = 0, expires = 0;
    if (reason.empty() || reason.size() > 512 || !Timestamp(get("created"), created) ||
        !Timestamp(get("expires"), expires) || expires <= created || expires - created > 2592000) return false;
    record = {reason, expires}; return true;
}
inline bool Active(const Record& record, std::int64_t now) { return record.expires > now; }
}
