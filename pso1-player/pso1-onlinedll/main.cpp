#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <WinSock2.h>
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cwchar>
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
#include "host_menu_rpc.hpp"
#include "SDK/Engine_classes.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/CustomLobbies_classes.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include "SDK/VaRest_classes.hpp"
#include "stamina_balance.hpp"
#include "reward_client.hpp"
#include "developer_badge.hpp"
#include "community_discords.hpp"
#include "league_hair.hpp"
#include "twerk_emote.hpp"
#include "local_menu_return.hpp"
#include "ranked_menu.hpp"
#include "bedford_christmas.hpp"
#pragma comment(lib, "User32.lib")
#pragma comment(lib, "Winhttp.lib")

namespace {
    constexpr wchar_t Target[] = L"https://ohiohook.cc/relay-test/PSO-Login1-6";
    constexpr char TargetA[] = "https://ohiohook.cc/relay-test/PSO-Login1-6";
    constexpr char Source[] = "https://d26fkfopzr4x6n.cloudfront.net/PSO-Login1-6";

    bool PatchLoginRoutes();
    bool PatchLobbyRoutes();
    bool PatchHostKey(SDK::UClass*, const char*, const char*, int, std::initializer_list<int>);
    bool PatchTicketForwarding(SDK::UClass*);
    std::string hostKey;
    std::atomic<bool> directTransportReady{ false };
    struct HostSample {
        bool active = false;
        std::string owner, map, world, roster, playerNames;
        int players = 0, maximum = 18;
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
    SDK::UVaRestRequestJSON* lastRetry{};
    int lastIndex = -1;
    enum class Task : WPARAM { Retry = 1, Inspect = 2, ListenProbe = 3, NetworkStatus = 4, HostState = 5, CosmeticRGB = 6 };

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
        std::string replacement = std::string("https://ohiohook.cc/relay-test") + path + "?v=17&";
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
        std::string routed = "https://ohiohook.cc/relay-test/PSO-LoginMP1-6-4?v=17&";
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
                    if (clean == "https://ohiohook.cc/relay-test/PSO-LoginMP1-6-4") {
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
        if (url.substr(0, url.find('?')) != "https://ohiohook.cc/relay-test/PSO-LoginMP1-6-4") return;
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
            PsoRelay::Diagnostic("HostWorld", sample.active ? "LISTEN_HOST" : (world->NetDriver && world->NetDriver->ServerConnection ? "CLIENT" : "NOT_LISTEN_HOST"));
            if (sample.active) {
                if (!lastActive || lastWorldIndex != world->Index) {
                    ++worldEpoch;

                    SDK::UKismetSystemLibrary::ExecuteConsoleCommand(world,
                        SDK::FString(L"t.IdleWhenNotForeground 0"), nullptr);
                }
                const int desired = configuredMaximum.load();
                if (desired >= 2 && desired <= 44 && world->AuthorityGameMode && world->AuthorityGameMode->GameSession) {
                    world->AuthorityGameMode->GameSession->MaxPlayers = desired;
                    static_cast<SDK::UPSO_GameInstance_C*>(base)->MaxPlayers = desired;
                    static int appliedWorld = -1, appliedMaximum = 0;
                    if (appliedWorld != world->Index || appliedMaximum != desired) {
                        appliedWorld = world->Index; appliedMaximum = desired;
                    }
                }
                EnforceRemoteAdmission(world);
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
        hostSample = std::move(sample);
    }
    void ServiceHost(PsoNet::AdapterSelection& selection) {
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
        PsoRelay::Diagnostic("HeartbeatError", result["error"]);
        const bool success = heartbeat.status == 200 && heartbeatReader.Read(result) &&
            result["status"] == (publishing ? "online" : "removed");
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
    const char* LoginStatusName(SDK::EVaRestRequestStatus status) {
        switch(status) {
            case SDK::EVaRestRequestStatus::NotStarted:return "NOT_STARTED";
            case SDK::EVaRestRequestStatus::Processing:return "PROCESSING";
            case SDK::EVaRestRequestStatus::Failed:return "FAILED";
            case SDK::EVaRestRequestStatus::Failed_ConnectionError:return "CONNECTION_ERROR";
            case SDK::EVaRestRequestStatus::Succeeded:return "SUCCEEDED";
            default:return "UNKNOWN";
        }
    }
    void CaptureLoginState(SDK::UPSO_GameInstance_C* instance,SDK::UVaRestRequestJSON* request) {

        static SDK::UVaRestRequestJSON* seen=nullptr;
        static int seenIndex=-1;
        static SDK::EVaRestRequestStatus previous=SDK::EVaRestRequestStatus::NotStarted;
        static int previousCode=0;
        static ULONGLONG firstSeen=0,stateSince=0;
        const auto now=GetTickCount64();
        PsoRelay::Diagnostic("MenuLoginDiagRevision","READ_ONLY_V1");
        PsoRelay::Diagnostic("LoginSampleUptime_ms",std::to_string(now));
        PsoRelay::Diagnostic("LoginRequestPresent",request?"YES":"NO");
        if(!request) {
            seen=nullptr;seenIndex=-1;firstSeen=stateSince=0;
            PsoRelay::Diagnostic("LoginRequestStatus","NO_REQUEST");
            PsoRelay::Diagnostic("LoginHTTPCode","NONE");
            PsoRelay::Diagnostic("LoginValidJSON","UNKNOWN");
            PsoRelay::Diagnostic("LoginRequestBody","UNKNOWN");
            PsoRelay::Diagnostic("LoginResponseSK","UNKNOWN");
            PsoRelay::Diagnostic("LoginResponseGSI","UNKNOWN");
            PsoRelay::Diagnostic("LoginBanReason","UNKNOWN");
            PsoRelay::Diagnostic("LoginRequestURL","NONE");
            PsoRelay::Diagnostic("LoginRequestAge_ms","0");
            PsoRelay::Diagnostic("LoginStateAge_ms","0");
            PsoRelay::Diagnostic("LoginResponseBytes","0");
            return;
        }
        const auto status=request->GetStatus();const int code=request->GetResponseCode();
        if(seen!=request||seenIndex!=request->Index) {
            seen=request;seenIndex=request->Index;firstSeen=stateSince=now;previous=status;previousCode=code;
        } else if(status!=previous||code!=previousCode) {
            stateSince=now;previous=status;previousCode=code;
        }
        auto url=request->GetUrl().ToString();url.resize(url.find('?')==std::string::npos?url.size():url.find('?'));
        const bool known=url==Source||url==TargetA;
        PsoRelay::Diagnostic("LoginRequestURL",known?url:"OTHER_URL_REDACTED");
        PsoRelay::Diagnostic("LoginRequestIndex",std::to_string(request->Index));
        PsoRelay::Diagnostic("LoginRequestStatus",LoginStatusName(status));
        PsoRelay::Diagnostic("LoginHTTPCode",std::to_string(code));
        PsoRelay::Diagnostic("LoginValidJSON",request->bIsValidJsonResponse?"YES":"NO");
        PsoRelay::Diagnostic("LoginResponseBytes",std::to_string(request->ResponseSize));
        PsoRelay::Diagnostic("LoginRequestAge_ms",std::to_string(now-firstSeen));
        PsoRelay::Diagnostic("LoginStateAge_ms",std::to_string(now-stateSince));
        const auto id=instance?instance->SteamID.ToString():std::string{};
        auto* body=request->GetRequestObject();
        const bool matchingBody=body&&body->HasField(SDK::FString(L"steamid"))&&!id.empty()&&
            body->GetStringField(SDK::FString(L"steamid")).ToString()==id;
        PsoRelay::Diagnostic("LoginRequestBody",matchingBody?"IDENTITY_MATCH":(body?"IDENTITY_MISSING_OR_MISMATCH":"NONE"));
        auto* response=request->bIsValidJsonResponse?request->GetResponseObject():nullptr;
        PsoRelay::Diagnostic("LoginResponseSK",response&&response->HasField(SDK::FString(L"SK"))?
            (response->GetStringField(SDK::FString(L"SK")).ToString()==id&&!id.empty()?"IDENTITY_MATCH":"IDENTITY_MISMATCH"):"MISSING");
        PsoRelay::Diagnostic("LoginResponseGSI",response&&response->HasField(SDK::FString(L"GSI_SK"))&&
            !response->GetStringField(SDK::FString(L"GSI_SK")).ToString().empty()?"PRESENT":"MISSING_OR_EMPTY");
        PsoRelay::Diagnostic("LoginBanReason",response&&response->HasField(SDK::FString(L"BanReason"))&&
            !response->GetStringField(SDK::FString(L"BanReason")).ToString().empty()?"PRESENT":"EMPTY_OR_MISSING");
    }
    struct AutoLoginState {
        PsoMenuLoginScope::State menuScope;
        bool loginRoutesReady = false;
        bool lobbyRoutesReady = false;
        ULONGLONG nextRouteAttempt = 0;
        ULONGLONG nextRetry = 0;
    };
    AutoLoginState autoLogin;
    void RunTask(Task task);
    bool CanRetryAccountLogin(SDK::UVaRestRequestJSON* request) {
        if (request->GetResponseCode() != 403 || !request->bIsValidJsonResponse ||
            request->GetStatus() == SDK::EVaRestRequestStatus::Processing ||
            !GetEnvironmentVariableW(L"PSO_STEAM_ACCOUNT_SESSION", nullptr, 0)) return false;
        const auto url = request->GetUrl().ToString();
        if (url.substr(0, url.find('?')) != TargetA) return false;
        std::string error;
        return PsoLocalMenuReturn::Read(request->GetResponseObject(), L"error", error) &&
            error == "verified_steam_session_required";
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
        if (PsoLocalMenuReturn::SameSession(PsoLocalMenuReturn::Instance(world))) {
            PsoRelay::Diagnostic("AutoLogin", "LOCAL_MENU_RETURN_NO_RELOGIN"); return;
        }
        if (!registrationReady.load() || !directTransportReady.load()) {
            PsoRelay::Diagnostic("AutoLogin", "WAITING_DIRECT_BACKEND"); return;
        }
        SDK::UPSO_GameInstance_C* instance = nullptr;
        auto* request = CurrentLogin(&instance);
        CaptureLoginState(instance,request);
        if (!request) { PsoRelay::Diagnostic("AutoLogin", "WAITING_GAME_LOGIN_REQUEST"); return; }
        if (request->GetResponseCode() == 200) {
            PsoRelay::Diagnostic("AutoLogin", "HTTP_RESPONSE_RECEIVED"); return;
        }
        if (!PsoLoginRetry::CompletedNoResponse(request->GetStatus(),request->GetResponseCode()) && !CanRetryAccountLogin(request)) {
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

    int ProbeHostMenuRpc(SDK::UFunction* fn, size_t offset,
        const PsoHostMenu::ScriptName* before, const PsoHostMenu::ScriptName* after,
        unsigned char** found) {
        __try {
            auto* a = reinterpret_cast<ScriptArrayView*>(reinterpret_cast<unsigned char*>(fn) + offset);
            if (!a->data || a->count != 1060 || a->capacity < a->count || a->capacity > 4 * 1024 * 1024) return 0;
            const int state = PsoHostMenu::State(a->data, a->count, *before, *after);
            if (state) *found = a->data;
            return state;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    bool WriteHostMenuRpc(unsigned char* script, const PsoHostMenu::ScriptName* before,
        const PsoHostMenu::ScriptName* after) {
        __try { return PsoHostMenu::Apply(script, 1060, *before, *after); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    void PatchRemoteHostStart() {
        static ULONGLONG nextAttempt = 0;
        if (GetTickCount64() < nextAttempt) return;
        nextAttempt = GetTickCount64() + 2000;
        auto* world = SDK::UWorld::GetWorld();
        if (!world || !world->NetDriver || !world->NetDriver->ServerConnection) return;
        auto* controller = SDK::ASP_Controller_C::StaticClass();
        auto* beforeFn = controller ? controller->GetFunction("SP_Controller_C", "MP_Host-ForceStartMatch") : nullptr;
        auto* afterFn = controller ? controller->GetFunction("SP_Controller_C", "CL_Host_ForceStartMatch") : nullptr;
        const auto clientFlag = static_cast<uint32_t>(SDK::EFunctionFlags::NetClient);
        const auto serverFlag = static_cast<uint32_t>(SDK::EFunctionFlags::NetServer);
        if (!beforeFn || !afterFn || !(beforeFn->FunctionFlags & clientFlag) ||
            (beforeFn->FunctionFlags & serverFlag) || !(afterFn->FunctionFlags & serverFlag) ||
            (afterFn->FunctionFlags & clientFlag)) {
            PsoRelay::Diagnostic("HostStartRPC", "FUNCTION_OR_DIRECTION_MISMATCH"); return;
        }
        auto* menu = LoadBlueprintClass(L"/Game/GameModes/Multiplayer/UI/SubWidgets/HostMenu.HostMenu_C");
        auto* graph = menu ? menu->GetFunction("HostMenu_C", "ExecuteUbergraph_HostMenu") : nullptr;
        if (!graph) { PsoRelay::Diagnostic("HostStartRPC", "MENU_GRAPH_UNAVAILABLE"); return; }
        const auto oldFName = SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"MP_Host-ForceStartMatch"));
        const auto newFName = SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"CL_Host_ForceStartMatch"));
        const PsoHostMenu::ScriptName before{ static_cast<uint32_t>(oldFName.ComparisonIndex),
            static_cast<uint32_t>(oldFName.GetDisplayIndex()), oldFName.Number };
        const PsoHostMenu::ScriptName after{ static_cast<uint32_t>(newFName.ComparisonIndex),
            static_cast<uint32_t>(newFName.GetDisplayIndex()), newFName.Number };
        unsigned char* script = nullptr;
        for (size_t offset = 0x60; offset <= 0xA0; offset += 8) {
            unsigned char* candidate = nullptr;
            if (!ProbeHostMenuRpc(graph, offset, &before, &after, &candidate)) continue;
            if (script && script != candidate) {
                PsoRelay::Diagnostic("HostStartRPC", "AMBIGUOUS_GRAPH_NO_WRITE"); return;
            }
            script = candidate;
        }
        const bool ready = script && WriteHostMenuRpc(script, &before, &after);
        PsoRelay::Diagnostic("HostStartRPC", ready ? "READY_CLIENT_TO_SERVER" : "GRAPH_MISMATCH_NO_WRITE");
    }
    void TickBedfordEffects() {
        static bool faulted = false;
        if (faulted) return;
        __try { PsoBedfordChristmas::Tick(); }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            faulted = true;
        }
    }
    void RunTask(Task task) {
        if (!enabled.load() || GetCurrentThreadId() != windowThread) return;
        if (task == Task::ListenProbe) { PatchLobbyRoutes(); return; }
        if (task == Task::NetworkStatus) return;
        if (task == Task::CosmeticRGB) {
            PsoAntiCheat::Sample();
            PsoLocalMenuReturn::FastTick();
            PsoDeveloperBadge::Animate();
            PsoLeagueHair::FastTick();
            PsoMask::Poll(); PsoRankedMenu::Tick(hostKey);
            PsoMask::PublishAppearance();
            PsoTwerk::Tick();

            static ULONGLONG nextAppearanceRefresh = 0;
            const auto now = GetTickCount64();
            static SDK::ACharacter* previousPawn = nullptr;
            static int previousPawnIndex = -1;
            auto* world = SDK::UWorld::GetWorld();
            auto* pawn = world ? SDK::UGameplayStatics::GetPlayerCharacter(world, 0) : nullptr;
            const int pawnIndex = pawn ? pawn->Index : -1;
            if (pawn != previousPawn || pawnIndex != previousPawnIndex || now >= nextAppearanceRefresh) {
                previousPawn = pawn;
                previousPawnIndex = pawnIndex;
                nextAppearanceRefresh = now + 100;
                PsoLeagueHair::Tick();
                PsoMask::Tick();
            }
            TickBedfordEffects();
            return;
        }
        if (task == Task::HostState) { PsoLocalMenuReturn::Tick(); PsoStaminaBalance::Tick(); PsoDeveloperBadge::Tick(); PsoCommunityDiscords::Tick(); AutoPrepareAndRetry(); PatchRemoteHostStart(); ApplyDribblePlayRate(); SampleHostState(); ExecutePendingAdmin(); return; }
        if (task == Task::Retry && PsoLocalMenuReturn::Active(SDK::UWorld::GetWorld())) {
            PsoRelay::Diagnostic("AutoLogin", "LOCAL_MENU_RETURN_NO_RELOGIN"); return;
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
        if (!PsoLoginRetry::CompletedNoResponse(status,request->GetResponseCode()) && !CanRetryAccountLogin(request)) {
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
        PsoLocalMenuReturn::ApplyAccountHeader(request, request->GetUrl().ToString());
        request->ExecuteProcessRequest();
    }

    void RunBoundary(Task task) {
        __try { RunTask(task); }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            enabled.store(false);
        }
    }
    void ObserveMaskRelease(UINT message, WPARAM key) {
        __try { PsoMask::ObserveRelease(message, key); }
        __except (EXCEPTION_EXECUTE_HANDLER) { enabled.store(false); }
    }
    LRESULT CALLBACK MessageHook(int code, WPARAM mode, LPARAM parameter) {
        if (code >= 0 && mode == PM_REMOVE) {
            auto* message = reinterpret_cast<MSG*>(parameter);
            if (message && message->hwnd == gameWindow && enabled.load() &&
                PsoTwerk::SuppressNativeEmoteKey(message->message, message->wParam)) {
                message->message = WM_NULL;
                message->wParam = 0;
                message->lParam = 0;
            }
            if (message && message->hwnd == gameWindow && enabled.load() &&
                (message->message == WM_LBUTTONUP || message->message == WM_KEYUP)) {
                ObserveMaskRelease(message->message, message->wParam);
            }
            if (message && message->hwnd == gameWindow && enabled.load() && message->message == WM_KEYDOWN) {
                PsoTwerk::ObserveKey(message->wParam, message->lParam);
            }
            if (message && message->hwnd == gameWindow && message->message == taskMessage) {
                auto task = static_cast<Task>(message->wParam);
                message->message = WM_NULL; message->wParam = 0; message->lParam = 0;
                if (task == Task::Retry || task == Task::Inspect ||
                    task == Task::ListenProbe || task == Task::NetworkStatus || task == Task::HostState ||
                    task == Task::CosmeticRGB) RunBoundary(task);
                pending.store(false);
            }
        }
        return CallNextHookEx(nullptr, code, mode, parameter);
    }
    void Queue(Task task) {
        if (pending.exchange(true)) return;
        if (!PostMessageW(gameWindow, taskMessage, static_cast<WPARAM>(task), 0)) {
            pending.store(false);
        }
    }
    DWORD WINAPI Worker(void*) {
        hostKey = PsoNet::RandomKey();

        HMODULE pinned{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&Worker), &pinned)) return 1;

        if (!PsoNet::ValidKey(hostKey)) {
            return 1;
        }
        for (unsigned i = 0; i < 120 && !gameWindow; ++i) {
            EnumWindows(FindUnrealWindow, reinterpret_cast<LPARAM>(&gameWindow));
            if (!gameWindow) Sleep(250);
        }
        if (!gameWindow) return 1;

        DWORD windowProcess = 0;
        windowThread = GetWindowThreadProcessId(gameWindow, &windowProcess);
        if (!windowThread || windowProcess != GetCurrentProcessId()) {
            return 1;
        }
        taskMessage = RegisterWindowMessageW(L"PSO_TransportRetry_20261024");
        if (!taskMessage) return 1;
        HHOOK hook = SetWindowsHookExW(WH_GETMESSAGE, MessageHook, gPsoDirectDllModuleHandle, windowThread);
        if (!hook) {
            return 1;
        }
        bool old4 = false, old5 = false, old6 = false, old7 = false, old8 = false, old9 = false;
        PsoNet::AdapterSelection adapterSelection;
        ULONGLONG nextSample = 0, nextNetwork = 0, nextCosmetic = 0;
        while (enabled.load() && IsWindow(gameWindow)) {
            const auto now = GetTickCount64();
            if (now >= nextSample) { Queue(Task::HostState); nextSample = now + 1000; }
            if (now >= nextCosmetic) { Queue(Task::CosmeticRGB); nextCosmetic = now + 16; }
            PsoRewards::Service();
            PsoAntiCheat::Service();
            if (now >= nextNetwork) { ServiceHost(adapterSelection); nextNetwork = GetTickCount64() + 5000; }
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
            old4 = f4; old5 = f5; old6 = f6; old7 = f7; old8 = f8; old9 = f9; Sleep(8);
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
