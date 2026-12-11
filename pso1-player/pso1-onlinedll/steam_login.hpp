#pragma once
#include "ranked_invite.hpp"
#include <regex>
#include <wincrypt.h>
#include <ctime>
#pragma comment(lib,"crypt32.lib")

namespace PsoSteamLogin {
inline constexpr wchar_t CacheKey[] = L"Software\\PSO\\SteamLogin";
inline bool Activate(const std::wstring& token, const std::string& id) {
    static const std::wregex format(LR"(^7656119[0-9]{10}\.[0-9]{1,12}\.[0-9a-f]{64}\.[0-9a-f]{64}$)");
    if (!std::regex_match(token, format) || token.substr(0,17) != std::wstring(id.begin(),id.end())) return false;
    return std::stoll(token.substr(18,token.find(L'.',18)-18)) > std::time(nullptr)+30;
}
inline std::wstring Restore(const std::string& id) {
    if (id.empty()) return {};
    BYTE buffer[1024]{};
    DWORD bytes = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER,CacheKey,L"Session",RRF_RT_REG_BINARY,nullptr,buffer,&bytes) != ERROR_SUCCESS)
        return {};
    DATA_BLOB encrypted{bytes,buffer}, decoded{};
    if (!CryptUnprotectData(&encrypted,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&decoded)) return {};
    std::wstring token;
    if (decoded.cbData % sizeof(wchar_t) == 0 && decoded.cbData <= 170 * sizeof(wchar_t))
        token.assign(reinterpret_cast<const wchar_t*>(decoded.pbData),decoded.cbData / sizeof(wchar_t));
    SecureZeroMemory(decoded.pbData,decoded.cbData);
    LocalFree(decoded.pbData);
    return Activate(token,id) ? token : std::wstring{};
}
inline std::string LocalSteamId() {
    using PsoRankedInvite::Steam;
    const auto userApi = Steam<void*(*)()>("SteamAPI_SteamUser_v021");
    const auto loggedOn = Steam<bool(*)(void*)>("SteamAPI_ISteamUser_BLoggedOn");
    const auto identity = Steam<std::uint64_t(*)(void*)>("SteamAPI_ISteamUser_GetSteamID");
    auto* user = userApi ? userApi() : nullptr;
    if (!user || !loggedOn || !identity || !loggedOn(user)) return {};
    const auto id = std::to_string(identity(user));
    return id.size() == 17 && id.starts_with("7656119") ? id : std::string{};
}
}
