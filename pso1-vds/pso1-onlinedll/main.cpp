#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <WinSock2.h>
#include <Windows.h>
#include <TlHelp32.h>
#include <Shellapi.h>
#include <atomic>
#include <array>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <iostream>
#include <iomanip>
#include <string>
#include <cstring>
#include <cstddef>
#include <mutex>
#include <initializer_list>
#include "host_network.hpp"
#include "login_retry_policy.hpp"
#include "menu_login_scope.hpp"
#include "relay_native.hpp"
#include "vds_host.hpp"
#include "SDK/Engine_classes.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "SDK/Intro_classes.hpp"
#include "SDK/MainMenu_classes.hpp"
#include "intro_policy.hpp"
#include "room_leadership.hpp"
#include "team_size_policy.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/CustomLobbies_classes.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/MatchController_Regulation_classes.hpp"
#include "SDK/MatchController_Regulation_parameters.hpp"
#include "SDK/MatchController_Indoor_classes.hpp"
#include "SDK/MatchController_Indoor_parameters.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include "SDK/VaRest_classes.hpp"
#include "stamina_balance.hpp"
#include "server_mute.hpp"
#pragma comment(lib, "User32.lib")
#pragma comment(lib, "Winhttp.lib")
#pragma comment(lib, "Shell32.lib")

namespace {
    constexpr wchar_t Target[] = L"http://127.0.0.1:1338/internal/vds-login";
    constexpr char TargetA[] = "http://127.0.0.1:1338/internal/vds-login";
    constexpr char Source[] = "https://d26fkfopzr4x6n.cloudfront.net/PSO-Login1-6";

    bool PatchLoginRoutes();
    bool PatchLobbyRoutes();
    bool PatchHostKey(SDK::UClass*, const char*, const char*, int, std::initializer_list<int>);
    bool PatchTicketForwarding(SDK::UClass*);
    std::string hostKey;
    std::atomic<bool> directTransportReady{ false };
    void WriteDirectStatus() {
        std::ofstream out(PsoRelay::ExeDirectory() / (L"pso-direct-status-" + std::to_wstring(GetCurrentProcessId()) + L".txt"), std::ios::trunc);
        out << "Transport=DIRECT_UDP\nRelayWorker=DISABLED\nHTTPRegistrationReady="
            << (directTransportReady.load() ? "YES" : "NO") << "\n";
        std::lock_guard<std::mutex> lock(PsoRelay::diagnosticMutex);
        for (const auto& item : PsoRelay::diagnostics) out << item.first << "=" << item.second << "\n";
    }
    struct HostSample {
        bool active = false;
        std::string owner, map, world, roster, playerNames;
        int players = 0, maximum = 18;
        bool matchEnded = false;
        int redGoals = 0, blueGoals = 0;
        int forfeitWinner = 0;
        std::string redTeam, blueTeam, finishers, rankedDepartures, departureNames;
        ULONGLONG time = 0;
    };
    std::mutex sampleMutex;
    HostSample hostSample;
    struct AdminJob { std::string id, action, target, room, world; ULONGLONG deadline = 0; };
    std::mutex adminMutex;
    AdminJob adminPending;
    std::string adminAck, adminResult, adminAckRoom;
    void ExecutePendingAdmin();
    std::atomic<bool> registrationReady{ false };
    std::atomic<int> configuredMaximum{ 0 };
    bool PatchCapacitySettings(SDK::UClass*);
    HMODULE gPsoDirectDllModuleHandle{};
    HWND gameWindow{};
    DWORD windowThread{};
    UINT taskMessage{};
    std::atomic<bool> enabled{ true }, pending{ false };
    PsoVds::Config vdsConfig;
    std::atomic<ULONGLONG> lastDispatch{ 0 };
    std::mutex vdsMutex;
    struct VdsState {
        std::string owner, failure;
        ULONGLONG sampled = 0, expires = 0;
        bool responseReady = false, travelled = false;
        PsoVds::Bootstrap bootstrap;
    } vdsState;
    ULONGLONG vdsStarted = 0;
    std::atomic<bool> vdsPublished{ false }, vdsEverPublished{ false };
    void TickVdsHost();
    void ServiceVdsHost();
    void VdsFail(const std::string& reason) {
        std::lock_guard<std::mutex> lock(vdsMutex);
        if (vdsState.failure.empty()) vdsState.failure = reason;
        PsoRelay::Diagnostic("VdsHost", "FAILED");
        PsoRelay::Diagnostic("VdsFailure", vdsState.failure);
    }
    void WriteVdsStatus() {
        if (!vdsConfig.enabled) return;
        std::ofstream out(PsoRelay::ExeDirectory() / (L"pso-vds-host-status-" + std::to_wstring(vdsConfig.gamePort) + L"-" + std::to_wstring(GetCurrentProcessId()) + L".txt"), std::ios::trunc);
        out << "Mode=MANAGED_LISTEN_ROOMS\nRevision=vds-dynamic-teamsize-v3\nPID=" << GetCurrentProcessId()
            << "\nMainThread=" << windowThread << "\nUptime_ms=" << GetTickCount64() - vdsStarted << "\n";
        const auto dispatch = lastDispatch.load();
        out << "DispatcherAge_ms=" << (dispatch ? std::to_string(GetTickCount64() - dispatch) : "NO_DISPATCH") << "\n";
        std::lock_guard<std::mutex> lock(PsoRelay::diagnosticMutex);
        for (const auto& item : PsoRelay::diagnostics) out << item.first << "=" << item.second << "\n";
    }
    SDK::UVaRestRequestJSON* lastRetry{};
    int lastIndex = -1;
    enum class Task : WPARAM { Retry = 1, Inspect = 2, ListenProbe = 3, NetworkStatus = 4, HostState = 5, LagProbe = 6 };

    struct LagSample {
        ULONGLONG utcMs = 0, queueMs = 0;
        int connections = 0, serverTickLimit = 0, netTickLimit = 0;
        float worldDeltaMs = 0;
        std::array<double, 9> hostMs{};
        bool hostTask = false;
    };
    std::mutex lagMutex;
    std::vector<LagSample> lagSamples;
    DWORD lagQueueMs = 0;

    void RecordLagSample(LagSample sample) {
        auto* world = SDK::UWorld::GetWorld();
        auto* driver = world ? world->NetDriver : nullptr;
        if (!driver || driver->ServerConnection) return;
        FILETIME now{};
        GetSystemTimePreciseAsFileTime(&now);
        ULARGE_INTEGER time{};
        time.LowPart = now.dwLowDateTime;
        time.HighPart = now.dwHighDateTime;
        sample.utcMs = time.QuadPart / 10000ULL - 11644473600000ULL;
        sample.queueMs = lagQueueMs;
        sample.connections = driver->ClientConnections.Num();
        sample.serverTickLimit = driver->NetServerMaxTickRate;
        sample.netTickLimit = driver->MaxNetTickRate;
        sample.worldDeltaMs = SDK::UGameplayStatics::GetWorldDeltaSeconds(world) * 1000.0f;
        std::lock_guard<std::mutex> lock(lagMutex);
        if (lagSamples.size() < 512) lagSamples.push_back(sample);
    }

    void FlushLagSamples() {
        std::vector<LagSample> samples;
        {
            std::lock_guard<std::mutex> lock(lagMutex);
            samples.swap(lagSamples);
        }
        if (samples.empty()) return;
        const auto path = PsoRelay::ExeDirectory() / (L"pso-vds-lag-" +
            std::to_wstring(vdsConfig.gamePort) + L"-" + std::to_wstring(GetCurrentProcessId()) + L".csv");
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (!error && size >= 10 * 1024 * 1024) return;
        std::ofstream out(path, std::ios::app);
        if (!out) return;
        if (error || !size)
            out << "utc_epoch_ms,queue_ms,connections,NetServerMaxTickRate,MaxNetTickRate,world_delta_ms,host_task,"
                "stamina_ms,mute_ms,emote_expiry_ms,rewards_ms,prepare_ms,dribble_ms,roster_ms,host_ms,admin_ms\n";
        out << std::fixed << std::setprecision(3);
        for (const auto& sample : samples) {
            out << sample.utcMs << ',' << sample.queueMs << ',' << sample.connections << ','
                << sample.serverTickLimit << ',' << sample.netTickLimit << ',' << sample.worldDeltaMs
                << ',' << sample.hostTask;
            for (auto ms : sample.hostMs) out << ',' << ms;
            out << '\n';
        }
    }

    DWORD OldestLiveThread() {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return 0;
        THREADENTRY32 entry{}; entry.dwSize = sizeof(entry);
        ULONGLONG oldest = ~ULONGLONG{ 0 }; DWORD result = 0;
        if (Thread32First(snapshot, &entry)) do {
            if (entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
            HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE,
                entry.th32ThreadID);
            if (!thread) continue;
            FILETIME created{}, ended{}, kernel{}, user{};
            if (GetThreadTimes(thread, &created, &ended, &kernel, &user)) {
                ULARGE_INTEGER time{};
                time.LowPart = created.dwLowDateTime;
                time.HighPart = created.dwHighDateTime;
                if (time.QuadPart < oldest) {
                    oldest = time.QuadPart; result = entry.th32ThreadID;
                }
            }
            CloseHandle(thread);
        } while (Thread32Next(snapshot, &entry));
        CloseHandle(snapshot); return result;
    }
    BOOL CALLBACK FindUnrealWindow(HWND window, LPARAM result) {
        DWORD process{}; GetWindowThreadProcessId(window, &process);
        if (process != GetCurrentProcessId() || !IsWindowVisible(window) ||
            GetWindow(window, GW_OWNER)) return TRUE;
        wchar_t name[128]{}; GetClassNameW(window, name, 128);
        if (std::wcscmp(name, L"UnrealWindow") != 0) return TRUE;
        *reinterpret_cast<HWND*>(result) = window; return FALSE;
    }
    SDK::UVaRestRequestJSON* CurrentLogin(SDK::UPSO_GameInstance_C** instanceOut) {
        *instanceOut = nullptr;
        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->OwningGameInstance) return nullptr;
        auto* base = world->OwningGameInstance;
        auto* type = SDK::UPSO_GameInstance_C::StaticClass();
        if (!type || !base->IsA(type)) return nullptr;
        auto* instance = static_cast<SDK::UPSO_GameInstance_C*>(base);
        *instanceOut = instance;
        auto* request = instance->VaRestRequest;
        auto* requestType = SDK::UVaRestRequestJSON::StaticClass();
        if (!request || !requestType || !request->IsA(requestType)) return nullptr;
        const auto url = request->GetUrl().ToString();
        const auto clean = url.substr(0, url.find('?'));
        return (clean == Source || clean == TargetA) ? request : nullptr;
    }

    bool IsRuntimeWidgetObject(SDK::UObject* object) {
        const auto reject = static_cast<uint32_t>(SDK::EObjectFlags::ClassDefaultObject) |
            static_cast<uint32_t>(SDK::EObjectFlags::ArchetypeObject) |
            static_cast<uint32_t>(SDK::EObjectFlags::BeginDestroyed) |
            static_cast<uint32_t>(SDK::EObjectFlags::FinishDestroyed);
        for (int depth = 0; object && depth < 64; ++depth) {
            if ((static_cast<uint32_t>(object->Flags) & reject) != 0) return false;
            if (!object->Outer) return true;
            if (object->Outer == object) return false;
            object = object->Outer;
        }
        return false;
    }
    SDK::APlayerController* WidgetOwningPlayer(SDK::UWidget* widget) {
        auto* fn = widget ? widget->Class->GetFunction("Widget", "GetOwningPlayer") : nullptr;
        if (!fn) return nullptr;
        struct Result { SDK::APlayerController* value = nullptr; } params;
        static_assert(sizeof(Result) == 8);
        widget->ProcessEvent(fn, &params);
        return params.value;
    }
    SDK::UIntro_C* FindIntroWidget(SDK::UPSO_GameInstance_C* instance) {
        auto* world = SDK::UWorld::GetWorld();
        auto* type = SDK::UIntro_C::StaticClass();
        auto* menuType = SDK::UMainMenu_C::StaticClass();
        auto* local = world ? SDK::UGameplayStatics::GetPlayerController(world, 0) : nullptr;
        if (!instance || !world || world->OwningGameInstance != instance || !type || !menuType || !local) {
            PsoRelay::Diagnostic("IntroSelection", "WAITING_WORLD_OR_LOCAL_PLAYER"); return nullptr;
        }
        SDK::UIntro_C* selected = nullptr;
        int templates = 0, valid = 0;
        const int count = SDK::UObject::GObjects->Num();
        for (int i = 0; i < count; ++i) {
            auto* object = SDK::UObject::GObjects->GetByIndex(i);
            if (!object || !object->IsA(type)) continue;
            if (!IsRuntimeWidgetObject(object)) { ++templates; continue; }

            const auto path = object->GetFullName();
            if (path.find(" /Game/") != std::string::npos) { ++templates; continue; }
            auto* intro = static_cast<SDK::UIntro_C*>(object);
            auto* menu = intro->MainMenu;
            if (!menu || !IsRuntimeWidgetObject(menu) || !menu->IsA(menuType)) continue;
            const bool sameContext = intro->PSO_GameInstance == instance;
            const bool linked = menu->Intro == intro;
            if (!sameContext || !linked) continue;
            const bool owned = WidgetOwningPlayer(intro) == local || WidgetOwningPlayer(menu) == local;
            if (!PsoIntro::Eligible(true, sameContext, linked, owned)) continue;
            selected = intro; ++valid;
        }
        PsoRelay::Diagnostic("IntroRejectedTemplates", std::to_string(templates));
        PsoRelay::Diagnostic("IntroLiveCandidates", std::to_string(valid));
        if (valid != 1) {
            PsoRelay::Diagnostic("IntroSelection", valid ? "AMBIGUOUS_LIVE_WIDGETS" : "WAITING_LIVE_WIDGET");
            return nullptr;
        }
        PsoRelay::Diagnostic("IntroSelection", "LIVE_WIDGET_VERIFIED");
        PsoRelay::Diagnostic("IntroLivePath", selected->GetFullName());
        return selected;
    }
    bool InvokeGameLogin(SDK::UPSO_GameInstance_C* instance, SDK::UIntro_C* intro) {
        auto* function = instance ? instance->Class->GetFunction("PSO_GameInstance_C", "Login") : nullptr;
        if (!function) return false;
        struct Params { SDK::UIntro_C* intro; int32_t loginType; };
        static_assert(sizeof(Params) == 16);
        Params params{ intro, 0 };
        instance->ProcessEvent(function, &params);
        return true;
    }
    struct ScriptArrayView { unsigned char* data; int count; int capacity; };
    static_assert(sizeof(ScriptArrayView) == 16);

    int ProbeScript(SDK::UFunction* function, std::size_t arrayOffset,
        int expectedSize, int literalOffset, const char* original,
        const char* replacement, std::size_t length,
        unsigned char** destination) {
        __try {
            auto* a = reinterpret_cast<ScriptArrayView*>(
                reinterpret_cast<unsigned char*>(function) + arrayOffset);
            if (!a->data || a->count != expectedSize || a->capacity < a->count ||
                a->capacity > 4 * 1024 * 1024 || literalOffset < 0 ||
                static_cast<std::size_t>(literalOffset) + length + 2 >=
                static_cast<std::size_t>(a->count)) return 0;
            if (a->data[a->count - 1] != 0x53 || a->data[literalOffset] != 0x1f)
                return 0;
            auto* text = a->data + literalOffset + 1;
            if (text[length] != 0 || text[length + 1] != 0x16) return 0;
            int state = std::memcmp(text, original, length) == 0 ? 1 :
                std::memcmp(text, replacement, length) == 0 ? 2 : 0;
            if (state) *destination = text;
            return state;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool WriteLiteral(unsigned char* destination, const char* original,
        const char* replacement, std::size_t length) {
        __try {

            if (std::memcmp(destination, original, length) != 0) return false;
            std::memcpy(destination, replacement, length);
            return std::memcmp(destination, replacement, length) == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool PatchRoute(SDK::UClass* type, const char* className, const char* graph,
        int scriptSize, int literalOffset, const char* path) {
        if (!type) return false;
        auto* function = type->GetFunction(className, graph);
        if (!function) return false;
        const std::string original = std::string("https://d26fkfopzr4x6n.cloudfront.net") + path;
        std::string replacement = std::string("http://127.0.0.1:1338") + (std::strcmp(path, "/PSO-Login1-6") == 0 ? "/internal/vds-login" : path) + "?v=17&";
        if (replacement.size() > original.size()) return false;
        replacement.append(original.size() - replacement.size(), 'x');
        unsigned char* found = nullptr;
        int foundState = 0;
        for (std::size_t offset = 0x60; offset <= 0xA0; offset += 8) {
            unsigned char* candidate = nullptr;
            const int state = ProbeScript(function, offset, scriptSize, literalOffset,
                original.c_str(), replacement.c_str(), original.size(), &candidate);
            if (!state) continue;
            if (found && found != candidate) {
                return false;
            }
            found = candidate; foundState = state;
        }
        if (!found) {
            return false;
        }
        if (foundState == 1 && !WriteLiteral(found, original.c_str(),
            replacement.c_str(), original.size())) {
            return false;
        }
        return true;
    }
    bool PatchLoginRoutes() {
        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->OwningGameInstance) return false;
        const bool loginReady = PatchRoute(world->OwningGameInstance->Class,
            "PSO_GameInstance_C", "ExecuteUbergraph_PSO_GameInstance",
            53788, 45180, "/PSO-Login1-6");
        if (!loginReady) return false;

        auto path = SDK::UKismetSystemLibrary::MakeSoftClassPath(SDK::FString(
            L"/Game/GameModes/Multiplayer/MP_PlayerState.MP_PlayerState_C"));
        auto reference = SDK::UKismetSystemLibrary::Conv_SoftClassPathToSoftClassRef(path);
        auto* playerType = SDK::UKismetSystemLibrary::LoadClassAsset_Blocking(reference);
        return PatchRoute(playerType, "MP_PlayerState_C", "ExecuteUbergraph_MP_PlayerState",
            19703, 7897, "/PSO-LoginMP1-6-4") &&
            PatchHostKey(playerType, "MP_PlayerState_C", "ExecuteUbergraph_MP_PlayerState", 19703, { 7635 }) &&
            PatchTicketForwarding(playerType);
    }
    int ProbeKey(SDK::UFunction* function, size_t offset, int scriptSize, int literal,
        const char* replacement, unsigned char** destination, char* original) {
        __try {
            auto* a = reinterpret_cast<ScriptArrayView*>(reinterpret_cast<unsigned char*>(function) + offset);
            if (!a->data || a->count != scriptSize || a->capacity < a->count || a->capacity > 4 * 1024 * 1024 ||
                literal < 0 || literal + 38 >= a->count ||
                a->data[a->count - 1] != 0x53 || a->data[literal] != 0x1f) return 0;
            auto* text = a->data + literal + 1;
            if (text[36] || text[37] != 0x16) return 0;
            unsigned hash = 2166136261u;
            for (int i = 0; i < 36; ++i) hash = (hash ^ text[i]) * 16777619u;

            const int state = std::memcmp(text, replacement, 36) == 0 ? 2 : hash == 512354628u ? 1 : 0;
            if (state) { *destination = text; std::memcpy(original, text, 36); original[36] = 0; }
            return state;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool PatchHostKey(SDK::UClass* type, const char* className, const char* graph,
        int scriptSize, std::initializer_list<int> literals) {
        auto* function = type ? type->GetFunction(className, graph) : nullptr;
        if (!function) return false;

        if (!PsoNet::ValidKey(hostKey)) return false;
        const std::string& replacement = hostKey;
        for (int literal : literals) {
            unsigned char* found = nullptr; char original[37]{}; int state = 0;
            for (size_t offset = 0x60; offset <= 0xA0; offset += 8) {
                unsigned char* candidate = nullptr; char candidateText[37]{};
                const int s = ProbeKey(function, offset, scriptSize, literal, replacement.c_str(), &candidate, candidateText);
                if (!s) continue;
                if (found && candidate != found) return false;
                found = candidate; state = s; std::memcpy(original, candidateText, sizeof(original));
            }
            if (!found || (state == 1 && !WriteLiteral(found, original, replacement.c_str(), 36))) {
                return false;
            }
        }
        return true;
    }
    SDK::UClass* LoadBlueprintClass(const wchar_t* name) {
        const auto path = SDK::UKismetSystemLibrary::MakeSoftClassPath(SDK::FString(name));
        const auto reference = SDK::UKismetSystemLibrary::Conv_SoftClassPathToSoftClassRef(path);
        return SDK::UKismetSystemLibrary::LoadClassAsset_Blocking(reference);
    }
    int ProbeTicketForwarding(SDK::UFunction* function, size_t arrayOffset,
        const char* originalURL, const char* routedURL, size_t urlLength,
        unsigned char** destination) {
        __try {
            unsigned char* url = nullptr;
            if (!ProbeScript(function, arrayOffset, 19703, 7897, originalURL, routedURL, urlLength, &url)) return 0;
            auto* script = url - 7898;
            const int state = PsoNet::TicketForwardingState(script, 19703);
            if (!state) return 0;
            *destination = script;
            return state;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool WriteTicketForwarding(unsigned char* script) {
        __try {
            return PsoNet::ApplyTicketForwarding(script, 19703);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool PatchTicketForwarding(SDK::UClass* type) {
        auto* function = type ? type->GetFunction("MP_PlayerState_C", "ExecuteUbergraph_MP_PlayerState") : nullptr;
        if (!function) return false;
        const std::string original = "https://d26fkfopzr4x6n.cloudfront.net/PSO-LoginMP1-6-4";
        std::string routed = "http://127.0.0.1:1338/PSO-LoginMP1-6-4?v=17&";
        routed.append(original.size() - routed.size(), 'x');
        unsigned char* found = nullptr; int state = 0;
        for (size_t offset = 0x60; offset <= 0xA0; offset += 8) {
            unsigned char* candidate = nullptr;
            const int s = ProbeTicketForwarding(function, offset, original.c_str(), routed.c_str(), original.size(), &candidate);
            if (!s) continue;
            if (found && found != candidate) return false;
            found = candidate; state = s;
        }
        if (!found || (state == 1 && !WriteTicketForwarding(found))) {
            return false;
        }
        return true;
    }

    int ProbeCapacity(SDK::UFunction* function, size_t offset, unsigned char** out) {
        __try {
            auto* a = reinterpret_cast<ScriptArrayView*>(reinterpret_cast<unsigned char*>(function) + offset);
            if (!a->data || a->count != 20869 || a->capacity < a->count || a->capacity > 4 * 1024 * 1024) return 0;
            const int state = PsoNet::CapacityStatementState(a->data, a->count);
            if (state) *out = a->data;
            return state;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool WriteCapacity(unsigned char* script) {
        __try { return PsoNet::ApplyCapacitySettings(script, 20869); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool PatchCapacitySettings(SDK::UClass* type) {
        auto* function = type ? type->GetFunction("CustomLobbies_C", "ExecuteUbergraph_CustomLobbies") : nullptr;
        if (!function) return false;
        unsigned char* found = nullptr;
        for (size_t offset = 0x60; offset <= 0xA0; offset += 8) {
            unsigned char* candidate = nullptr;
            if (!ProbeCapacity(function, offset, &candidate)) continue;
            if (found && found != candidate) return false;
            found = candidate;
        }
        if (!found || !WriteCapacity(found)) {
            return false;
        }

        for (int i = 0; i < SDK::UObject::GObjects->Num(); ++i) {
            auto* object = SDK::UObject::GObjects->GetByIndex(i);
            if (!object || !object->IsA(type)) continue;
            auto* widget = static_cast<SDK::UCustomLobbies_C*>(object);
            widget->CreateSessionMaxPlayersMin = 2;
            widget->CreateSessionMaxPlayersMax = 44;
            if (widget->CreateSessionMaxPlayers < 2 || widget->CreateSessionMaxPlayers > 44)
                widget->CreateSessionMaxPlayers = 44;
        }
        return true;
    }
    bool PatchLobbyRoutes() {
        auto* browser = LoadBlueprintClass(L"/Game/GameModes/MainMenu/UI/SubWidgets/CustomLobbies.CustomLobbies_C");
        if (!PatchCapacitySettings(browser)) return false;
        if (!PatchHostKey(browser, "CustomLobbies_C", "ExecuteUbergraph_CustomLobbies", 20869, { 503, 2920, 8014 })) return false;
        if (!PatchRoute(browser, "CustomLobbies_C", "ExecuteUbergraph_CustomLobbies", 20869, 3172, "/PSO-RequestServerList") ||
            !PatchRoute(browser, "CustomLobbies_C", "ExecuteUbergraph_CustomLobbies", 20869, 9289, "/PSO-CreateGameSession") ||
            !PatchRoute(browser, "CustomLobbies_C", "ExecuteUbergraph_CustomLobbies", 20869, 1240, "/PSO-JoinGameSession")) return false;
        auto* item = LoadBlueprintClass(L"/Game/GameModes/MainMenu/UI/SubWidgets/CustomLobbiesServerItem.CustomLobbiesServerItem_C");
        if (!PatchHostKey(item, "CustomLobbiesServerItem_C", "ExecuteUbergraph_CustomLobbiesServerItem", 7477, { 847 })) return false;
        return PatchRoute(item, "CustomLobbiesServerItem_C", "ExecuteUbergraph_CustomLobbiesServerItem",
            7477, 1705, "/PSO-JoinGameSession");
    }
    void EnforceRemoteAdmission(SDK::UWorld* world) {
        struct Check {
            ULONGLONG since = 0;
            bool accepted = false;
            SDK::APlayerController* controller = nullptr;
            SDK::UNetConnection* connection = nullptr;
            std::string name;
        };
        static int previousWorld = -1;
        static std::unordered_map<int, Check> checks;
        if (previousWorld != world->Index) { checks.clear(); previousWorld = world->Index; }
        auto* type = SDK::AMP_PlayerState_C::StaticClass();
        std::vector<SDK::APlayerController*> remove;
        std::vector<int> alive;
        auto* driver = world->NetDriver;
        const auto now = GetTickCount64();
        const int count = driver->ClientConnections.Num();
        if (count < 0 || count > 128) return;
        for (int i = 0; i < count; ++i) {
            auto* connection = driver->ClientConnections[i];
            auto* pc = connection ? connection->PlayerController : nullptr;
            if (!pc || !pc->NetConnection) continue;
            alive.push_back(pc->Index);
            auto& check = checks[pc->Index];
            const auto name = pc->GetName();
            if (check.controller != pc || check.connection != connection || check.name != name) {
                check = Check{}; check.controller = pc; check.connection = connection; check.name = name;
            }
            check.accepted = false;
            if (!check.since) check.since = now;
            bool rejected = false;
            auto* state = pc->PlayerState;
            if (type && state && state->IsA(type)) {
                auto* player = static_cast<SDK::AMP_PlayerState_C*>(state);
                auto* request = player->VaRestRequest;
                if (request) {
                    const auto url = request->GetUrl().ToString();
                    const auto clean = url.substr(0, url.find('?'));
                    if (clean == "http://127.0.0.1:1338/PSO-LoginMP1-6-4") {
                        const auto code = request->GetResponseCode();
                        rejected = code >= 400;
                        if (code == 200 && request->bIsValidJsonResponse) {
                            auto* response = request->GetResponseObject();
                            const SDK::FString key(L"SK");
                            auto* field = response && response->HasField(key) ? response->GetField(key) : nullptr;
                            if (field && field->GetType() == SDK::EVaJson::String &&
                                PsoNet::ValidClaimedSteamId(player->SteamID.ToString()) &&
                                field->AsString().ToString() == player->SteamID.ToString()) check.accepted = true;
                            else rejected = true;
                        }
                    }
                }
            }
            if (!check.accepted && (rejected || now - check.since >= 30000)) remove.push_back(pc);
        }
        for (auto entry = checks.begin(); entry != checks.end();) {
            if (std::find(alive.begin(), alive.end(), entry->first) == alive.end()) entry = checks.erase(entry);
            else ++entry;
        }

        for (auto* pc : remove) {
            if (!pc->NetConnection) continue;
            if (auto* pawn = pc->K2_GetPawn()) pawn->K2_DestroyActor();
            checks.erase(pc->Index);
            pc->K2_DestroyActor();
        }
    }

    void InitializeLocalRoomHost(SDK::UWorld* world, SDK::UPSO_GameInstance_C* instance, unsigned long long hostEpoch) {
        static std::string completedWorld;
        static std::string attemptWorld;
        static ULONGLONG nextAttempt = 0;
        static unsigned attempts = 0;
        if (!world || !instance || !world->NetDriver || world->NetDriver->ServerConnection ||
            !world->AuthorityGameMode || !SDK::UKismetSystemLibrary::IsServer(world)) return;
        const std::string generation = std::to_string(hostEpoch) + ":" + std::to_string(world->Index) + ":" + world->GetName();
        if (completedWorld == generation) return;
        if (attemptWorld != generation) { attemptWorld = generation; attempts = 0; nextAttempt = 0; }
        if (GetTickCount64() < nextAttempt) return;
        auto* base = SDK::UGameplayStatics::GetPlayerController(world, 0);
        auto* controllerType = SDK::ASP_Controller_C::StaticClass();
        auto* playerType = SDK::AMP_PlayerState_C::StaticClass();
        auto* gameStateType = SDK::AMP_GameState_C::StaticClass();
        if (!base || !controllerType || !playerType || !gameStateType || !base->IsA(controllerType) ||
            base->NetConnection || !base->IsLocalPlayerController() || !base->PlayerState ||
            !base->PlayerState->IsA(playerType) || !world->GameState || !world->GameState->IsA(gameStateType)) return;
        auto* controller = static_cast<SDK::ASP_Controller_C*>(base);
        auto* player = static_cast<SDK::AMP_PlayerState_C*>(base->PlayerState);
        auto* state = static_cast<SDK::AMP_GameState_C*>(world->GameState);
        const auto owner = instance->SteamID.ToString();
        if (!PsoNet::ValidClaimedSteamId(owner) || player->SteamID.ToString() != owner ||
            controller->MP_PlayerState != player) return;

        auto* request = player->VaRestRequest;
        if (!request || request->GetStatus() == SDK::EVaRestRequestStatus::Processing ||
            request->GetResponseCode() != 200 || !request->bIsValidJsonResponse) return;
        const auto url = request->GetUrl().ToString();
        if (url.substr(0, url.find('?')) != "http://127.0.0.1:1338/PSO-LoginMP1-6-4") return;
        auto* response = request->GetResponseObject();
        const SDK::FString key(L"SK");
        auto* field = response && response->HasField(key) ? response->GetField(key) : nullptr;
        if (!field || field->GetType() != SDK::EVaJson::String || field->AsString().ToString() != owner) return;
        auto hasOwner = [&]() {
            const int n = state->HostIDs.Num();
            if (n < 0 || n > 128) return false;
            for (int i = 0; i < n; ++i) if (state->HostIDs[i].ToString() == owner) return true;
            return false;
            };
        if (state->HostIDs.Num() < 0 || state->HostIDs.Num() > 128) return;
        if (!hasOwner()) {
            if (attempts >= 3) return;

            const int n = state->SP_Controllers.Num(), players = state->MP_PlayerStates.Num();
            if (n < 1 || n > 128 || players < 1 || players > 128 || state->SP_Controllers[0] != controller) return;
            bool registered = false;
            for (int i = 0; i < players; ++i) if (state->MP_PlayerStates[i] == player) registered = true;
            if (!registered) return;
            auto* function = state->Class->GetFunction("MP_GameState_C", "CheckHostMigration");
            if (!function) {
                nextAttempt = GetTickCount64() + 5000; return;
            }
            state->ProcessEvent(function, nullptr);
            ++attempts;
            nextAttempt = GetTickCount64() + 2000;
            if (!hasOwner()) {
                return;
            }
        }

        if (!player->IsHost) {
            player->FlushNetDormancy();
            player->IsHost = true;
            SDK::UNetPushModelHelpers::MarkPropertyDirtyFromRepIndex(player, 28,
                SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"IsHost")));
            player->ForceNetUpdate();
        }
        if (hasOwner() && player->IsHost) {
            completedWorld = generation;
        }
    }
    struct RankedResult {
        bool rosterVerified = false, ended = false;
        ULONGLONG capturedAt = 0;
        int redGoals = 0, blueGoals = 0;
        int forfeitWinner = 0;
        std::string redTeam, blueTeam, finishers;
    };
    RankedResult rankedResult;
    std::atomic<ULONGLONG> rankedSavedAt{0};

    bool rankedStartIssued = false;
    struct RankedPresence { std::string name; std::time_t leftAt = 0; };
    std::map<std::string,RankedPresence> rankedPresence;

    void WriteRankedResultLog(const std::string& message) {
        const auto directory = PsoRelay::ExeDirectory()/L"pso-dynamic-logs";
        std::error_code error;
        std::filesystem::create_directories(directory,error);
        if (error) return;
        const auto name = L"ranked-result-"+std::to_wstring(vdsConfig.gamePort)+L"-"+
            std::to_wstring(GetCurrentProcessId())+L".txt";
        std::ofstream out(directory/name,std::ios::app);
        if (out) out << std::time(nullptr) << " " << message << '\n';
    }

    void ReturnRankedPlayersToMenu() {
        static bool sent = false;
        const auto savedAt = rankedSavedAt.load();
        if (sent || !savedAt || GetTickCount64() - savedAt < 4000) return;
        const auto* world = SDK::UWorld::GetWorld();
        auto* net = world ? world->NetDriver : nullptr;
        if (!net || net->ServerConnection || !world->AuthorityGameMode) return;
        int returned = 0;
        for (auto* connection : net->ClientConnections) {
            auto* controller = connection ? connection->PlayerController : nullptr;
            if (!controller || controller->NetConnection != connection) continue;
            controller->ClientReturnToMainMenu(SDK::FString(L"Ranked match complete"));
            ++returned;
        }
        sent = true;
        WriteRankedResultLog("return_to_menu_dispatched players="+std::to_string(returned));
    }

    const SDK::ASP_Controller_C* rankedSeatAssignment = nullptr;

    const SDK::AMP_PlayerState_C* RankedPlayer(const SDK::APlayerState* state) {
        return state && state->IsA(SDK::AMP_PlayerState_C::StaticClass())
            ? static_cast<const SDK::AMP_PlayerState_C*>(state) : nullptr;
    }

    bool RankedSameTeam(const SDK::AMP_PlayerState_C* player, const SDK::AMP_PlayerState_C* target) {
        return player && target && player != target && player->PlayerInitialized &&
            target->PlayerInitialized && (player->Team == 1 || player->Team == 2) &&
            player->Team == target->Team && player->Position >= 0 && target->Position >= 0;
    }

    const SDK::AMP_PlayerState_C* RankedSwapTarget(const SDK::FString& sessionId) {
        const auto id = sessionId.ToString();
        const auto* world = SDK::UWorld::GetWorld();
        const auto* net = world ? world->NetDriver : nullptr;
        if (id.empty() || !net || net->ServerConnection) return nullptr;
        const SDK::AMP_PlayerState_C* target = nullptr;
        for (auto* connection : net->ClientConnections) {
            const auto* controller = connection ? connection->PlayerController : nullptr;
            const auto* player = RankedPlayer(controller ? controller->PlayerState : nullptr);
            if (!player || player->PlayerSessionId.ToString() != id) continue;
            if (target) return nullptr;
            target = player;
        }
        return target;
    }

    bool BlockRankedPositionAction(const SDK::UObject* object, const SDK::UFunction* fn, const void* args) {
        if (!fn || GetCurrentThreadId() != windowThread) return false;
        const SDK::ASP_Controller_C* controller = nullptr;
        const SDK::AMP_PlayerState_C* player = nullptr;
        if (object->IsA(SDK::ASP_Controller_C::StaticClass())) {
            controller = static_cast<const SDK::ASP_Controller_C*>(object);
        } else if (object->IsA(SDK::AMP_PlayerState_C::StaticClass())) {
            player = static_cast<const SDK::AMP_PlayerState_C*>(object);
            controller = player->SP_Controller;
            if (!controller && player->Owner && player->Owner->IsA(SDK::ASP_Controller_C::StaticClass()))
                controller = static_cast<const SDK::ASP_Controller_C*>(player->Owner);
        }
        if (!controller) return false;
        if (!controller->NetConnection || controller == rankedSeatAssignment) return false;

        enum class Action { Other, Seat, RequestSwap, VoteYes, Spectator, SpectatorCamera };
        struct Entry { const SDK::UFunction* fn = nullptr; SDK::FName name{}; Action action = Action::Other; };
        static std::array<Entry,256> actions{};
        auto& entry = actions[static_cast<unsigned>(fn->Name.ComparisonIndex) % actions.size()];
        if (entry.fn != fn || entry.name != fn->Name) {
            const auto name = fn->GetName();
            entry = {fn,fn->Name,Action::Other};
            if (name == "MP_CheckSpawn" || name == "MP_CheckSubstituteSpawn" || name == "SpawnSP_Character" ||
                name == "MP_SubstituteSpawn" || name == "Coach" || name == "MP_CPT-InitiateSwap" ||
                name == "InitiateSwap" || name == "MP-RecieveSwapRequest" || name == "ForceSpectate" ||
                name == "Position" ||
                name == "MP_CPT-KickPlayerFromTeam" || name == "CL_Host_ForceSpectate" ||
                name == "CL_Host_BenchAllPlayers" || name == "MP_Host-ForceSpectatePlayer" ||
                name == "MP_Host-ForceAllSpectate") entry.action = Action::Seat;
            else if (name == "MP_RequestSwap") entry.action = Action::RequestSwap;
            else if (name == "VoteYes" || name == "PersonalVoteYes") entry.action = Action::VoteYes;
            else if (name == "Spawn_SpectatorCharacter") entry.action = Action::Spectator;
            else if (name == "CheckSpectatorRespawn" || name == "Spawn_FreeCamera")
                entry.action = Action::SpectatorCamera;
        }
        if (entry.action == Action::Seat) return true;
        if (entry.action == Action::Other) return false;
        if (!player) player = RankedPlayer(controller->PlayerState);
        const bool onTeam = player && (player->Team == 1 || player->Team == 2);
        const bool canSwap = rankedStartIssued && !rankedResult.ended;
        switch (entry.action) {
        case Action::RequestSwap:
            return !canSwap || !args || !RankedSameTeam(player,RankedSwapTarget(
                static_cast<const SDK::Params::SP_Controller_C_MP_RequestSwap*>(args)->PlayerSessionId));
        case Action::VoteYes:
            return player && player->AwaitingSwap &&
                (!canSwap || !RankedSameTeam(player,player->SwapRequester));
        case Action::Spectator:

            if (!onTeam || player->AwaitingRedCardSpawn) return false;
            return !rankedResult.ended || !args ||
                !static_cast<const SDK::Params::SP_Controller_C_Spawn_SpectatorCharacter*>(args)->MatchEndSpawn;
        case Action::SpectatorCamera:
            return onTeam && !player->AwaitingRedCardSpawn;
        default:
            return false;
        }
    }

    void ConfirmRankedRoster() {
        if (rankedResult.rosterVerified) return;
        const auto csv = [](const auto& ids) { return ids[0]+","+ids[1]+","+ids[2]; };
        rankedResult.redTeam = csv(vdsConfig.rankedRed);
        rankedResult.blueTeam = csv(vdsConfig.rankedBlue);
        rankedResult.rosterVerified = true;
        PsoRelay::Diagnostic("RankedResult","ROSTER_VERIFIED");
        WriteRankedResultLog("roster_verified");
    }

    std::vector<std::string> SampleRankedPresence(const SDK::UNetDriver* net) {
        const auto assigned = [](const auto& team, const std::string& id) {
            return std::find(team.begin(),team.end(),id) != team.end();
        };
        std::vector<std::string> finishers;
        for (auto* connection : net->ClientConnections) {
            const auto* pc = connection ? connection->PlayerController : nullptr;
            if (!pc || pc->NetConnection != connection || pc->bActorIsBeingDestroyed) continue;
            const auto* player = RankedPlayer(pc->PlayerState);
            if (!player || !player->PlayerInitialized) continue;
            const auto id = player->SteamID.ToString();
            if (assigned(vdsConfig.rankedRed,id) || assigned(vdsConfig.rankedBlue,id)) {
                finishers.push_back(id);
                auto& presence = rankedPresence[id];
                const auto name = PsoNet::DisplayPlayerName(player->PlayerName.ToString());
                if (!name.empty()) presence.name = name;
            }
        }
        std::sort(finishers.begin(),finishers.end());
        finishers.erase(std::unique(finishers.begin(),finishers.end()),finishers.end());
        for (auto& [id,presence] : rankedPresence)
            if (!presence.leftAt && !std::binary_search(finishers.begin(),finishers.end(),id))
                presence.leftAt = std::time(nullptr);
        return finishers;
    }

    void EncodeRankedDepartures(HostSample& sample) {
        PsoNet::PlayerNames names;
        std::string departures;
        for (const auto& [id,presence] : rankedPresence) {
            if (!presence.leftAt) continue;
            if (!departures.empty()) departures += ',';
            departures += PsoNet::JsonQuote(id) + ':' + PsoNet::JsonQuote(std::to_string(presence.leftAt));
            names.Add(id,presence.name);
        }
        if (departures.empty()) return;
        sample.rankedDepartures = "{" + departures + "}";
        sample.departureNames = names.Json();
    }

    void CaptureRankedResult(int red, int blue, const char* source, int forfeitWinner = 0,
                             const std::vector<std::string>* connected = nullptr) {
        if (rankedResult.ended || !rankedResult.rosterVerified || red < 0 || blue < 0) return;
        const auto* world = SDK::UWorld::GetWorld();
        const auto* net = world ? world->NetDriver : nullptr;
        if (!net || net->ServerConnection || !world->AuthorityGameMode) return;
        const auto finishers = connected ? *connected : SampleRankedPresence(net);
        for (const auto& id : finishers) {
            if (!rankedResult.finishers.empty()) rankedResult.finishers += ',';
            rankedResult.finishers += id;
        }
        rankedResult.redGoals = red;
        rankedResult.blueGoals = blue;
        rankedResult.forfeitWinner = forfeitWinner;
        rankedResult.ended = true;
        rankedResult.capturedAt = GetTickCount64();
        PsoRelay::Diagnostic("RankedResult",source);
        WriteRankedResultLog(std::string("final_score source=")+source+" score="+
            std::to_string(red)+"-"+std::to_string(blue)+" finishers="+std::to_string(finishers.size()));
    }

    struct RankedControllerHook {
        const SDK::UObject* object = nullptr;
        SDK::UFunction* end = nullptr;
        std::string status;
    };
    RankedControllerHook rankedReg, rankedIndoor;

    template<class Controller>
    void ObserveRankedController(Controller* controller, SDK::AMP_GameState_C* game,
        const char* className, RankedControllerHook& hook) {
        std::string status = "controller_missing";
        if (controller && controller->MP_GameState == game) {
            if (hook.object == controller && hook.end) return;
            auto* end = controller->Class->GetFunction(className,"EndMatch");
            if (!end) status = "end_match_function_missing";
            else if (!PsoServerMute::Install(controller)) status = "hook_install_failed";
            else {
                hook.object = controller;
                hook.end = end;
                status = "end_match_hook_ready";
            }
        } else {
            hook.object = nullptr;
            hook.end = nullptr;
        }
        if (status != hook.status) {
            hook.status = status;
            WriteRankedResultLog(std::string(className)+" "+status);
        }
    }

    void OnRankedEndMatch(const SDK::UObject* object, const SDK::UFunction* fn) {
        if (!fn || GetCurrentThreadId() != windowThread || !rankedStartIssued ||
            !rankedResult.rosterVerified || rankedResult.ended) return;
        const bool regulationEnd = object == rankedReg.object && fn == rankedReg.end;
        const bool indoorEnd = object == rankedIndoor.object && fn == rankedIndoor.end;
        const bool summaryEvent = !regulationEnd && !indoorEnd &&
            object->IsA(SDK::ASP_Controller_C::StaticClass()) &&
            fn == object->Class->GetFunction("SP_Controller_C","MP_HUD-OpenMatchSummary");
        if (!regulationEnd && !indoorEnd && !summaryEvent) return;

        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->AuthorityGameMode || !world->GameState ||
            !world->GameState->IsA(SDK::AMP_GameState_C::StaticClass())) return;
        auto* game = static_cast<SDK::AMP_GameState_C*>(world->GameState);
        if (regulationEnd && object == game->MatchController_Reg) {
            const auto* controller = game->MatchController_Reg;
            if (controller->MP_GameState == game)
                CaptureRankedResult(controller->Team1Score,controller->Team2Score,"REGULATION_END_MATCH");
        } else if (indoorEnd && object == game->MatchController_Ind) {
            const auto* controller = game->MatchController_Ind;
            if (controller->MP_GameState == game)
                CaptureRankedResult(controller->Team1Score,controller->Team2Score,"INDOOR_END_MATCH");
        } else if (summaryEvent) {

            const auto* controller = static_cast<const SDK::ASP_Controller_C*>(object);
            if (!controller->NetConnection || !controller->PlayerState ||
                !controller->PlayerState->IsA(SDK::AMP_PlayerState_C::StaticClass())) return;
            const auto id = static_cast<const SDK::AMP_PlayerState_C*>(controller->PlayerState)->SteamID.ToString();
            const auto member = [&](const auto& team) { return std::find(team.begin(),team.end(),id) != team.end(); };
            if (member(vdsConfig.rankedRed) || member(vdsConfig.rankedBlue))
                CaptureRankedResult(game->T1Score,game->T2Score,"MATCH_SUMMARY_RPC");
        }
    }

    template<class EndMatchParams, class Controller>
    void FinishRankedEarly(Controller* controller, SDK::AMP_GameState_C* game,
                           const RankedControllerHook& hook, const std::vector<std::string>& connected) {
        if (!controller || controller->MP_GameState != game || hook.object != controller || !hook.end) return;
        const int red = controller->Team1Score;
        const int blue = controller->Team2Score;
        if (red < 0 || blue < 0 || red > 999 || blue > 999) return;
        const auto hasPlayer = [&](const auto& team) {
            return std::any_of(team.begin(),team.end(),[&](const auto& id) {
                return std::binary_search(connected.begin(),connected.end(),id);
            });
        };
        const bool redPresent = hasPlayer(vdsConfig.rankedRed);
        const bool bluePresent = hasPlayer(vdsConfig.rankedBlue);
        if (!redPresent && !bluePresent) return;
        const int forfeitWinner = redPresent == bluePresent ? 0 : (redPresent ? 1 : 2);
        constexpr int goalLead = 4;
        const int difference = red - blue;
        if (!forfeitWinner && (controller->MatchState == 0 ||
            (difference > -goalLead && difference < goalLead))) return;

        CaptureRankedResult(red,blue,forfeitWinner ? "TEAM_FORFEIT" : "FOUR_GOAL_LEAD",
                            forfeitWinner,&connected);
        if (!rankedResult.ended) return;
        EndMatchParams end{forfeitWinner ? forfeitWinner : (difference > 0 ? 1 : 2)};
        controller->ProcessEvent(hook.end,&end);
    }

    void ObserveRankedResult(SDK::AMP_GameState_C* game, const SDK::UNetDriver* net) {
        if (rankedResult.ended) return;
        const auto roster = [](const auto& characters) {
            std::vector<std::string> ids;
            if (characters.Num() < 0 || characters.Num() > 44) return ids;
            for (auto* character : characters) {
                auto* state = character ? character->PlayerState : nullptr;
                if (!state || !state->IsA(SDK::AMP_PlayerState_C::StaticClass())) continue;
                const auto id = static_cast<SDK::AMP_PlayerState_C*>(state)->SteamID.ToString();
                if (PsoNet::ValidClaimedSteamId(id)) ids.push_back(id);
            }
            std::sort(ids.begin(),ids.end());
            return ids;
        };
        if (!rankedResult.rosterVerified) {
            auto red = vdsConfig.rankedRed, blue = vdsConfig.rankedBlue;
            std::sort(red.begin(),red.end());
            std::sort(blue.begin(),blue.end());
            const auto actualRed = roster(game->Team1Characters), actualBlue = roster(game->Team2Characters);
            if (std::equal(red.begin(),red.end(),actualRed.begin(),actualRed.end()) &&
                std::equal(blue.begin(),blue.end(),actualBlue.begin(),actualBlue.end())) {
                ConfirmRankedRoster();
            }
        }

        auto* indoor = game->MatchController_Ind;
        const bool indoorFinished = indoor && indoor->MP_GameState == game &&
            indoor->MatchState == 3 && game->MatchSequence.ToString() == "End of Match";
        if (!game->MatchEnded && !indoorFinished) {
            if (rankedStartIssued && rankedResult.rosterVerified) {
                const auto connected = SampleRankedPresence(net);
                if (indoor && indoor->MP_GameState == game)
                    FinishRankedEarly<SDK::Params::MatchController_Indoor_C_EndMatch>(indoor,game,rankedIndoor,connected);
                else
                    FinishRankedEarly<SDK::Params::MatchController_Regulation_C_EndMatch>(
                        game->MatchController_Reg,game,rankedReg,connected);
            }
            return;
        }
        if (!rankedResult.rosterVerified) {
            PsoRelay::Diagnostic("RankedResult","FINISHED_WITHOUT_VERIFIED_ROSTER");
            return;
        }
        if (indoorFinished)
            CaptureRankedResult(indoor->Team1Score,indoor->Team2Score,"INDOOR_END_OF_MATCH_SEQUENCE");
        else
            CaptureRankedResult(game->T1Score,game->T2Score,"MATCH_ENDED_STATE");
    }

    void SampleHostState() {
        static ULONGLONG previousSampleTime = 0;
        const auto sampledNow = GetTickCount64();
        if (previousSampleTime) PsoRelay::Diagnostic("GameThreadSampleGap_ms", std::to_string(sampledNow - previousSampleTime));
        previousSampleTime = sampledNow;
        static int lastWorldIndex = -1;
        static bool lastActive = false;
        static unsigned long long worldEpoch = 0;
        HostSample sample;
        sample.time = GetTickCount64();
        auto* world = SDK::UWorld::GetWorld();
        PsoRelay::Diagnostic("HostWorld", "NO_WORLD");
        if (world && world->OwningGameInstance) {
            const auto level = SDK::UGameplayStatics::GetCurrentLevelName(world, true).ToString();
            PsoRelay::Diagnostic("HostMap", level);
            auto* base = world->OwningGameInstance;
            auto* giClass = SDK::UPSO_GameInstance_C::StaticClass();
            sample.active = giClass && base->IsA(giClass) && PsoNet::IsMatchMap(level) &&
                world->NetDriver && !world->NetDriver->ServerConnection &&
                world->AuthorityGameMode && world->AuthorityGameMode->GameSession &&
                SDK::UKismetSystemLibrary::IsServer(world) && !SDK::UKismetSystemLibrary::IsStandAlone(world);
            if (sample.active && vdsConfig.ranked) {
                sample.active = PsoServerMute::Install(SDK::ASP_Controller_C::GetDefaultObj()) &&
                    PsoServerMute::Install(SDK::AMP_PlayerState_C::GetDefaultObj());
                PsoRelay::Diagnostic("RankedPositionGuard",sample.active ? "READY" : "WAITING_FOR_CONTROLLER");
            }
            PsoRelay::Diagnostic("HostWorld", sample.active ? "LISTEN_HOST" : (world->NetDriver && world->NetDriver->ServerConnection ? "CLIENT" : "NOT_LISTEN_HOST"));
            if (sample.active) {
                if (!lastActive || lastWorldIndex != world->Index) {
                    ++worldEpoch;
                }
                const int desired = configuredMaximum.load();
                if (desired >= 2 && desired <= 100 && world->AuthorityGameMode && world->AuthorityGameMode->GameSession) {
                    world->AuthorityGameMode->GameSession->MaxPlayers = desired;
                    static_cast<SDK::UPSO_GameInstance_C*>(base)->MaxPlayers = desired;
                    static int appliedWorld = -1, appliedMaximum = 0;
                    if (appliedWorld != world->Index || appliedMaximum != desired) {
                        appliedWorld = world->Index; appliedMaximum = desired;
                    }
                }
                EnforceRemoteAdmission(world);
                auto* gsClass = SDK::AMP_GameState_C::StaticClass();
                if (gsClass && world->GameState && world->GameState->IsA(gsClass)) {
                    auto* gs = static_cast<SDK::AMP_GameState_C*>(world->GameState);
                    if (vdsConfig.ranked) {
                        PsoServerMute::rankedEndEvent = &OnRankedEndMatch;
                        ObserveRankedController(gs->MatchController_Reg,gs,"MatchController_Regulation_C",rankedReg);
                        ObserveRankedController(gs->MatchController_Ind,gs,"MatchController_Indoor_C",rankedIndoor);
                        ObserveRankedResult(gs,world->NetDriver);
                        EncodeRankedDepartures(sample);
                        sample.matchEnded = rankedResult.ended;
                        sample.redGoals = rankedResult.redGoals;
                        sample.blueGoals = rankedResult.blueGoals;
                        sample.redTeam = rankedResult.redTeam;
                        sample.blueTeam = rankedResult.blueTeam;
                        sample.finishers = rankedResult.finishers;
                        sample.forfeitWinner = rankedResult.forfeitWinner;
                    }
                    PsoRelay::Diagnostic("GameTeamSize", std::to_string(gs->TeamSize));
                    PsoRelay::Diagnostic("GameMaxTeamSize", std::to_string(gs->MaxTeamSize));
                    std::string hostList;
                    const int hostCount = gs->HostIDs.Num();
                    for (int i = 0; i < hostCount && i < 8; ++i) {
                        if (i) hostList += ",";
                        hostList += gs->HostIDs[i].ToString();
                    }
                    PsoRelay::Diagnostic("GameHostIDs", hostList.empty() ? "EMPTY" : hostList);
                }
                sample.owner = static_cast<SDK::UPSO_GameInstance_C*>(base)->SteamID.ToString();
                if (!PsoNet::ValidClaimedSteamId(sample.owner)) sample.active = false;
                else InitializeLocalRoomHost(world, static_cast<SDK::UPSO_GameInstance_C*>(base), worldEpoch);
            }
            if (sample.active) {
                sample.world = std::to_string(worldEpoch); sample.map = level;
                sample.players = 1 + world->NetDriver->ClientConnections.Num();
                sample.roster = sample.owner;
                PsoNet::PlayerNames displayNames;
                auto* playerType = SDK::AMP_PlayerState_C::StaticClass();
                auto* localPC = SDK::UGameplayStatics::GetPlayerController(world, 0);
                auto* localState = localPC ? localPC->PlayerState : nullptr;
                if (playerType && localState && localState->IsA(playerType)) {
                    auto* local = static_cast<SDK::AMP_PlayerState_C*>(localState);
                    displayNames.Add(local->SteamID.ToString(), local->PlayerName.ToString());
                }
                const int count = world->NetDriver->ClientConnections.Num();
                if (count >= 0 && count <= 128) for (int i = 0; i < count; ++i) {
                    auto* connection = world->NetDriver->ClientConnections[i];
                    auto* pc = connection ? connection->PlayerController : nullptr;
                    auto* ps = pc ? pc->PlayerState : nullptr;
                    auto* type = SDK::AMP_PlayerState_C::StaticClass();
                    if (!type || !ps || !ps->IsA(type)) continue;
                    auto* player = static_cast<SDK::AMP_PlayerState_C*>(ps);
                    const auto id = player->SteamID.ToString();
                    displayNames.Add(id, player->PlayerName.ToString());
                    if (PsoNet::ValidClaimedSteamId(id) && sample.roster.size() + id.size() + 1 <= 2400)
                        sample.roster += "," + id;
                }
                sample.playerNames = displayNames.Json();
                if (world->AuthorityGameMode && world->AuthorityGameMode->GameSession) {
                    const int maximum = world->AuthorityGameMode->GameSession->MaxPlayers;
                    if (maximum > 0 && maximum <= 128) sample.maximum = maximum;
                }
            }
            lastWorldIndex = world->Index;
        }
        else lastWorldIndex = -1;
        lastActive = sample.active;
        std::lock_guard<std::mutex> lock(sampleMutex);
        if (!sample.active && vdsConfig.ranked && rankedResult.ended && hostSample.active &&
            sampledNow - rankedResult.capturedAt < 20000) {
            sample = hostSample;
            sample.time = sampledNow;
            sample.matchEnded = true;
            sample.redGoals = rankedResult.redGoals;
            sample.blueGoals = rankedResult.blueGoals;
            sample.redTeam = rankedResult.redTeam;
            sample.blueTeam = rankedResult.blueTeam;
            sample.finishers = rankedResult.finishers;
            sample.forfeitWinner = rankedResult.forfeitWinner;
            EncodeRankedDepartures(sample);
        }
        hostSample = std::move(sample);
    }
    void ServiceHost(PsoNet::AdapterSelection& selection) {
        if (vdsConfig.enabled) vdsPublished.store(false);
        PsoRelay::Diagnostic("RoomPublication", "REGISTERING");
        selection.Update(PsoNet::FindRadminCandidates());
        if (selection.Address().empty()) { registrationReady.store(false); return; }
        const auto udp = PsoNet::ReadUdpPorts();
        if (!udp.ready) {
            registrationReady.store(false);
            return;
        }
        const auto reply = PsoNet::PostJson(L"/api/host/register",
            "{\"key\":" + PsoNet::JsonQuote(hostKey) + ",\"address\":" +
            PsoNet::JsonQuote(selection.Address()) + ",\"port\":\"auto\",\"busyports\":" + PsoNet::JsonQuote(PsoNet::PortList(udp.busy)) + "}");
        std::unordered_map<std::string, std::string> fields;
        PsoNet::LoginJsonReader reader(reply.body);
        const bool parsed = reader.Read(fields);
        const bool relayConfigured = reply.status == 200 && parsed && fields["relayProtocol"] == "direct-v1";
        directTransportReady.store(relayConfigured);
        PsoRelay::Diagnostic("Transport", "DIRECT_UDP");
        PsoRelay::Diagnostic("RelayWorker", "DISABLED");
        PsoRelay::Diagnostic("DirectGameAddress", fields["directAddress"]);
        if (!relayConfigured) PsoRelay::Diagnostic("DirectBackend", "EXPECTED_direct-v1");
        else PsoRelay::Diagnostic("DirectBackend", "READY");
        PsoRelay::Diagnostic("HTTPHostRegistration", std::to_string(reply.status));
        const int assignedPort = PsoNet::AssignedPort(fields["port"]);
        PsoRelay::Diagnostic("AssignedGamePort", std::to_string(assignedPort));
        PsoRelay::Diagnostic("OwnedGamePorts", PsoNet::PortList(udp.own));
        const int desiredMaximum = PsoNet::RoomMaximum(fields["maximum"]);
        const bool valid = relayConfigured && directTransportReady.load() && reply.status == 200 && parsed && fields.count("roomid") &&
            fields.count("roomkey") && fields["status"] == "ready" && fields["protocol"] == "admin-control-v6" &&
            ((fields["roomid"].empty() && fields["roomkey"].empty() && assignedPort == 0 && desiredMaximum == 0) ||
                (fields["roomid"].rfind("radmin-", 0) == 0 && PsoNet::ValidKey(fields["roomid"].substr(7)) &&
                    PsoNet::ValidKey(fields["roomkey"]) && assignedPort >= PsoNet::FirstGamePort && desiredMaximum >= 2));
        registrationReady.store(valid);
        configuredMaximum.store(valid ? desiredMaximum : 0);
        if (!valid) { PsoRelay::Diagnostic("RoomPublication", "WAITING_DIRECT_REGISTRATION"); return; }
        if (vdsConfig.enabled) {
            VdsState state;
            { std::lock_guard<std::mutex> lock(vdsMutex); state = vdsState; }
            if (!state.failure.empty()) {

                if (!fields["roomid"].empty() && PsoNet::ValidClaimedSteamId(state.owner)) {
                    const auto closed = PsoNet::PostJson(L"/api/host/heartbeat",
                        "{\"key\":" + PsoNet::JsonQuote(hostKey) + ",\"roomid\":" + PsoNet::JsonQuote(fields["roomid"]) +
                        ",\"roomkey\":" + PsoNet::JsonQuote(fields["roomkey"]) + ",\"steamid\":" +
                        PsoNet::JsonQuote(state.owner) + ",\"active\":\"0\"}");
                    PsoRelay::Diagnostic("VdsAbortHTTP", std::to_string(closed.status));
                }
                PsoRelay::Diagnostic("RoomPublication", "VDS_STARTUP_ABORTED"); return;
            }
        }
        static int reportedMaximum = -1;
        if (desiredMaximum != reportedMaximum) {
            reportedMaximum = desiredMaximum;
        }
        static int reportedPort = -1;
        if (reportedPort != assignedPort) {
            reportedPort = assignedPort;
        }
        HostSample sample;
        { std::lock_guard<std::mutex> lock(sampleMutex); sample = hostSample; }
        if (!sample.time || GetTickCount64() - sample.time > 10000) { PsoRelay::Diagnostic("RoomPublication", "STALE_WORLD_SAMPLE"); return; }

        if (sample.active && sample.maximum != desiredMaximum) { PsoRelay::Diagnostic("RoomPublication", "WAITING_CAPACITY_APPLY"); return; }

        static std::string boundId, boundKey, boundOwner;
        static ULONGLONG rankedInactiveSince = 0;
        if (vdsConfig.ranked) {
            if (sample.active) rankedInactiveSince = 0;
            else if (!boundId.empty()) {
                const auto now = GetTickCount64();
                if (!rankedInactiveSince) rankedInactiveSince = now;
                if (now - rankedInactiveSince < 20000) {
                    PsoRelay::Diagnostic("RoomPublication","RANKED_WORLD_TRANSITION_GRACE");
                    return;
                }
            }
        }
        static bool missingRoomReported = false;
        if (sample.active && fields["roomid"].empty() && !boundId.empty()) {
            missingRoomReported = true;
        }
        else missingRoomReported = false;
        std::string body;
        bool publishing = false;
        PsoRelay::Diagnostic("RoomPublication", fields["roomid"].empty() ? "NO_HOST_ROOM" : "WAITING_LISTEN_WORLD");
        if (sample.active && !fields["roomid"].empty()) {
            if (!PsoNet::OwnsRoomPort(udp, assignedPort)) {
                PsoRelay::Diagnostic("RoomPublication", "ASSIGNED_PORT_NOT_OWNED");
                return;
            }
            body = "{\"key\":" + PsoNet::JsonQuote(hostKey) + ",\"roomid\":" + PsoNet::JsonQuote(fields["roomid"]) +
                ",\"roomkey\":" + PsoNet::JsonQuote(fields["roomkey"]) + ",\"steamid\":" + PsoNet::JsonQuote(sample.owner) +
                ",\"active\":\"1\",\"port\":" + PsoNet::JsonQuote(fields["port"]) + ",\"map\":" + PsoNet::JsonQuote(sample.map) + ",\"world\":" + PsoNet::JsonQuote(sample.world) +
                ",\"players\":" + PsoNet::JsonQuote(std::to_string(sample.players)) +
                ",\"maximum\":" + PsoNet::JsonQuote(std::to_string(sample.maximum)) +
                ",\"roster\":" + PsoNet::JsonQuote(sample.roster) +
                ",\"playernames\":" + PsoNet::JsonQuote(sample.playerNames);
            if (!sample.rankedDepartures.empty())
                body += ",\"rankeddepartures\":" + PsoNet::JsonQuote(sample.rankedDepartures) +
                    ",\"departurenames\":" + PsoNet::JsonQuote(sample.departureNames);
            if (sample.matchEnded && sample.redGoals >= 0 && sample.blueGoals >= 0) {
                body += ",\"matchended\":\"1\",\"redgoals\":" +
                    PsoNet::JsonQuote(std::to_string(sample.redGoals)) +
                    ",\"bluegoals\":" + PsoNet::JsonQuote(std::to_string(sample.blueGoals)) +
                    ",\"redteam\":" + PsoNet::JsonQuote(sample.redTeam) +
                    ",\"blueteam\":" + PsoNet::JsonQuote(sample.blueTeam) +
                    ",\"finishers\":" + PsoNet::JsonQuote(sample.finishers);
                if (sample.forfeitWinner)
                    body += ",\"forfeitwinner\":" + PsoNet::JsonQuote(std::to_string(sample.forfeitWinner));
            }
            {
                std::lock_guard<std::mutex> lock(adminMutex);
                body += ",\"admin_ack\":" + PsoNet::JsonQuote(adminAckRoom == fields["roomid"] ? adminAck : "") +
                    ",\"admin_result\":" + PsoNet::JsonQuote(adminAckRoom == fields["roomid"] ? adminResult : "");
            }
            body += "}";
            publishing = true;
        }
        else if (!sample.active && !boundId.empty()) {
            body = "{\"key\":" + PsoNet::JsonQuote(hostKey) + ",\"roomid\":" + PsoNet::JsonQuote(boundId) +
                ",\"roomkey\":" + PsoNet::JsonQuote(boundKey) + ",\"steamid\":" + PsoNet::JsonQuote(boundOwner) +
                ",\"active\":\"0\"}";
        }
        else return;
        const auto heartbeat = PsoNet::PostJson(L"/api/host/heartbeat", body);
        std::unordered_map<std::string, std::string> result;
        PsoNet::LoginJsonReader heartbeatReader(heartbeat.body);
        PsoRelay::Diagnostic("HTTPHeartbeat", std::to_string(heartbeat.status));
        const bool heartbeatParsed = heartbeatReader.Read(result);
        PsoRelay::Diagnostic("HeartbeatError", result["error"]);
        if (sample.matchEnded) {
            if (vdsConfig.ranked && heartbeat.status == 200 && heartbeatParsed && result["rankedresult"] == "saved") {
                ULONGLONG pending = 0;
                rankedSavedAt.compare_exchange_strong(pending, GetTickCount64());
            }
            PsoRelay::Diagnostic("RankedResultBackend",result["rankedresult"]);
            static std::string previousRankedReply;
            if (previousRankedReply != result["rankedresult"]) {
                previousRankedReply = result["rankedresult"];
                WriteRankedResultLog("backend_result="+previousRankedReply+" http="+std::to_string(heartbeat.status));
            }
        }
        const bool success = heartbeat.status == 200 && heartbeatParsed &&
            result["status"] == (publishing ? "online" : "removed");
        if (vdsConfig.enabled) {
            vdsPublished.store(success && publishing);
            if (success && publishing) vdsEverPublished.store(true);
        }
        PsoRelay::Diagnostic("RoomPublication", success ? (publishing ? "ONLINE" : "REMOVED") : "HEARTBEAT_REJECTED");
        if (success && publishing) {
            boundId = fields["roomid"]; boundKey = fields["roomkey"]; boundOwner = sample.owner;
            std::unordered_map<std::string, std::string> command;
            if (!result["admin"].empty() && PsoNet::LoginJsonReader(result["admin"]).Read(command) &&
                PsoNet::ValidKey(command["id"]) && command["room"] == boundId &&
                PsoNet::ValidAdminAction(command["action"], command["target"])) {
                std::lock_guard<std::mutex> lock(adminMutex);
                if (adminPending.id.empty() && !(adminAckRoom == boundId && adminAck == command["id"])) {
                    adminPending = { command["id"], command["action"], command["target"], boundId, sample.world, GetTickCount64() + 10000 };
                }
            }
        }
        else if (!publishing && (success || heartbeat.status == 404)) {
            boundId.clear(); boundKey.clear(); boundOwner.clear();
        }
    }
    std::string DispatchAdmin(const AdminJob& job) {
        if (GetTickCount64() >= job.deadline) return "expired";
        if (vdsConfig.ranked && (job.action == "spectate" || job.action == "bench_all"))
            return "ranked_positions_locked";
        HostSample sample;
        { std::lock_guard<std::mutex> lock(sampleMutex); sample = hostSample; }
        if (!sample.active || sample.world != job.world || GetTickCount64() - sample.time > 3000) return "world_changed";
        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->NetDriver || world->NetDriver->ServerConnection ||
            !SDK::UKismetSystemLibrary::IsServer(world)) return "not_host";
        auto* basePC = SDK::UGameplayStatics::GetPlayerController(world, 0);
        auto* controllerType = SDK::ASP_Controller_C::StaticClass();
        if (!basePC || !controllerType || !basePC->IsA(controllerType) || basePC->NetConnection) return "local_host_not_found";
        auto* caller = static_cast<SDK::ASP_Controller_C*>(basePC);
        auto* playerType = SDK::AMP_PlayerState_C::StaticClass();
        if (!caller->PlayerState || !playerType || !caller->PlayerState->IsA(playerType)) return "host_player_not_ready";
        auto* hostPlayer = static_cast<SDK::AMP_PlayerState_C*>(caller->PlayerState);
        if (hostPlayer->SteamID.ToString() != sample.owner) return "host_identity_mismatch";
        auto* gsType = SDK::AMP_GameState_C::StaticClass();
        if (!world->GameState || !gsType || !world->GameState->IsA(gsType)) return "game_state_not_ready";
        auto* state = static_cast<SDK::AMP_GameState_C*>(world->GameState);
        bool authorized = false;
        const int hostCount = state->HostIDs.Num();
        if (hostCount < 0 || hostCount > 128) return "invalid_host_list";
        for (int i = 0; i < hostCount; ++i) if (state->HostIDs[i].ToString() == sample.owner) authorized = true;
        if (!authorized) return "owner_has_no_native_host_role";
        SDK::AMP_PlayerState_C* target = nullptr;
        if (!job.target.empty()) {
            if (job.target == sample.owner) return "cannot_target_local_host";
            const int n = world->NetDriver->ClientConnections.Num();
            if (n < 0 || n > 128) return "invalid_connections";
            for (int i = 0; i < n; ++i) {
                auto* connection = world->NetDriver->ClientConnections[i];
                auto* pc = connection ? connection->PlayerController : nullptr;
                if (!pc || !pc->NetConnection || !pc->PlayerState || !pc->PlayerState->IsA(playerType)) continue;
                auto* candidate = static_cast<SDK::AMP_PlayerState_C*>(pc->PlayerState);
                if (candidate->SteamID.ToString() != job.target) continue;
                if (target) return "ambiguous_target";
                target = candidate;
            }
            if (!target) return "target_not_found";
        }
        const char* functionName = nullptr;
        if (job.action == "start") functionName = "MP_Host-ForceStartMatch";
        else if (job.action == "reset") functionName = "MP_Host-ForceResetMatch";
        else if (job.action == "bench_all") functionName = "BenchAllPlayers";
        else if (job.action == "kick") functionName = "MP_Host-KickPlayer";
        else if (job.action == "ban") functionName = "MP_Host-BanPlayer";
        else if (job.action == "spectate") functionName = "MP_Host-ForceSpectate";
        else if (job.action.rfind("autostart_", 0) == 0) functionName = "MP_Host-SetAutoStart";
        else if (job.action.rfind("singlekeeper_", 0) == 0) functionName = "MP_Host-SetSingleKeeper";
        else if (job.action.rfind("firstperson_", 0) == 0) functionName = "MP_Host-Set1stPersonOnly";
        else if (job.action.rfind("captains_", 0) == 0) functionName = "MP_Host-SetCaptainRolesEnabled";
        else if (job.action.rfind("coaches_", 0) == 0) functionName = "MP_Host-SetCoachRolesEnabled";
        if (!functionName || !PsoNet::ValidAdminAction(job.action, job.target)) return "invalid_action";
        auto* function = state->Class->GetFunction("MP_GameState_C", functionName);
        if (!function) return "native_function_not_found";

        struct One { SDK::ASP_Controller_C* caller; };
        struct Two { SDK::ASP_Controller_C* caller; SDK::AMP_PlayerState_C* target; };
        struct Flag { SDK::ASP_Controller_C* caller; bool value; unsigned char padding[7]; };
        static_assert(sizeof(One) == 8 && sizeof(Two) == 16 && sizeof(Flag) == 16);
        if (target) { Two params{ caller,target }; state->ProcessEvent(function, &params); }
        else if (job.action == "start" || job.action == "reset" || job.action == "bench_all") {
            One params{ caller }; state->ProcessEvent(function, &params);
        }
        else {
            const bool value = job.action.size() >= 3 && job.action.compare(job.action.size() - 3, 3, "_on") == 0;
            Flag params{ caller,value,{} }; state->ProcessEvent(function, &params);
        }
        return "dispatched";
    }
    void ExecutePendingAdmin() {
        AdminJob job;
        { std::lock_guard<std::mutex> lock(adminMutex); job = adminPending; }
        if (job.id.empty()) return;
        const auto outcome = DispatchAdmin(job);
        {
            std::lock_guard<std::mutex> lock(adminMutex);
            adminAck = job.id; adminAckRoom = job.room; adminResult = outcome; adminPending = {};
        }
        PsoRelay::Diagnostic("AdminAction", job.action);
        PsoRelay::Diagnostic("AdminResult", outcome);
    }
    void ApplyDribblePlayRate() {
        auto* world = SDK::UWorld::GetWorld();
        if (!world) return;
        auto* controller = SDK::UGameplayStatics::GetPlayerController(world, 0);
        auto* type = SDK::ASP_Controller_C::StaticClass();
        if (!controller || !type || !controller->IsA(type)) return;
        auto* timeline = static_cast<SDK::ASP_Controller_C*>(controller)->DribblePowerTimeline;
        if (timeline && timeline->GetPlayRate() != 0.85f)
            timeline->SetPlayRate(0.85f);
    }
    struct AutoLoginState {
        PsoMenuLoginScope::State menuScope;
        bool loginRoutesReady = false;
        bool lobbyRoutesReady = false;
        ULONGLONG nextRouteAttempt = 0;
        ULONGLONG nextRetry = 0;
        ULONGLONG headlessLoginAt = 0;
        int headlessLoginStage = 0;
    };
    AutoLoginState autoLogin;
    void RunTask(Task task);

    void TriggerHeadlessLogin(SDK::UPSO_GameInstance_C* instance) {
        if (!vdsConfig.enabled || !instance) return;
        const auto now = GetTickCount64();
        if (!autoLogin.headlessLoginAt) autoLogin.headlessLoginAt = now;

        auto* intro = FindIntroWidget(instance);
        if (!intro) { PsoRelay::Diagnostic("AutoLoginTrigger", "WAITING_VERIFIED_LIVE_INTRO"); return; }
        if (now - autoLogin.headlessLoginAt < 2000) return;
        static ULONGLONG previousAttempt = 0;
        const auto action = PsoIntro::Decide(autoLogin.headlessLoginStage, previousAttempt, now);
        if (action == PsoIntro::Action::Wait) return;
        if (action == PsoIntro::Action::Exhausted) {
            PsoRelay::Diagnostic("AutoLoginTrigger", "LOGIN_REQUEST_NOT_CREATED_AFTER_TWO_ATTEMPTS"); return;
        }

        if (InvokeGameLogin(instance, intro)) {
            ++autoLogin.headlessLoginStage; previousAttempt = now;
            PsoRelay::Diagnostic("AutoLoginTrigger", "LIVE_INTRO_LOGIN_DISPATCHED");
        } else PsoRelay::Diagnostic("AutoLoginTrigger", "LOGIN_FUNCTION_UNAVAILABLE");
    }
    void AutoPrepareAndRetry() {
        PsoRelay::Diagnostic("LoginRetryPolicy","V3_TERMINAL_NO_RESPONSE_ONCE_PER_REQUEST_PER_MENU");

        auto* world = SDK::UWorld::GetWorld();
        auto* gameInstance=world?world->OwningGameInstance:nullptr;
        const bool inMenu=gameInstance&&SDK::UGameplayStatics::GetCurrentLevelName(world,true).ToString()=="MainMenu";
        const PsoMenuLoginScope::Identity identity{
            reinterpret_cast<std::uintptr_t>(world),reinterpret_cast<std::uintptr_t>(gameInstance),
            world?world->Index:-1,gameInstance?gameInstance->Index:-1};
        if(autoLogin.menuScope.Observe(inMenu,identity)) {

            autoLogin.loginRoutesReady=false;autoLogin.lobbyRoutesReady=false;
            autoLogin.nextRouteAttempt=0;autoLogin.nextRetry=0;
            lastRetry=nullptr;lastIndex=-1;
            PsoRelay::Diagnostic("MenuLoginGeneration",std::to_string(autoLogin.menuScope.Generation()));
            PsoRelay::Diagnostic("MenuRouteLifecycle","V3_RECHECK_ON_MENU_ENTRY");
        }
        if(!inMenu)return;
        const auto now = GetTickCount64();
        if ((!autoLogin.loginRoutesReady || !autoLogin.lobbyRoutesReady) && now >= autoLogin.nextRouteAttempt) {
            autoLogin.nextRouteAttempt = now + 2000;
            if (!autoLogin.loginRoutesReady) autoLogin.loginRoutesReady = PatchLoginRoutes();
            if (!autoLogin.lobbyRoutesReady) autoLogin.lobbyRoutesReady = PatchLobbyRoutes();
        }
        if (!autoLogin.loginRoutesReady || !autoLogin.lobbyRoutesReady) {
            PsoRelay::Diagnostic("AutoLogin", "WAITING_ROUTES"); return;
        }
        if (!registrationReady.load() || !directTransportReady.load()) {
            PsoRelay::Diagnostic("AutoLogin", "WAITING_DIRECT_BACKEND"); return;
        }
        SDK::UPSO_GameInstance_C* instance = nullptr;
        auto* request = CurrentLogin(&instance);
        if (!request) {
            PsoRelay::Diagnostic("AutoLogin", "WAITING_GAME_LOGIN_REQUEST");
            TriggerHeadlessLogin(instance);
            return;
        }
        if (request->GetResponseCode() == 200) {
            PsoRelay::Diagnostic("AutoLogin", "HTTP_RESPONSE_RECEIVED"); return;
        }
        if (!PsoLoginRetry::CompletedNoResponse(request->GetStatus(),request->GetResponseCode())) {
            PsoRelay::Diagnostic("AutoLogin", "WAITING_REQUEST_OR_GAME_RESULT"); return;
        }
        if (request->GetVerb() != SDK::EVaRestRequestVerb::POST || !request->GetRequestObject()) {
            PsoRelay::Diagnostic("AutoLogin", "UNEXPECTED_REQUEST"); return;
        }
        if (lastRetry == request && lastIndex == request->Index) {
            PsoRelay::Diagnostic("AutoLogin", "REQUEST_ALREADY_RETRIED"); return;
        }
        if (now < autoLogin.nextRetry) return;
        autoLogin.nextRetry = now + 3000;

        PsoRelay::Diagnostic("AutoLogin", "SUBMITTING_EXISTING_FAILED_REQUEST");
        RunTask(Task::Retry);
    }

    void ServiceVdsHost() {
        if (!vdsConfig.enabled) return;
        VdsState state;
        { std::lock_guard<std::mutex> lock(vdsMutex); state = vdsState; }
        if (!state.failure.empty() || state.travelled || state.responseReady) return;
        if (!registrationReady.load() || !directTransportReady.load() || state.owner.empty() ||
            !state.sampled || GetTickCount64() - state.sampled > 10000) return;
        static unsigned attempts = 0;
        static ULONGLONG firstAttempt = 0;
        const auto now = GetTickCount64();
        if (attempts >= 3 || (firstAttempt && now - firstAttempt > 30000)) {
            VdsFail("BOOTSTRAP_TIMEOUT_RESTART_PROCESS"); return;
        }
        if (!firstAttempt) firstAttempt = now;
        ++attempts;
        PsoRelay::Diagnostic("VdsHost", "RESERVING_ROOM");
        const auto reply = PsoNet::PostJson(L"/api/host/bootstrap", PsoVds::Request(vdsConfig, hostKey, state.owner));
        PsoRelay::Diagnostic("VdsBootstrapHTTP", std::to_string(reply.status));
        PsoRelay::Diagnostic("VdsBootstrapWinHTTP", std::to_string(reply.error));
        if (!reply.status) return;
        PsoVds::Bootstrap bootstrap;
        if (reply.status != 200 || !PsoVds::Decode(reply.body, vdsConfig, bootstrap)) {
            std::unordered_map<std::string, std::string> fields;
            PsoNet::LoginJsonReader(reply.body).Read(fields);
            PsoRelay::Diagnostic("VdsBootstrapError", fields["error"]);
            VdsFail(reply.status == 404 ? "UPDATE_BACKEND_VDS_ENDPOINT_MISSING" : "BOOTSTRAP_REJECTED");
            return;
        }
        PsoRelay::Diagnostic("VdsMap", bootstrap.map);
        PsoRelay::Diagnostic("VdsLevel", vdsConfig.level);

        std::lock_guard<std::mutex> lock(vdsMutex);
        if (!vdsState.failure.empty() || vdsState.owner != state.owner) return;
        vdsState.bootstrap = std::move(bootstrap);
        vdsState.expires = firstAttempt + 75000;
        vdsState.responseReady = true;
    }
    bool ReadJsonString(SDK::UVaRestJsonObject* object, const wchar_t* name, std::string& out) {
        const SDK::FString key(name);
        auto* field = object && object->HasField(key) ? object->GetField(key) : nullptr;
        if (!field || field->GetType() != SDK::EVaJson::String) return false;
        out = field->AsString().ToString(); return true;
    }
    void SetInstanceString(SDK::UObject* instance, const wchar_t* name, const std::string& utf8) {
        const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),nullptr,0);
        if(length<=0&&!utf8.empty())return;
        std::wstring wide(static_cast<size_t>(length),L'\0');
        if(length&&MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),wide.data(),length)!=length)return;

        SDK::UKismetSystemLibrary::SetStringPropertyByName(instance,
            SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(name)), SDK::FString(wide.c_str()));
    }
    bool IsThreeSideFormation(const SDK::FTeamFormation& formation) {
        const auto& name = formation.FormationName_18_41A59DEA4FA2BBAAA351839680F53A3F;
        return name.TextData && name.ToString() == "1-2";
    }

    bool InitializeThreeSideFormation(SDK::AMP_GameState_C* game) {
        if (IsThreeSideFormation(game->T1Formation) && IsThreeSideFormation(game->T2Formation))
            return true;
        auto& formations = game->Threev3_Formations;
        int selection = -1;
        for (int i = 0; i < formations.NumAllocated() && i < 32; ++i) {
            if (formations.IsValidIndex(i) && IsThreeSideFormation(formations[i].Value())) {
                selection = formations[i].Key();
                break;
            }
        }
        if (selection < 0) return false;
        auto* calculate = game->Class->GetFunction("MP_GameState_C","CalculateFormationChange");
        if (!calculate) return false;
        bool changed = false;
        for (auto* team : {&game->T1Formation,&game->T2Formation}) {
            if (IsThreeSideFormation(*team)) continue;

            SDK::Params::MP_GameState_C_CalculateFormationChange args{};
            args.Selection = selection;
            std::swap(args.Formation,*team);
            game->ProcessEvent(calculate,&args);
            std::swap(args.Formation,*team);
            changed = true;
        }
        if (changed) {
            SDK::UNetPushModelHelpers::MarkPropertyDirty(game,
                SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"T1Formation")));
            SDK::UNetPushModelHelpers::MarkPropertyDirty(game,
                SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"T2Formation")));
            game->ForceNetUpdate();
        }
        return IsThreeSideFormation(game->T1Formation) && IsThreeSideFormation(game->T2Formation);
    }

    void PrepareRankedMatch(SDK::UNetDriver* net, SDK::AMP_GameState_C* game, SDK::ASP_Controller_C* host, ULONGLONG now) {
        static ULONGLONG next = 0;
        static bool startSent = false;
        static ULONGLONG seatedSince = 0;
        if (startSent || now < next || game->MatchEnded || rankedResult.ended) return;
        next = now + 1000;
        if (game->AutoStart) {
            auto* disable = game->Class->GetFunction("MP_GameState_C","MP_Host-SetAutoStart");
            if (disable) {
                SDK::Params::MP_GameState_C_MP_Host_SetAutoStart args{host,false};
                game->ProcessEvent(disable,&args);
            }
            PsoRelay::Diagnostic("RankedStart","WAITING_AUTOSTART_OFF");
            return;
        }
        constexpr std::array<const char*,3> names{"LM","RM","GK"};
        struct Slot {
            SDK::AMP_PlayerState_C* player = nullptr;
            SDK::ASP_Controller_C* controller = nullptr;
            int team = 0, position = -1;
        };
        std::array<Slot,6> slots{};
        const auto collect = [&](const auto& ids, const auto& formation, int team, int offset) {
            const auto& labels = formation.UI_PositionNames_26_F22AE301476F899ED429668260EAD5C0;
            if (labels.Num() < 3 || labels.Num() > 11) return false;
            for (int role = 0; role < 3; ++role) {
                auto& slot = slots[offset+role];
                slot.team = team;
                slot.position = -1;
                for (int index = 0; index < labels.Num(); ++index) {
                    if (labels[index].TextData && labels[index].ToString() == names[role])
                        slot.position = index;
                }
                if (slot.position < 0) return false;
                for (auto* connection : net->ClientConnections) {
                    auto* controller = connection ? connection->PlayerController : nullptr;
                    if (!controller || !controller->IsA(SDK::ASP_Controller_C::StaticClass()) ||
                        !controller->PlayerState || !controller->PlayerState->IsA(SDK::AMP_PlayerState_C::StaticClass())) continue;
                    auto* player = static_cast<SDK::AMP_PlayerState_C*>(controller->PlayerState);
                    if (player->PlayerInitialized && player->SteamID.ToString() == ids[role]) {
                        slot.player = player;
                        slot.controller = static_cast<SDK::ASP_Controller_C*>(controller);
                        break;
                    }
                }
            }
            return true;
        };
        if (!collect(vdsConfig.rankedRed,game->T1Formation,1,0) ||
            !collect(vdsConfig.rankedBlue,game->T2Formation,2,3)) {
            PsoRelay::Diagnostic("RankedStart","WAITING_3V3_FORMATION");
            return;
        }
        const auto ready = [](const Slot& slot) {
            return slot.player && slot.player->Team == slot.team && slot.player->Position == slot.position &&
                   slot.controller->Pawn &&
                   slot.controller->Pawn->IsA(SDK::ASP_Character_C::StaticClass());
        };
        int admitted = 0, positioned = 0;
        const Slot* nextSlot = nullptr;
        for (const auto& slot : slots) {
            if (!slot.player) continue;
            ++admitted;
            if (ready(slot)) ++positioned;
            else if (!nextSlot) nextSlot = &slot;
        }
        PsoRelay::Diagnostic("RankedStart",std::to_string(admitted)+"/6 admitted, "+
            std::to_string(positioned)+"/6 positioned");
        if (positioned != 6) {
            seatedSince = 0;
            if (nextSlot) {
                auto* controller = nextSlot->controller;
                if (auto* spawn = controller->Class->GetFunction("SP_Controller_C","MP_CheckSpawn")) {
                    SDK::Params::SP_Controller_C_MP_CheckSpawn args{nextSlot->team,nextSlot->position};
                    PsoRelay::Diagnostic("RankedLastSpawn",std::to_string(args.Team)+"/"+std::to_string(args.Position));
                    rankedSeatAssignment = controller;
                    controller->ProcessEvent(spawn,&args);
                    rankedSeatAssignment = nullptr;
                }
            }
            return;
        }
        if (!seatedSince) seatedSince = now;
        if (now - seatedSince < 2000) return;
        ConfirmRankedRoster();
        if (auto* start = game->Class->GetFunction("MP_GameState_C","MP_Host-ForceStartMatch")) {
            SDK::Params::MP_GameState_C_MP_Host_ForceStartMatch args{host};
            startSent = true;
            rankedStartIssued = true;
            SampleRankedPresence(net);
            WriteRankedResultLog("start_dispatched");
            game->ProcessEvent(start,&args);
            PsoRelay::Diagnostic("RankedStart","START_DISPATCHED");
        }
    }

    void GrantHostToRemotePlayers(SDK::UWorld* world, SDK::ASP_Controller_C* caller,
        const std::string& owner) {
        if (vdsConfig.jobKey.empty() || !world || !caller || !world->NetDriver || world->NetDriver->ServerConnection) return;
        auto* playerType=SDK::AMP_PlayerState_C::StaticClass();
        auto* gsType=SDK::AMP_GameState_C::StaticClass();
        if(!playerType||!gsType||!world->GameState||!world->GameState->IsA(gsType))return;
        auto* gs=static_cast<SDK::AMP_GameState_C*>(world->GameState);
        const int count=world->NetDriver->ClientConnections.Num();
        if(count<0||count>128||gs->HostIDs.Num()<0||gs->HostIDs.Num()>128)return;
        static int previousWorld=-1;static PsoLeadership::Order order;
        if(previousWorld!=world->Index){order=PsoLeadership::Order{};previousWorld=world->Index;}
        std::vector<std::string> online;
        std::vector<SDK::AMP_PlayerState_C*> players;
        for(int i=0;i<count;++i){
            auto* connection=world->NetDriver->ClientConnections[i];
            auto* pc=connection?connection->PlayerController:nullptr;
            if(!pc||!pc->NetConnection||!pc->PlayerState||!pc->PlayerState->IsA(playerType))continue;
            auto* ps=static_cast<SDK::AMP_PlayerState_C*>(pc->PlayerState);
            const auto id=ps->SteamID.ToString();
            if(!ps->PlayerInitialized||!PsoNet::ValidClaimedSteamId(id)||id==owner)continue;
            if (!PsoServerMute::VerifiedRoomIdentity(ps)) continue;
            online.push_back(id);players.push_back(ps);
        }
        const auto leader=order.Update(online,vdsConfig.creator,GetTickCount64()/1000.0);
        const auto hostName=SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"HostIDs"));
        bool dirty=false,found=false;

        for(int i=0;i<gs->HostIDs.Num();++i){
            auto& id=gs->HostIDs[i];const auto text=id.ToString();
            if(text.empty()||text==owner)continue;
            if(text=="76561198988057990"&&std::find(online.begin(),online.end(),text)!=online.end()){
                if(text==leader)found=true;
                continue;
            }
            if(!PsoNet::ValidClaimedSteamId(text)||id.Num()!=18)continue;
            const auto desired=(!leader.empty()&&!found)?leader:owner;
            if(desired==leader)found=true;
            if(text!=desired){for(size_t n=0;n<17;++n)id.CStr()[n]=static_cast<wchar_t>(desired[n]);dirty=true;}
        }
        if(dirty){SDK::UNetPushModelHelpers::MarkPropertyDirty(gs,hostName);gs->ForceNetUpdate();}
        if(!leader.empty()&&!found){
            auto* fn=gs->Class->GetFunction("MP_GameState_C","MP_Host-GiveHost");
            auto it=std::find(online.begin(),online.end(),leader);
            if(fn&&it!=online.end()){
                struct Params{SDK::ASP_Controller_C* caller;SDK::AMP_PlayerState_C* target;};
                Params params{caller,players[static_cast<size_t>(it-online.begin())]};gs->ProcessEvent(fn,&params);
            }
        }

        for(size_t i=0;i<online.size();++i)if(online[i]=="76561198988057990"){
            bool exists=false;for(int h=0;h<gs->HostIDs.Num();++h)if(gs->HostIDs[h].ToString()==online[i])exists=true;
            if(!exists){auto* fn=gs->Class->GetFunction("MP_GameState_C","MP_Host-GiveHost");
                if(fn){struct P{SDK::ASP_Controller_C* caller;SDK::AMP_PlayerState_C* target;};P p{caller,players[i]};gs->ProcessEvent(fn,&p);}}
        }
        const auto flagName=SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"IsHost"));
        for(size_t i=0;i<players.size();++i){
            const bool desired=online[i]==leader||online[i]=="76561198988057990";
            if(players[i]->IsHost!=desired){players[i]->IsHost=desired;
                SDK::UNetPushModelHelpers::MarkPropertyDirty(players[i],flagName);players[i]->ForceNetUpdate();}
        }
        PsoRelay::Diagnostic("VdsHostPolicy","CREATOR_THEN_JOIN_ORDER");
        PsoRelay::Diagnostic("VdsRoomLeader",leader.empty()?"WAITING_CREATOR_OR_PLAYERS":leader);
        PsoRelay::Diagnostic("VdsRemotePlayers",std::to_string(online.size()));
    }
    void TickVdsHost() {
        if (!vdsConfig.enabled) return;
        ReturnRankedPlayersToMenu();
        VdsState state;
        { std::lock_guard<std::mutex> lock(vdsMutex); state = vdsState; }
        if (!state.failure.empty()) return;
        const auto now = GetTickCount64();
        if (!state.travelled && now - vdsStarted > 180000) { VdsFail("STARTUP_TIMEOUT_CHECK_LAST_WAIT_STATE"); return; }
        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->OwningGameInstance) { PsoRelay::Diagnostic("VdsWait", "WORLD"); return; }
        auto* type = SDK::UPSO_GameInstance_C::StaticClass();
        if (!type || !world->OwningGameInstance->IsA(type)) { PsoRelay::Diagnostic("VdsWait", "GAME_INSTANCE"); return; }
        auto* instance = static_cast<SDK::UPSO_GameInstance_C*>(world->OwningGameInstance);
        const auto level = SDK::UGameplayStatics::GetCurrentLevelName(world, true).ToString();
        if (auto* driver = world->NetDriver; driver && !driver->ServerConnection)
            driver->NetServerMaxTickRate = 60;
        static int limitedWorld = -1;
        if (limitedWorld != world->Index) {
            SDK::UKismetSystemLibrary::ExecuteConsoleCommand(world, SDK::FString(L"t.MaxFPS 60"), nullptr);
            limitedWorld = world->Index;
        }
        if (state.travelled) {
            if (now >= state.expires && !vdsEverPublished.load()) {
                VdsFail("MAP_ADMISSION_OR_PUBLICATION_TIMEOUT_RESTART_PROCESS"); return;
            }
            if (level != vdsConfig.mapName || !world->NetDriver || world->NetDriver->ServerConnection ||
                !world->AuthorityGameMode || SDK::UKismetSystemLibrary::IsStandAlone(world)) {
                PsoRelay::Diagnostic("VdsWait", "LISTEN_WORLD"); return;
            }
            PsoRelay::Diagnostic("VdsDedicated", SDK::UKismetSystemLibrary::IsDedicatedServer(world) ? "YES" : "NO_LISTEN_HOST");
            PsoRelay::Diagnostic("VdsHost", vdsPublished.load() ? "ONLINE" : "WAITING_ADMISSION_AND_HEARTBEAT");
            PsoRelay::Diagnostic("VdsWait", "NONE");
            auto* pc = SDK::UGameplayStatics::GetPlayerController(world, 0);
            auto* psType = SDK::AMP_PlayerState_C::StaticClass();
            auto* controllerType = SDK::ASP_Controller_C::StaticClass();
            if (!pc || pc->NetConnection || !controllerType || !pc->IsA(controllerType) ||
                !pc->PlayerState || !psType || !pc->PlayerState->IsA(psType)) return;
            auto* caller = static_cast<SDK::ASP_Controller_C*>(pc);
            auto* player = static_cast<SDK::AMP_PlayerState_C*>(pc->PlayerState);
            static int spectatorWorld = -1;
            static PsoTeamSize::Initializer teamSizeInit;
            if (player->IsHost && player->PlayerInitialized && player->SteamID.ToString() == state.owner) {
                auto* gsType = SDK::AMP_GameState_C::StaticClass();
                if (!gsType || !world->GameState || !world->GameState->IsA(gsType)) return;
                auto* gs = static_cast<SDK::AMP_GameState_C*>(world->GameState);
                if (vdsConfig.christmas) {

                    constexpr std::string_view marker = "\xE2\x81\xA3\xE2\x81\xA2\xE2\x81\xA3";
                    const auto name = gs->SessionName.ToString();
                    if (!name.empty() && !name.ends_with(marker)) {
                        SetInstanceString(gs, L"SessionName", name + std::string(marker));
                        PsoServerRewards::Net(gs);
                    }
                }
                const auto desired = PsoTeamSize::ForPlayers(vdsConfig.teamSize);
                bool callerListed=false;
                const int hostCount=gs->HostIDs.Num();
                if(hostCount<0||hostCount>128)return;
                for(int i=0;i<hostCount;++i)if(gs->HostIDs[i].ToString()==state.owner){callerListed=true;break;}
                const bool controllerReady=gs->MatchController_Reg || gs->MatchController_Ind;
                PsoRelay::Diagnostic("VdsTeamPlayers", std::to_string(desired.players));
                PsoRelay::Diagnostic("VdsTeamExpectedInternal", std::to_string(desired.internal));
                PsoRelay::Diagnostic("VdsTeamMenuIndex", std::to_string(desired.menuIndex));
                const auto action=teamSizeInit.Next(world->Index,callerListed&&controllerReady,gs->TeamSize,desired,now);
                if(action==PsoTeamSize::Initializer::Step::CallNative){
                    auto* fn=gs->Class->GetFunction("MP_GameState_C","MP_Host-SetTeamSize");
                    if(!fn){PsoRelay::Diagnostic("VdsTeamSize","FUNCTION_MISSING");return;}
                    struct IntParams { SDK::ASP_Controller_C* caller; int value; unsigned char padding[4]; };
                    static_assert(sizeof(IntParams)==16);

                    IntParams params{caller,desired.menuIndex,{}};
                    gs->ProcessEvent(fn,&params);
                    teamSizeInit.Dispatched(now);
                    PsoRelay::Diagnostic("VdsTeamSize","NATIVE_CALL_WAITING_CONFIRMATION");
                    PsoRelay::Diagnostic("VdsTeamAfterNative",std::to_string(gs->TeamSize));
                    PsoRelay::Diagnostic("VdsTeamAttempts",std::to_string(teamSizeInit.Attempts()));
                    return;
                }
                if(action==PsoTeamSize::Initializer::Step::Exhausted){
                    PsoRelay::Diagnostic("VdsTeamSize","NATIVE_RESULT_NOT_CONFIRMED");return;
                }
                if(action!=PsoTeamSize::Initializer::Step::Confirmed){
                    PsoRelay::Diagnostic("VdsTeamSize",controllerReady&&callerListed?"WAITING_CONFIRMATION":"WAITING_NATIVE_HOST_OR_MATCH_CONTROLLER");return;
                }
                PsoRelay::Diagnostic("VdsTeamSize","CONFIRMED_"+std::to_string(desired.players)+"v"+std::to_string(desired.players));
                PsoRelay::Diagnostic("GameT1FormationSize",std::to_string(gs->T1Formation.FormationSize_15_AFC701CA48BF0ED5E6E1A08C97942FEB));
                PsoRelay::Diagnostic("GameT2FormationSize",std::to_string(gs->T2Formation.FormationSize_15_AFC701CA48BF0ED5E6E1A08C97942FEB));
                PsoRelay::Diagnostic("GameT1PositionCount",std::to_string(gs->T1Formation.UI_PositionNames_26_F22AE301476F899ED429668260EAD5C0.Num()));
                PsoRelay::Diagnostic("GameT2PositionCount",std::to_string(gs->T2Formation.UI_PositionNames_26_F22AE301476F899ED429668260EAD5C0.Num()));
                if (spectatorWorld != world->Index) {
                    auto* fn = player->Class->GetFunction("MP_PlayerState_C", "ForceSpectate");
                    if (fn) {
                        player->ProcessEvent(fn, nullptr);
                        spectatorWorld = world->Index;
                        PsoRelay::Diagnostic("VdsLocalSpectator", "NATIVE_EVENT_DISPATCHED");
                    }
                    SDK::UKismetSystemLibrary::ExecuteConsoleCommand(world, SDK::FString(L"t.MaxFPS 60"), nullptr);
                        }
                static int formationWorld = -1;
                static bool formationReady = false;
                static ULONGLONG nextFormationAttempt = 0;
                if (formationWorld != world->Index) {
                    formationWorld = world->Index;
                    formationReady = false;
                    nextFormationAttempt = 0;
                }
                if (vdsConfig.teamSize == 3 && !formationReady && now >= nextFormationAttempt) {
                    nextFormationAttempt = now + 3000;
                    formationReady = InitializeThreeSideFormation(gs);
                    PsoRelay::Diagnostic("VdsThreeSideFormation",formationReady ? "1-2" : "WAITING_1-2");
                }
                if (vdsConfig.ranked && formationReady) PrepareRankedMatch(world->NetDriver,gs,caller,now);
            }
            if (vdsConfig.ranked) return;

            GrantHostToRemotePlayers(world, caller, state.owner);
            return;
        }
        if (level != "MainMenu") { PsoRelay::Diagnostic("VdsWait", "MAIN_MENU"); return; }
        if (!autoLogin.loginRoutesReady || !autoLogin.lobbyRoutesReady) { PsoRelay::Diagnostic("VdsWait", "ROUTES"); return; }
        if (!registrationReady.load() || !directTransportReady.load()) { PsoRelay::Diagnostic("VdsWait", "DIRECT_BACKEND"); return; }
        SDK::UPSO_GameInstance_C* loginInstance = nullptr;
        auto* request = CurrentLogin(&loginInstance);
        if (!request || loginInstance != instance || request->GetStatus() == SDK::EVaRestRequestStatus::Processing ||
            request->GetResponseCode() != 200 || !request->bIsValidJsonResponse) {
            PsoRelay::Diagnostic("VdsWait", "ORIGINAL_GAME_LOGIN"); return;
        }
        std::string id, user, version, ban;
        auto* response = request->GetResponseObject();
        if (!ReadJsonString(response, L"SK", id) || !ReadJsonString(response, L"GSI_SK", user) ||
            !ReadJsonString(response, L"CurrentVersion", version) || !ReadJsonString(response, L"BanReason", ban) ||
            !PsoNet::ValidClaimedSteamId(id) || id != instance->SteamID.ToString() ||
            user.empty() || user == "0" || instance->UserId.ToString() != user ||
            version != instance->CurrentVersion.ToString() || !ban.empty()) {
            PsoRelay::Diagnostic("VdsWait", "GAME_LOGIN_FIELDS_NOT_READY"); return;
        }
        if (!state.owner.empty() && state.owner != id) { VdsFail("LOCAL_IDENTITY_CHANGED_RESTART_PROCESS"); return; }
        {
            std::lock_guard<std::mutex> lock(vdsMutex);
            vdsState.owner = id; vdsState.sampled = now;
        }
        if (!state.responseReady) { PsoRelay::Diagnostic("VdsWait", "ROOM_RESERVATION"); return; }
        if (now >= state.expires) { VdsFail("BOOTSTRAP_EXPIRED_RESTART_PROCESS"); return; }
        auto* system = SDK::UKismetSystemLibrary::StaticClass();
        if (!system || !system->GetFunction("KismetSystemLibrary", "SetStringPropertyByName")) {
            VdsFail("SDK_STRING_SETTER_MISSING"); return;
        }
        SetInstanceString(instance, L"PlayerSessionID", state.bootstrap.ticket);
        SetInstanceString(instance, L"GameSessionName", vdsConfig.name);
        if (instance->PlayerSessionId.ToString() != state.bootstrap.ticket || instance->GameSessionName.ToString() != vdsConfig.name) {
            VdsFail("SDK_PROPERTY_WRITE_MISMATCH"); return;
        }
        instance->MaxPlayers = state.bootstrap.maximum;
        configuredMaximum.store(state.bootstrap.maximum);
        const std::string options = "listen?port=" + std::to_string(state.bootstrap.port) +
            "?MaxPlayers=" + std::to_string(state.bootstrap.maximum) + "?playerid=" + state.bootstrap.ticket;
        const std::wstring wideOptions(options.begin(), options.end());
        const std::wstring wideMap(state.bootstrap.map.begin(), state.bootstrap.map.end());
        { std::lock_guard<std::mutex> lock(vdsMutex); vdsState.travelled = true; }
        PsoRelay::Diagnostic("VdsHost", "OPENLEVEL_REQUESTED");
        PsoRelay::Diagnostic("VdsWait", "LISTEN_WORLD");

        SDK::UKismetSystemLibrary::ExecuteConsoleCommand(world, SDK::FString(L"t.MaxFPS 60"), nullptr);
        SDK::UGameplayStatics::OpenLevel(world,
            SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(wideMap.c_str())), true,
            SDK::FString(wideOptions.c_str()));
    }
    void RunTask(Task task) {
        if (!enabled.load() || GetCurrentThreadId() != windowThread) return;
        lastDispatch.store(GetTickCount64());
        if (task == Task::ListenProbe) { PatchLobbyRoutes(); return; }
        if (task == Task::NetworkStatus) return;
        if (task == Task::LagProbe) { RecordLagSample({}); return; }
        if (task == Task::HostState && SDK::UObject::GObjects->Num() < 1000) return;
        if (task == Task::HostState) {
            if (vdsConfig.ranked) PsoServerMute::blockRankedPositionAction = &BlockRankedPositionAction;
            LagSample sample;
            sample.hostTask = true;
            size_t step = 0;
            auto measure = [&](auto&& action) {
                const auto start = std::chrono::steady_clock::now();
                action();
                sample.hostMs[step++] = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - start).count();
            };
            measure(PsoStaminaBalance::Tick);
            measure(PsoServerMute::Tick);
            measure(PsoServerMute::ExpireEmotes);
            measure([] { PsoServerRewards::Tick(PsoServerMute::Install); });
            measure(AutoPrepareAndRetry);
            measure(ApplyDribblePlayRate);
            measure(SampleHostState);
            measure(TickVdsHost);
            measure(ExecutePendingAdmin);
            if (vdsConfig.enabled) RecordLagSample(sample);
            return;
        }
        if (task == Task::Retry && (!PatchLoginRoutes() || !PatchLobbyRoutes())) {
            return;
        }
        SDK::UPSO_GameInstance_C* instance = nullptr;
        auto* request = CurrentLogin(&instance);
        if (!request) return;
        const auto status = request->GetStatus();
        const auto url = request->GetUrl().ToString();
        if (task != Task::Retry) {
            return;
        }
        if (!PsoLoginRetry::CompletedNoResponse(status,request->GetResponseCode())) {
            return;
        }
        if (request->GetVerb() != SDK::EVaRestRequestVerb::POST ||
            !request->GetRequestObject()) {
            return;
        }
        if (lastRetry == request && lastIndex == request->Index) {
            return;
        }
        lastRetry = request; lastIndex = request->Index;

        request->ResetResponseData();
        request->SetURL(SDK::FString((std::wstring(Target) + L"?v=17").c_str()));
        if (request->GetUrl().ToString() != std::string(TargetA) + "?v=17") {
            return;
        }
        request->ExecuteProcessRequest();
    }
    void ReportSdkFailure() {
        if (vdsConfig.enabled) { VdsFail("SDK_ACCESS_FAILED_CHECK_GAME_BUILD"); WriteVdsStatus(); }
    }

    void RunBoundary(Task task) {
        __try { RunTask(task); }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            enabled.store(false);
            ReportSdkFailure();
        }
    }
    LRESULT CALLBACK MessageHook(int code, WPARAM mode, LPARAM parameter) {
        if (code >= 0 && mode == PM_REMOVE) {
            auto* message = reinterpret_cast<MSG*>(parameter);
            if (message && message->hwnd == (vdsConfig.enabled ? nullptr : gameWindow) && message->message == taskMessage) {
                auto task = static_cast<Task>(message->wParam);
                lagQueueMs = GetTickCount() - message->time;
                message->message = WM_NULL; message->wParam = 0; message->lParam = 0;
                if (task == Task::Retry || task == Task::Inspect ||
                    task == Task::ListenProbe || task == Task::NetworkStatus ||
                    task == Task::HostState || task == Task::LagProbe) RunBoundary(task);
                pending.store(false);
            }
        }
        return CallNextHookEx(nullptr, code, mode, parameter);
    }
    void Queue(Task task) {
        if (pending.exchange(true)) return;
        const BOOL posted = vdsConfig.enabled
            ? PostThreadMessageW(windowThread, taskMessage, static_cast<WPARAM>(task), 0)
            : PostMessageW(gameWindow, taskMessage, static_cast<WPARAM>(task), 0);
        if (!posted) {
            const auto error = GetLastError();
            pending.store(false);
            if (vdsConfig.enabled) PsoRelay::Diagnostic("VdsPostMessageError", std::to_string(error));
        }
    }
    PsoVds::Config ReadVdsConfig() {
        int count = 0;
        auto** argv = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!argv) return {};
        std::vector<std::string> args;
        for (int i = 1; i < count; ++i) {
            std::string arg;
            for (const wchar_t* p = argv[i]; *p; ++p) arg += (*p <= 127 ? static_cast<char>(*p) : '\x80');
            args.push_back(std::move(arg));
        }
        LocalFree(argv);
        return PsoVds::Parse(args);
    }
    DWORD WINAPI Worker(void*) {
        vdsConfig = ReadVdsConfig();
        vdsStarted = GetTickCount64();
        if (!vdsConfig.enabled || vdsConfig.jobKey.empty() || !vdsConfig.error.empty()) return 1;
        bool jobLoaded=false;
        for(int attempt=0;attempt<5&&!jobLoaded;++attempt){
            const auto jobReply=PsoNet::PostJson(L"/api/dynamic/config", "{\"key\":"+PsoNet::JsonQuote(vdsConfig.jobKey)+"}");
            jobLoaded=jobReply.status==200&&PsoVds::ApplyJobConfig(vdsConfig,jobReply.body);
            if(!jobLoaded)Sleep(500);
        }
        if(!jobLoaded){VdsFail("MANAGED_JOB_CONFIG_FAILED");WriteVdsStatus();return 1;}
        struct FinalStatus { ~FinalStatus() { WriteVdsStatus(); } } finalStatus;
        struct MutexGuard { HANDLE h = nullptr; ~MutexGuard() { if (h) CloseHandle(h); } } oneHost;
        if (vdsConfig.enabled) {
            PsoRelay::Diagnostic("VdsHost", "STARTING");
            PsoRelay::Diagnostic("VdsRoom", vdsConfig.name);
            PsoRelay::Diagnostic("VdsMaximumIncludingLocalHost", std::to_string(vdsConfig.maximum));
            PsoRelay::Diagnostic("VdsTransport", "DIRECT_UDP");
            PsoRelay::Diagnostic("VdsRequestedPort", std::to_string(vdsConfig.gamePort));
            WriteVdsStatus();
            if (!vdsConfig.error.empty()) { VdsFail(vdsConfig.error); return 1; }

            SetLastError(ERROR_SUCCESS);
            const auto mutexName = L"Global\\PSO_VDS_Direct_Port_" + std::to_wstring(vdsConfig.gamePort);
            oneHost.h = CreateMutexW(nullptr, FALSE, mutexName.c_str());
            const DWORD error = GetLastError();
            if (!oneHost.h || error == ERROR_ALREADY_EXISTS) { VdsFail("ANOTHER_VDS_HOST_OR_MUTEX_ACCESS_DENIED"); return 1; }
        }
        hostKey = vdsConfig.jobKey;

        HMODULE pinned{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&Worker), &pinned)) {
            if (vdsConfig.enabled) VdsFail("MODULE_PIN_FAILED");
            return 1;
        }
        WriteDirectStatus();

        if (!PsoNet::ValidKey(hostKey)) {
            if (vdsConfig.enabled) VdsFail("CAPABILITY_RANDOM_FAILED");
            return 1;
        }
        if (vdsConfig.enabled) {

            windowThread = OldestLiveThread();
            if (!windowThread || windowThread == GetCurrentThreadId()) { VdsFail("MAIN_THREAD_NOT_FOUND"); return 1; }
        }
        else {
            for (unsigned i = 0; i < 120 && !gameWindow; ++i) {
                EnumWindows(FindUnrealWindow, reinterpret_cast<LPARAM>(&gameWindow));
                if (!gameWindow) Sleep(250);
            }
            if (!gameWindow) return 1;
            windowThread = GetWindowThreadProcessId(gameWindow, nullptr);
            if (!windowThread || windowThread != OldestLiveThread()) {
                return 1;
            }
        }
        taskMessage = RegisterWindowMessageW(L"PSO_TransportRetry_20261024");
        if (!taskMessage) { if (vdsConfig.enabled) VdsFail("REGISTER_MESSAGE_FAILED"); return 1; }
        HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, MessageHook, gPsoDirectDllModuleHandle, windowThread);
        if (!hook) {
            if (vdsConfig.enabled) VdsFail("INSTALL_DISPATCH_HOOK_FAILED");
            return 1;
        }
        bool old4 = false, old5 = false, old6 = false, old7 = false, old8 = false, old9 = false;
        PsoNet::AdapterSelection adapterSelection;
        ULONGLONG nextSample = 0, nextNetwork = 0, nextStatus = 0, nextMuteRefresh = 0, nextLagProbe = 0;
        while (enabled.load() && (vdsConfig.enabled || IsWindow(gameWindow))) {
            const auto now = GetTickCount64();
            const auto savedAt = rankedSavedAt.load();
            if (savedAt && GetTickCount64() - savedAt >= 10000) {
                WriteRankedResultLog("ranked_worker_exit_after_saved_result");
                if (!TerminateProcess(GetCurrentProcess(), 0))
                    WriteRankedResultLog("ranked_worker_exit_failed win32="+std::to_string(GetLastError()));
                break;
            }
            if (now >= nextMuteRefresh) { PsoServerMute::Refresh(); PsoServerRewards::Refresh(); nextMuteRefresh = now + 2000; }
            if (now >= nextSample) { Queue(Task::HostState); nextSample = now + 1000; }
            else if (vdsConfig.enabled && now >= nextLagProbe) {
                Queue(Task::LagProbe);
                nextLagProbe = now + 100;
            }
            if (now >= nextNetwork) {
                ServiceHost(adapterSelection); WriteDirectStatus(); ServiceVdsHost();
                nextNetwork = GetTickCount64() + 5000;
            }
            if (vdsConfig.enabled) {
                const auto last = lastDispatch.load(), tick = GetTickCount64();
                if ((!last && tick - vdsStarted > 60000) || (last && tick - last > 90000)) {
                    VdsFail("NO_MAIN_THREAD_DISPATCH_RESTART_WITH_WINDOWED_TEST");
                    break;
                }
                if (tick >= nextStatus) { FlushLagSamples(); WriteVdsStatus(); nextStatus = tick + 2000; }
                Sleep(30); continue;
            }
            bool f4 = (GetAsyncKeyState(VK_F4) & 0x8000) != 0;
            bool f5 = (GetAsyncKeyState(VK_F5) & 0x8000) != 0;
            bool f6 = (GetAsyncKeyState(VK_F6) & 0x8000) != 0;
            bool f7 = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
            bool f8 = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
            bool f9 = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
            DWORD foreground{};
            GetWindowThreadProcessId(GetForegroundWindow(), &foreground);
            if (foreground == GetCurrentProcessId()) {
                if (f6 && !old6) { enabled.store(false); break; }
                if (f4 && !old4) { adapterSelection.Cycle(); nextNetwork = 0; }
                if (f5 && !old5) Queue(Task::Retry);
                if (f7 && !old7) Queue(Task::Inspect);
                if (f8 && !old8) Queue(Task::ListenProbe);
                if (f9 && !old9) Queue(Task::NetworkStatus);
            }
            old4 = f4; old5 = f5; old6 = f6; old7 = f7; old8 = f8; old9 = f9; Sleep(30);
        }
        enabled.store(false); UnhookWindowsHookEx(hook);
        return 0;
    }
}
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        gPsoDirectDllModuleHandle = module; DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);
        if (!thread) return FALSE;
        CloseHandle(thread);
    }
    return TRUE;
}
