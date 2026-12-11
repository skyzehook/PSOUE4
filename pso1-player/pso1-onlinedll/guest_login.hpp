#pragma once

#include <array>
#include <future>
#include <wincrypt.h>
#include "host_network.hpp"
#include "anti-cheat.hpp"

#pragma comment(lib,"crypt32.lib")

namespace PsoGuestLogin {
inline bool IsGuest(const std::string& id) {
    return PsoNet::ValidClaimedSteamId(id) && id.front() == '9';
}

inline bool ReadKey(std::array<BYTE,32>& key) {
    constexpr auto path = L"Software\\PSO\\GuestLogin";
    BYTE buffer[1024]{};
    DWORD size = sizeof(buffer);
    const auto status = RegGetValueW(HKEY_CURRENT_USER,path,L"Key",RRF_RT_REG_BINARY,nullptr,buffer,&size);
    if (status == ERROR_SUCCESS) {
        DATA_BLOB encrypted{size,buffer}, plain{};
        if (!CryptUnprotectData(&encrypted,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain))
            return false;
        const bool valid = plain.cbData == key.size();
        if (valid) std::copy_n(plain.pbData, key.size(), key.begin());
        SecureZeroMemory(plain.pbData, plain.cbData);
        LocalFree(plain.pbData);
        return valid;
    }
    if (status != ERROR_FILE_NOT_FOUND && status != ERROR_PATH_NOT_FOUND) return false;
    if (BCryptGenRandom(nullptr,key.data(),static_cast<ULONG>(key.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return false;
    DATA_BLOB plain{static_cast<DWORD>(key.size()),key.data()}, encrypted{};
    if (!CryptProtectData(&plain,L"PSO guest key",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&encrypted))
        return false;
    const bool saved = RegSetKeyValueW(HKEY_CURRENT_USER,path,L"Key",REG_BINARY,
        encrypted.pbData,encrypted.cbData) == ERROR_SUCCESS;
    LocalFree(encrypted.pbData);
    return saved;
}

inline std::wstring DeviceHeaders() {
    std::wstring headers;
    const auto& device = PsoAntiCheat::Device();
    const auto& hardware = PsoAntiCheat::Hardware();
    if (!device.empty()) headers += L"X-PSO-Device: " + std::wstring(device.begin(),device.end()) + L"\r\n";
    if (!hardware.empty()) headers += L"X-PSO-Hardware: " + std::wstring(hardware.begin(),hardware.end()) + L"\r\n";
    return headers;
}

inline PsoNet::HttpReply Request() {

    const auto mutex = CreateMutexW(nullptr,FALSE,L"Local\\PSO.GuestLoginKey");
    if (!mutex) return {};
    const auto wait = WaitForSingleObject(mutex,3000);
    std::array<BYTE,32> key{};
    const bool owns = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    const bool loaded = owns && ReadKey(key);
    if (owns) ReleaseMutex(mutex);
    CloseHandle(mutex);
    if (!loaded) {
        SecureZeroMemory(key.data(),key.size());
        return {};
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string body = "{\"guestkey\":\"";
    for (auto byte : key) {
        body += hex[byte >> 4];
        body += hex[byte & 15];
    }
    body += "\"}";
    SecureZeroMemory(key.data(),key.size());
    auto reply = PsoNet::PostJson(L"/PSO-Login1-6",body,DeviceHeaders());
    SecureZeroMemory(body.data(),body.size());
    return reply;
}
}
