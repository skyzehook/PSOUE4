#pragma once
#include <charconv>
#include <ctime>
#include <string>
#include "lobby_registry.hpp"

namespace PsoAccount {
inline bool RequiresSession(const std::string& path) {
    return path == "/PSO-Login1-6" || path == "/PSO-CreateGameSession" ||
           path == "/PSO-JoinGameSession" || path == "/api/ranked/search" || path == "/api/ranked/cancel" || path == "/api/security/anticheat";
}

inline bool Hex64(const std::string& value) {
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string::npos;
}

inline bool GuestId(const std::string& id) {
    return PsoLobby::ValidClaimedSteamId(id) && id.front() == '9';
}

template<class Sign>
std::string GuestSession(const std::string& key, std::time_t now, Sign sign) {
    if (!Hex64(key)) return {};
    const auto identity = sign("pso-guest-id-v1:" + key);
    if (!Hex64(identity)) return {};
    unsigned long long number = 0;
    const auto parsed = std::from_chars(identity.data(), identity.data() + 16, number, 16);
    if (parsed.ec != std::errc{}) return {};
    const auto id = std::to_string(90000000000000000ULL + number % 10000000000000000ULL);
    const auto claims = id + "." + std::to_string(now + 23 * 60 * 60) + "." + identity;
    const auto signature = sign("pso-guest-session-v1:" + claims);
    return Hex64(signature) ? claims + "." + signature : std::string{};
}

template<class Sign>
bool Matches(const std::string& token, const std::string& claimedId,
             std::time_t now, Sign sign) {
    if (token.size() > 170 || !PsoLobby::ValidClaimedSteamId(claimedId)) return false;
    const auto first = token.find('.');
    if (first == std::string::npos || token.substr(0, first) != claimedId) return false;
    const auto second = token.find('.', first + 1);
    if (second == std::string::npos) return false;
    const auto third = token.find('.', second + 1);
    if (third == std::string::npos) return false;
    const auto randomId = token.substr(second + 1, third - second - 1);
    const auto signature = token.substr(third + 1);
    if (!Hex64(randomId) || !Hex64(signature)) return false;
    long long expires = 0;
    const auto* begin = token.data() + first + 1;
    const auto* end = token.data() + second;
    const auto parsed = std::from_chars(begin, end, expires);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        expires <= now || expires - now > 24 * 60 * 60) return false;

    const auto domain = GuestId(claimedId) ? "pso-guest-session-v1:" : "pso-steam-openid-session-v1:";
    const auto expected = sign(domain + token.substr(0, third));
    if (!Hex64(expected)) return false;
    unsigned difference = 0;
    for (size_t i = 0; i < signature.size(); ++i)
        difference |= static_cast<unsigned char>(signature[i] ^ expected[i]);
    return difference == 0;
}
}
