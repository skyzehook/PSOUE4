#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <WinSock2.h>
#include <Windows.h>
#include <TlHelp32.h>
#include <WinTrust.h>
#include <Softpub.h>
#include <cmath>
#include <winioctl.h>
#include <mutex>
#include "host_network.hpp"
#include "relay_native.hpp"
#include "SDK/Engine_classes.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "SDK/SP_Character_classes.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include "anti-cheat.hpp"
#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Wintrust.lib")

namespace PsoAntiCheat {
const std::string& Device() {
    static const std::string device = [] {
        char guid[128]{};
        DWORD bytes = sizeof(guid);
        if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid",
                RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, guid, &bytes) != ERROR_SUCCESS ||
            bytes < 2 || bytes > sizeof(guid)) return std::string{};
        static constexpr unsigned char domain[] = "pso-device-v1";
        auto hash = PsoRelay::Hmac(domain, sizeof(domain)-1, PsoRelay::Bytes(guid, guid + bytes-1));
        SecureZeroMemory(guid, sizeof(guid));
        return PsoRelay::Hex(hash);
    }();
    return device;
}

static void AppendSerial(std::string& data, std::string_view label, std::string_view value) {
    const auto start = value.find_first_not_of(" \t");
    if (start == std::string_view::npos) return;
    value = value.substr(start, value.find_last_not_of(" \t") - start + 1);
    if (value.size() < 4 || value.size() > 128) return;
    std::string normalized(value);
    for (auto& c : normalized) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (normalized == "DEFAULT STRING" || normalized == "TO BE FILLED BY O.E.M." ||
        normalized == "SYSTEM SERIAL NUMBER" || normalized == "NONE" ||
        normalized.find_first_not_of("0F- ") == std::string::npos) return;
    data.append(label);
    data.append(std::to_string(normalized.size()));
    data.push_back(':');
    data.append(normalized);
    SecureZeroMemory(normalized.data(), normalized.size());
}

static void ReadFirmware(std::string& data) {
    constexpr DWORD provider = 0x52534D42;
    const auto size = GetSystemFirmwareTable(provider, 0, nullptr, 0);
    if (size < 8 || size > 1024 * 1024) return;
    std::vector<unsigned char> buffer(size);
    if (GetSystemFirmwareTable(provider, 0, buffer.data(), size) != size) return;
    size_t pos = 8;
    while (pos + 4 <= size) {
        const auto type = buffer[pos], length = buffer[pos + 1];
        if (length < 4 || pos + length > size || type == 127) break;
        auto strings = pos + length;
        auto end = strings;
        while (end + 1 < size && (buffer[end] || buffer[end + 1])) ++end;
        if (end + 1 >= size) break;
        const int field = type == 1 || type == 2 || type == 3 ? 7 : -1;
        if (field >= 0 && length > field && buffer[pos + field]) {
            unsigned index = 1;
            while (strings <= end && index <= buffer[pos + field]) {
                auto stop = strings;
                while (stop <= end && buffer[stop]) ++stop;
                if (index == buffer[pos + field]) {
                    AppendSerial(data, type == 1 ? "system" : type == 2 ? "board" : "chassis",
                        {reinterpret_cast<const char*>(buffer.data() + strings), stop - strings});
                    break;
                }
                strings = stop + 1;
                ++index;
            }
        }
        pos = end + 2;
    }
    SecureZeroMemory(buffer.data(), buffer.size());
}

static void ReadSystemDisk(std::string& data) {
    wchar_t windows[MAX_PATH]{};
    const auto count = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
    if (count < 3 || count >= ARRAYSIZE(windows) || windows[1] != L':') return;
    const std::wstring volume = std::wstring(L"\\\\.\\") + windows[0] + L":";
    HANDLE handle = CreateFileW(volume.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    STORAGE_DEVICE_NUMBER number{};
    DWORD bytes = 0;
    const bool found = DeviceIoControl(handle, IOCTL_STORAGE_GET_DEVICE_NUMBER,
        nullptr, 0, &number, sizeof(number), &bytes, nullptr) != FALSE;
    CloseHandle(handle);
    if (!found || number.DeviceType != FILE_DEVICE_DISK) return;
    const auto path = L"\\\\.\\PhysicalDrive" + std::to_wstring(number.DeviceNumber);
    handle = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return;
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    alignas(STORAGE_DEVICE_DESCRIPTOR) char buffer[4096]{};
    const bool read = DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query,
        sizeof(query), buffer, sizeof(buffer), &bytes, nullptr) != FALSE;
    CloseHandle(handle);
    if (read && bytes >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
        const auto* descriptor = reinterpret_cast<const STORAGE_DEVICE_DESCRIPTOR*>(buffer);
        const auto offset = descriptor->SerialNumberOffset;
        if (offset && offset < bytes) {
            const auto* end = static_cast<const char*>(std::memchr(buffer + offset, 0, bytes - offset));
            if (end) AppendSerial(data, "disk", {buffer + offset, static_cast<size_t>(end - buffer - offset)});
        }
    }
    SecureZeroMemory(buffer, sizeof(buffer));
}

const std::string& Hardware() {
    static const std::string summary = [] {
        std::string data;
        ReadFirmware(data);
        ReadSystemDisk(data);
        if (data.empty()) return std::string{};
        static constexpr unsigned char domain[] = "pso-hardware-v2";
        auto hash = PsoRelay::Hmac(domain, sizeof(domain)-1, PsoRelay::Bytes(data.begin(), data.end()));
        SecureZeroMemory(data.data(), data.size());
        return PsoRelay::Hex(hash);
    }();
    return summary;
}
struct Alert {
    std::string id, kind;
    float value = 0;
    ULONGLONG retryAt = 0;
    ULONGLONG retryDelay = 2000;
    std::string details;
};
static std::mutex alertMutex;
static constexpr size_t fovSlot = 3;
static constexpr size_t moduleSlot = 5;
static constexpr size_t unexpectedModuleSlot = moduleSlot + 1;
static std::array<Alert, unexpectedModuleSlot + 1> alerts;
static std::string moduleScanAccount;

static int DetectUe4ssModules() {
    wchar_t gamePath[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, gamePath, ARRAYSIZE(gamePath));
    const auto* gameName = length && length < ARRAYSIZE(gamePath) ? wcsrchr(gamePath, L'\\') : nullptr;
    const int directoryLength = gameName ? static_cast<int>(gameName - gamePath) : 0;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) return 0;

    int evidence = 0;
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    for (BOOL found = Module32FirstW(snapshot, &module); found; found = Module32NextW(snapshot, &module)) {
        if (_wcsicmp(module.szModule, L"UE4SS.dll") == 0) {
            evidence |= 1;
        } else if (directoryLength && _wcsicmp(module.szModule, L"dwmapi.dll") == 0) {
            const auto* name = wcsrchr(module.szExePath, L'\\');
            if (name && name - module.szExePath == directoryLength &&
                CompareStringOrdinal(module.szExePath, directoryLength, gamePath, directoryLength, TRUE) == CSTR_EQUAL)
                evidence |= 2;
        }
    }
    CloseHandle(snapshot);
    return evidence;
}

static bool SamePath(std::wstring_view a, std::wstring_view b) {
    return !a.empty() && a.size() == b.size() &&
        CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

static bool InDirectory(std::wstring_view path, std::wstring_view dir) {
    return !dir.empty() && path.size() > dir.size() && path[dir.size()] == L'\\' &&
        SamePath(path.substr(0, dir.size()), dir);
}

static bool ExpectedGameModule(std::wstring_view relative) {
    static constexpr std::wstring_view releaseModules[] = {
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\chrome_elf.dll)",
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\d3dcompiler_43.dll)",
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\d3dcompiler_47.dll)",
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\libEGL.dll)",
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\libGLESv2.dll)",
        LR"(Engine\Binaries\ThirdParty\CEF3\Win64\libcef.dll)",
        LR"(Engine\Binaries\ThirdParty\DbgHelp\dbghelp.dll)",
        LR"(Engine\Binaries\ThirdParty\NVIDIA\GeForceNOW\Win64\GfnRuntimeSdk.dll)",
        LR"(Engine\Binaries\ThirdParty\NVIDIA\NVaftermath\Win64\GFSDK_Aftermath_Lib.x64.dll)",
        LR"(Engine\Binaries\ThirdParty\Ogg\Win64\VS2015\libogg_64.dll)",
        LR"(Engine\Binaries\ThirdParty\OpenXR\win64\openxr_loader.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\APEX_Clothing_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\APEX_Destructible_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\APEX_Legacy_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\ApexFramework_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\NvCloth_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\PhysX3Common_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\PhysX3Cooking_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\PhysX3_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\PxFoundation_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\PhysX3\Win64\VS2015\PxPvdSDK_x64.dll)",
        LR"(Engine\Binaries\ThirdParty\Steamworks\Steamv151\Win64\steam_api64.dll)",
        LR"(Engine\Binaries\ThirdParty\Vorbis\Win64\VS2015\libvorbis_64.dll)",
        LR"(Engine\Binaries\ThirdParty\Vorbis\Win64\VS2015\libvorbisfile_64.dll)",
        LR"(Engine\Binaries\ThirdParty\Windows\XAudio2_9\x64\xaudio2_9redist.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-auth.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-cal.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-common.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-compression.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-event-stream.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-http.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-io.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-mqtt.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-s3.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-c-sdkutils.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-checksums.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-cpp-sdk-core.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-cpp-sdk-gamelift.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftClient\Source\ThirdParty\AwsGameLiftClientLibrary\Lib\Win64\aws-crt-cpp.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftServer\Source\ThirdParty\AwsGameLiftServerLibrary\Lib\Win64\aws-cpp-sdk-gamelift-server.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftServer\Source\ThirdParty\AwsGameLiftServerLibrary\Lib\Win64\libcrypto-1_1-x64.dll)",
        LR"(Engine\Plugins\Marketplace\AwsGameLiftServer\Source\ThirdParty\AwsGameLiftServerLibrary\Lib\Win64\libssl-1_1-x64.dll)",
        LR"(Engine\Plugins\Marketplace\SCUE4\Source\ThirdParty\x64\dxgi.dll)",
        LR"(ProSoccerOnline\Binaries\Win64\dxgi.dll)",
        LR"(ProSoccerOnline\Binaries\Win64\OpenImageDenoise.dll)",
        LR"(ProSoccerOnline\Binaries\Win64\profapi.dll)",
        LR"(ProSoccerOnline\Binaries\Win64\tbb12.dll)",
    };
    return std::any_of(std::begin(releaseModules), std::end(releaseModules),
        [&](std::wstring_view module) { return SamePath(relative, module); });
}

static bool HasTrustedSignature(const wchar_t* path) {
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = path;
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &file;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    trust.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG result = WinVerifyTrust(nullptr, &policy, &trust);
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &trust);
    return result == ERROR_SUCCESS;
}

static std::string UnexpectedModules() {
    wchar_t exe[MAX_PATH]{}, windows[MAX_PATH]{};
    const auto exeLength = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    const auto winLength = GetSystemWindowsDirectoryW(windows, ARRAYSIZE(windows));
    if (!exeLength || exeLength >= ARRAYSIZE(exe)) return {};
    const std::wstring_view executable(exe, exeLength);
    const auto directory = executable.substr(0, executable.find_last_of(L'\\'));
    constexpr std::wstring_view suffix = LR"(\ProSoccerOnline\Binaries\Win64)";
    const auto root = directory.size() > suffix.size() &&
        SamePath(directory.substr(directory.size() - suffix.size()), suffix)
        ? directory.substr(0, directory.size() - suffix.size()) : std::wstring_view{};
    const std::wstring windowsRoot = winLength && winLength < ARRAYSIZE(windows) ? std::wstring(windows, winLength) : L"";
    const auto system32 = windowsRoot + LR"(\System32)";
    const auto winSxs = windowsRoot + LR"(\WinSxS)";

    std::vector<std::string> names;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snapshot == INVALID_HANDLE_VALUE) return {};
    MODULEENTRY32W module{};
    module.dwSize = sizeof(module);
    for (BOOL found = Module32FirstW(snapshot, &module); found; found = Module32NextW(snapshot, &module)) {
        const std::wstring_view path(module.szExePath), name(module.szModule);
        if (name.empty() || SamePath(path, executable) || SamePath(name, L"UE4SS.dll") ||
            (SamePath(name, L"dwmapi.dll") && SamePath(path.substr(0, path.find_last_of(L'\\')), directory))) continue;
        if (!windowsRoot.empty() && (InDirectory(path, system32) || InDirectory(path, winSxs))) continue;
        const bool inGame = InDirectory(path, root);
        if (inGame && ExpectedGameModule(path.substr(root.size() + 1))) continue;
        if (!inGame && !InDirectory(path, directory) && HasTrustedSignature(module.szExePath)) continue;

        std::string label;
        for (const wchar_t ch : name.substr(0, 80)) {
            const bool safe = (ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') ||
                (ch >= L'0' && ch <= L'9') || ch == L'.' || ch == L'_' || ch == L'-' || ch == L' ';
            label += safe ? static_cast<char>(ch) : '_';
        }
        if (std::find(names.begin(), names.end(), label) == names.end()) names.push_back(std::move(label));
    }
    CloseHandle(snapshot);

    std::sort(names.begin(), names.end());
    std::string report;
    for (size_t i = 0; i < std::min(names.size(), size_t{5}); ++i) {
        if (!report.empty()) report += ", ";
        report += names[i];
    }
    return report;
}

static void ServiceModuleScan() {
    static ULONGLONG nextScan = 0;
    const auto now = GetTickCount64();
    if (now < nextScan) return;
    std::string account;
    {
        std::lock_guard<std::mutex> lock(alertMutex);
        account.swap(moduleScanAccount);
    }
    if (account.empty()) return;
    nextScan = now + 15000;
    auto details = UnexpectedModules();
    if (details.empty()) return;

    std::lock_guard<std::mutex> lock(alertMutex);
    auto& alert = alerts[unexpectedModuleSlot];
    if (alert.id != account) {
        alert = {std::move(account), "unexpected_module"};
        alert.details = std::move(details);
    }
}

void Sample() {
    static SDK::UWorld* previous = nullptr;
    static int previousIndex = -1, timerStrikes = 0;
    static std::array<ULONGLONG, alerts.size()> lastReport{};
    static ULONGLONG nextModuleScan = 0;
    static ULONGLONG clockStart = 0, tickStart = 0;
    static LARGE_INTEGER counterStart{}, frequency{};
    static int sprintPawnIndex = -1;
    static ULONGLONG sprintSince = 0;
    static ULONGLONG wideViewSince = 0;
    static int wideViewPawnIndex = -1;
    static bool fovReported = false;
    static float startStamina = 0.0f;
    auto* world = SDK::UWorld::GetWorld();
    auto* pawn = world ? SDK::UGameplayStatics::GetPlayerCharacter(world, 0) : nullptr;
    const bool online = pawn && world->NetDriver && world->NetDriver->ServerConnection;
    if (!online || world != previous || world->Index != previousIndex) {
        previous = world;
        previousIndex = world ? world->Index : -1;
        timerStrikes = 0;
        clockStart = 0;
        sprintSince = 0;
        wideViewSince = 0;
        fovReported = false;
        if (!online && nextModuleScan) {
            std::lock_guard<std::mutex> lock(alertMutex);
            moduleScanAccount.clear();
        }
        nextModuleScan = 0;
        if (!online) return;
    }

    const auto global = SDK::UGameplayStatics::GetGlobalTimeDilation(world);
    const auto custom = pawn->CustomTimeDilation;
    const auto deviates = [](float v) { return std::isfinite(v) && std::abs(v - 1.0f) >= 0.0000005f; };
    const bool globalChanged = deviates(global), customChanged = deviates(custom);

    ULONGLONG clock = 0;
    if (!QueryUnbiasedInterruptTime(&clock)) return;
    const auto tick = GetTickCount64();
    int moduleEvidence = 0;
    const bool scanModules = tick >= nextModuleScan;
    if (scanModules) {
        moduleEvidence = DetectUe4ssModules();
        nextModuleScan = tick + 5000;
    }
    LARGE_INTEGER counter{};
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    const bool counterAvailable = frequency.QuadPart > 0 && QueryPerformanceCounter(&counter);
    float ratio = 1.0f;
    bool clockSample = false;
    if (!clockStart || clock < clockStart || tick < tickStart) {
        clockStart = clock;
        tickStart = tick;
        counterStart = counter;
        timerStrikes = 0;
    } else if (clock - clockStart >= 80000000ULL) {
        const auto elapsed = (clock - clockStart) / 10000000.0;
        double speed = (tick - tickStart) / (elapsed * 1000.0);
        if (counterAvailable && counterStart.QuadPart > 0 && counter.QuadPart >= counterStart.QuadPart)
            speed = std::max(speed, (counter.QuadPart - counterStart.QuadPart) / (frequency.QuadPart * elapsed));
        ratio = static_cast<float>(speed);
        clockSample = true;
        timerStrikes = std::isfinite(ratio) && ratio >= 1.007f && ratio <= 1000
            ? std::min(timerStrikes + 1, 2) : 0;
        clockStart = clock;
        tickStart = tick;
        counterStart = counter;
    }
    float fov = 0.0f;
    float renderedFov = 0.0f;
    float componentFov = 0.0f;
    float stamina = 0.0f;
    bool staminaFrozen = false;
    if (pawn->IsA(SDK::ASP_Character_C::StaticClass())) {
        auto* character = static_cast<SDK::ASP_Character_C*>(pawn);
        auto* controller = SDK::UGameplayStatics::GetPlayerController(world, 0);
        if (controller && controller->IsA(SDK::ASP_Controller_C::StaticClass())) {
            const auto* local = static_cast<SDK::ASP_Controller_C*>(controller);
            fov = local->Threerd_Person_FOV;
            const auto* camera = local->PlayerCameraManager;
            const auto* thirdPerson = character->ThreerdPersonCamera;
            if (!local->OnestPersonCamera && thirdPerson && thirdPerson->IsActive()) {
                componentFov = thirdPerson->FieldOfView;
                if (camera) renderedFov = camera->GetFOVAngle();
            }
        }
        stamina = character->Stamina;
        const auto* movement = character->CharacterMovement;
        const bool draining = character->Sprinting && character->InputEnabled &&
            !character->StaminaCooldown && character->EmoteState == 0 &&
            std::isfinite(stamina) && stamina > 0.001f && movement &&
            movement->MovementMode == SDK::EMovementMode::MOVE_Walking &&
            std::hypot(movement->Velocity.X, movement->Velocity.Y) > 80.0f;
        if (!draining) {
            sprintSince = 0;
        } else if (!sprintSince || sprintPawnIndex != pawn->Index ||
                   clock < sprintSince || std::abs(stamina - startStamina) > 0.0001f) {
            sprintPawnIndex = pawn->Index;
            sprintSince = clock;
            startStamina = stamina;
        } else {
            staminaFrozen = clock - sprintSince >= 20000000ULL;
        }
    } else {
        sprintSince = 0;
    }
    const bool settingsExceeded = std::isfinite(fov) && fov > 120.0f;

    const auto exceedsRuntimeLimit = [](float value) {
        return std::isfinite(value) && value > 120.01f && value < 180.0f &&
            std::abs(value - 140.0f) > 0.01f;
    };
    const float runtimeFov = exceedsRuntimeLimit(renderedFov) ? renderedFov : componentFov;
    const bool wideView = exceedsRuntimeLimit(runtimeFov);
    if (!wideView) {
        wideViewSince = 0;
    } else if (!wideViewSince || clock < wideViewSince || wideViewPawnIndex != pawn->Index) {
        wideViewSince = clock;
        wideViewPawnIndex = pawn->Index;
    }
    const bool renderedExceeded = wideViewSince && clock - wideViewSince >= 20000000ULL;
    const bool fovExceeded = settingsExceeded || renderedExceeded;
    if (!settingsExceeded && !wideView) fovReported = false;
    if (renderedExceeded) fov = runtimeFov;
    if (!globalChanged && !customChanged && !(clockSample && timerStrikes >= 2) &&
        !fovExceeded && !staminaFrozen && !scanModules) return;
    auto* instance = world->OwningGameInstance;
    if (!instance || !instance->IsA(SDK::UPSO_GameInstance_C::StaticClass())) return;
    auto id = static_cast<SDK::UPSO_GameInstance_C*>(instance)->SteamID.ToString();
    if (!PsoNet::ValidClaimedSteamId(id)) return;
    std::lock_guard<std::mutex> lock(alertMutex);
    if (scanModules) moduleScanAccount = id;
    const auto queue = [&](size_t slot, bool ready, const char* kind, float value) {
        const ULONGLONG cooldown = slot == fovSlot ? 50000000ULL : 600000000ULL;
        if (!ready || value < 0 || value > 1000 || alerts[slot].id == id ||
            (lastReport[slot] && clock - lastReport[slot] < cooldown)) return false;
        alerts[slot] = {id, kind, value};
        lastReport[slot] = clock;
        return true;
    };
    queue(0, globalChanged, "global_dilation", global);
    queue(1, customChanged, "custom_dilation", custom);
    queue(2, clockSample && timerStrikes >= 2, "clock_ratio", ratio);
    if (!fovReported) fovReported = queue(fovSlot, fovExceeded, "fov_limit", fov);
    queue(4, staminaFrozen, "stamina_frozen", stamina);
    queue(moduleSlot, moduleEvidence != 0, "ue4ss_module", static_cast<float>(moduleEvidence));
}
void Service() {
    ServiceModuleScan();
    Alert pending;
    size_t slot;
    {
        std::lock_guard<std::mutex> lock(alertMutex);
        const auto now = GetTickCount64();
        const auto due = [now](const Alert& item) { return !item.id.empty() && item.retryAt <= now; };
        auto ready = alerts.begin() + fovSlot;
        if (!due(*ready)) ready = std::find_if(alerts.begin(), alerts.end(), due);
        if (ready == alerts.end()) return;
        slot = static_cast<size_t>(ready - alerts.begin());
        pending = *ready;
    }

    const auto complete = [&](bool delivered) {
        std::lock_guard<std::mutex> lock(alertMutex);
        auto& alert = alerts[slot];
        if (alert.id != pending.id) return;
        if (delivered) {
            alert = {};
        } else {
            alert.retryAt = GetTickCount64() + alert.retryDelay;
            alert.retryDelay = std::min(alert.retryDelay * 2, 60000ULL);
        }
    };
    wchar_t token[171]{};
    const auto count = GetEnvironmentVariableW(L"PSO_STEAM_ACCOUNT_SESSION", token, 171);
    if (!count || count >= 171 ||
        std::wstring_view(token, count).find_first_not_of(L"0123456789abcdef.") != std::wstring_view::npos) {
        SecureZeroMemory(token, sizeof(token));
        complete(false);
        return;
    }
    std::wstring headers = L"X-PSO-Account-Session: ";
    headers.append(token, count);
    headers += L"\r\n";
    SecureZeroMemory(token, sizeof(token));
    const auto body = "{\"steamid\":" + PsoNet::JsonQuote(pending.id) + ",\"kind\":" +
        PsoNet::JsonQuote(pending.kind) + ",\"value\":" + PsoNet::JsonQuote(pending.details.empty() ? std::to_string(pending.value) : pending.details) + "}";
    const auto reply = PsoNet::PostJson(L"/api/security/anticheat", body, headers);
    SecureZeroMemory(headers.data(), headers.size()*sizeof(wchar_t));
    complete(reply.status == 200);
}
}
