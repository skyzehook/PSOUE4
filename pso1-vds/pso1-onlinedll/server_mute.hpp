#pragma once
#include "emote_wire.hpp"
#include "SDK/SP_Character_parameters.hpp"
#include "mute_policy.hpp"
#include "server_rewards.hpp"
#include "host_network.hpp"
#include "SDK/Engine_classes.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include <filesystem>
#include <fstream>
#include <mutex>
#include <ctime>
#include <vector>
#include <algorithm>
#include <array>
#include <atomic>

namespace PsoServerMute {
inline std::mutex recordsMutex;
inline std::unordered_map<std::string, PsoMutePolicy::Record> records;

inline void Refresh() {
    const std::filesystem::path directory = L"C:/PSO-Security/mutes";
    std::error_code error;
    const bool exists = std::filesystem::exists(directory, error);
    if (error) { PsoRelay::Diagnostic("GlobalMuteStore", "READ_FAILED_KEEP_PREVIOUS"); return; }
    std::unordered_map<std::string, PsoMutePolicy::Record> next;
    if (exists) {
        std::filesystem::directory_iterator it(directory, error), end;
        if (error) { PsoRelay::Diagnostic("GlobalMuteStore", "READ_FAILED_KEEP_PREVIOUS"); return; }
        for (; it != end; it.increment(error)) {
            if (error) break;
            const auto filename = it->path().filename().string();
            if (filename.size() != 24 || filename.rfind("s-", 0) != 0 || filename.substr(19) != ".json") continue;
            std::ifstream input(it->path(), std::ios::binary);
            if (!input) { error = std::make_error_code(std::errc::io_error); break; }
            std::string text(4097, '\0'); input.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<size_t>(input.gcount()));
            std::unordered_map<std::string, std::string> fields;
            std::string id; PsoMutePolicy::Record record;
            if (text.size() > 4096 || !PsoNet::LoginJsonReader(text).Read(fields) ||
                !PsoMutePolicy::Decode(filename, fields, id, record)) continue;
            if (PsoMutePolicy::Active(record, static_cast<std::int64_t>(std::time(nullptr)))) next.emplace(id, std::move(record));
        }
        if (error) { PsoRelay::Diagnostic("GlobalMuteStore", "READ_FAILED_KEEP_PREVIOUS"); return; }
    }
    { std::lock_guard<std::mutex> lock(recordsMutex); records.swap(next); }
    PsoRelay::Diagnostic("GlobalMuteStore", "READY");
}
inline bool Lookup(const std::string& id, PsoMutePolicy::Record* result = nullptr) {
    std::lock_guard<std::mutex> lock(recordsMutex);
    const auto it = records.find(id);
    if (it == records.end() || !PsoMutePolicy::Active(it->second, static_cast<std::int64_t>(std::time(nullptr)))) return false;
    if (result) *result = it->second;
    return true;
}
inline std::wstring Wide(const std::string& text) {
    if (text.empty()) return {};
    const auto n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (n <= 0) return L"Muted by server moderation";
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}
using Event = void (*)(const SDK::UObject*, SDK::UFunction*, void*);
struct Hook { void** table; Event original; };
inline std::mutex hooksMutex;
inline std::array<Hook, 32> hooks{};
inline std::atomic<size_t> hookCount{0};
inline SDK::UFunction* sendMessage = nullptr;
inline SDK::UFunction* receiveMessage = nullptr;

struct ActiveEmote {
    int signal;
    int objectIndex;
    ULONGLONG expires;
    SDK::UCharacterMovementComponent* movement = nullptr;
    float priorSpeed = 0.0f;
    bool priorOrient = false;
};
inline std::unordered_map<SDK::ASP_Character_C*, ActiveEmote> activeEmotes;
inline SDK::UFunction* emoteRpc = nullptr;

inline SDK::UFunction* emotePawnTick = nullptr;
inline constexpr float EmoteWalkSpeed = 90.0f;

inline void RestoreEmoteMovement(SDK::ASP_Character_C* pawn, const ActiveEmote& state) {
    auto* movement = pawn->CharacterMovement;
    if (!movement || movement != state.movement) return;
    if (movement->MaxWalkSpeed == EmoteWalkSpeed) movement->MaxWalkSpeed = state.priorSpeed;
    if (movement->bOrientRotationToMovement) movement->bOrientRotationToMovement = state.priorOrient;
}

inline void KeepEmoteMovement(const SDK::UObject* object, SDK::UFunction* function) {
    if (!emotePawnTick || function != emotePawnTick ||
        !object->IsA(SDK::ASP_Character_C::StaticClass())) return;
    auto* pawn = static_cast<const SDK::ASP_Character_C*>(object);
    const auto active = activeEmotes.find(const_cast<SDK::ASP_Character_C*>(pawn));
    if (active == activeEmotes.end()) return;
    const auto& state = active->second;
    auto* movement = pawn->CharacterMovement;
    if (state.objectIndex != pawn->Index || state.signal != pawn->EmoteState ||
        GetTickCount64() >= state.expires || !movement || movement != state.movement) return;
    movement->MaxWalkSpeed = EmoteWalkSpeed;
    movement->bOrientRotationToMovement = true;
}

inline void ExpireEmotes() {
    const auto now = GetTickCount64();
    for (auto it = activeEmotes.begin(); it != activeEmotes.end();) {
        auto* pawn = it->first;
        const auto state = it->second;
        const bool present = state.objectIndex >= 0 && state.objectIndex < SDK::UObject::GObjects->Num() &&
            SDK::UObject::GObjects->GetByIndex(state.objectIndex) == pawn;
        if (present && now < state.expires && pawn->EmoteState == state.signal) {
            ++it;
            continue;
        }
        if (present && pawn->EmoteState == state.signal) {
            pawn->EmoteState = 0;
            pawn->ForceNetUpdate();
        }
        if (present) RestoreEmoteMovement(pawn, state);
        it = activeEmotes.erase(it);
    }
}

inline bool HandleEmote(const SDK::UObject* object, SDK::UFunction* function, void* parameters) {
    if (!emoteRpc || function != emoteRpc || !parameters ||
        !object->IsA(SDK::ASP_Character_C::StaticClass())) return false;
    auto* pawn = static_cast<SDK::ASP_Character_C*>(const_cast<SDK::UObject*>(object));
    const int signal = static_cast<SDK::Params::SP_Character_C_Set_EmoteState*>(parameters)->EmoteState_0;
    if (signal > -PsoEmoteWire::Base && signal < PsoEmoteWire::Base) return false;
    if (pawn->GetLocalRole() != SDK::ENetRole::ROLE_Authority) return true;
    const auto now = GetTickCount64();
    auto current = activeEmotes.find(pawn);
    if (signal < 0) {
        if (current != activeEmotes.end() && current->second.objectIndex == pawn->Index &&
            signal == -current->second.signal && pawn->EmoteState == current->second.signal) {
            pawn->EmoteState = 0;
            pawn->ForceNetUpdate();
            RestoreEmoteMovement(pawn, current->second);
            activeEmotes.erase(current);
        }
        return true;
    }
    const int kind = PsoEmoteWire::Kind(signal);
    if (!kind || !pawn->PlayerState || !pawn->InputEnabled) return true;
    if (current != activeEmotes.end() && current->second.objectIndex == pawn->Index &&
        now < current->second.expires) return true;
    if (pawn->EmoteState != 0 && !PsoEmoteWire::Kind(pawn->EmoteState)) return true;
    if (current != activeEmotes.end() && current->second.objectIndex == pawn->Index)
        RestoreEmoteMovement(pawn, current->second);
    ActiveEmote state{signal,pawn->Index,kind >= 3 ? ~ULONGLONG{0} : now + PsoEmoteWire::Lifetime(kind)};
    if (kind == 2 || kind == 3) {
        state.movement = pawn->CharacterMovement;
        if (state.movement) {
            state.priorSpeed = state.movement->MaxWalkSpeed;
            state.priorOrient = state.movement->bOrientRotationToMovement;
            state.movement->MaxWalkSpeed = EmoteWalkSpeed;
            state.movement->bOrientRotationToMovement = true;
        }
    }
    activeEmotes.insert_or_assign(pawn, state);
    pawn->EmoteState = signal;
    pawn->ForceNetUpdate();
    return true;
}

inline bool VerifiedRoomIdentity(const SDK::AMP_PlayerState_C* player) {
    const auto id = player->SteamID.ToString();
    if (!PsoNet::ValidClaimedSteamId(id)) return false;
    auto* request = player->VaRestRequest;
    if (!request || request->GetResponseCode() != 200 || !request->bIsValidJsonResponse) return false;
    const auto url = request->GetUrl().ToString();
    if (url.substr(0, url.find('?')) != "http://127.0.0.1:1338/PSO-LoginMP1-6-4") return false;
    auto* response = request->GetResponseObject();
    const SDK::FString key(L"room_identity");
    auto* field = response && response->HasField(key) ? response->GetField(key) : nullptr;
    return field && field->GetType() == SDK::EVaJson::String && field->AsString().ToString() == id;
}

inline bool RefuseUnverifiedHostAction(const SDK::UObject* object, SDK::UFunction* function,
                                       void* parameters) {
    if (!function) return false;
    const bool isController = object->IsA(SDK::ASP_Controller_C::StaticClass());
    if (!isController && (!parameters || !object->IsA(SDK::AMP_GameState_C::StaticClass()))) return false;
    struct NameCheck { SDK::FName name{}; bool valid = false; bool hostAction = false; };
    static thread_local std::array<NameCheck, 256> names{};
    const auto name = function->Name;
    auto& check = names[static_cast<unsigned>(name.ComparisonIndex) % names.size()];
    if (!check.valid || check.name != name)
        check = {name, true, function->GetName().rfind("MP_Host-", 0) == 0};
    if (!check.hostAction) return false;
    const SDK::ASP_Controller_C* caller = nullptr;
    if (isController) {
        caller = static_cast<const SDK::ASP_Controller_C*>(object);
    } else {
        caller = *static_cast<SDK::ASP_Controller_C**>(parameters);
    }
    if (!caller) return true;
    if (!caller->NetConnection) return false;
    auto* state = caller->PlayerState;
    return !state || !state->IsA(SDK::AMP_PlayerState_C::StaticClass()) ||
        !VerifiedRoomIdentity(static_cast<const SDK::AMP_PlayerState_C*>(state));
}

inline void (*rankedEndEvent)(const SDK::UObject*, const SDK::UFunction*) = nullptr;
inline bool (*blockRankedPositionAction)(const SDK::UObject*, const SDK::UFunction*, const void*) = nullptr;

inline void EventGuard(const SDK::UObject* object, SDK::UFunction* function, void* parameters) {
    Event original = nullptr;
    const auto count = hookCount.load(std::memory_order_acquire);
    for (size_t i = 0; i < count; ++i) {
        if (hooks[i].table == object->VTable) {
            original = hooks[i].original;
            break;
        }
    }
    if (!original || HandleEmote(object, function, parameters)) return;
    if (RefuseUnverifiedHostAction(object, function, parameters)) return;
    if (blockRankedPositionAction && blockRankedPositionAction(object,function,parameters)) return;
    PsoServerRewards::Filter(object,function,parameters);
    if (function && function == sendMessage && object->IsA(SDK::ASP_Controller_C::StaticClass())) {
        const auto* controller = static_cast<const SDK::ASP_Controller_C*>(object);
        auto* state = controller->PlayerState;
        if (state && state->IsA(SDK::AMP_PlayerState_C::StaticClass()) &&
            Lookup(static_cast<SDK::AMP_PlayerState_C*>(state)->SteamID.ToString())) return;
    }
    if (function && function == receiveMessage && parameters && object->IsA(SDK::AMP_GameState_C::StaticClass())) {

        auto* sender = *static_cast<SDK::AMP_PlayerState_C**>(parameters);
        const auto* game = static_cast<const SDK::AMP_GameState_C*>(object);
        const int count = game->PlayerArray.Num();
        if (count >= 0 && count <= 128) for (int i = 0; i < count; ++i) {
            auto* player = game->PlayerArray[i];
            if (player == sender && player && player->IsA(SDK::AMP_PlayerState_C::StaticClass()) &&
                Lookup(static_cast<SDK::AMP_PlayerState_C*>(player)->SteamID.ToString())) return;
        }
    }
    if (rankedEndEvent) rankedEndEvent(object,function);
    original(object, function, parameters);
    KeepEmoteMovement(object, function);
}
inline bool Install(SDK::UObject* object) {
    if (object && !emoteRpc && object->IsA(SDK::ASP_Character_C::StaticClass())) {
        emoteRpc = object->Class->GetFunction("SP_Character_C", "Set_EmoteState");
        emotePawnTick = object->Class->GetFunction("SP_Character_C", "ReceiveTick");
    }
    if (!object || !object->VTable) return false;
    auto** table = static_cast<void**>(object->VTable);
    std::lock_guard<std::mutex> lock(hooksMutex);
    const auto count = hookCount.load(std::memory_order_relaxed);
    for (size_t i = 0; i < count; ++i)
        if (hooks[i].table == table) return table[SDK::Offsets::ProcessEventIdx] == reinterpret_cast<void*>(&EventGuard);
    if (count == hooks.size()) return false;
    auto** slot = &table[SDK::Offsets::ProcessEventIdx];
    if (!*slot || *slot == reinterpret_cast<void*>(&EventGuard)) return false;
    DWORD protection = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) return false;

    hooks[count] = {table, reinterpret_cast<Event>(*slot)};
    hookCount.store(count + 1, std::memory_order_release);
    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot), reinterpret_cast<void*>(&EventGuard));
    DWORD unused = 0; VirtualProtect(slot, sizeof(void*), protection, &unused);
    return true;
}
struct Owned {
    SDK::AMP_PlayerState_C* player; int index; std::string id;
    bool previousMuted; std::string previousReason; std::string appliedReason;
};
inline std::vector<Owned> owned;
inline bool SetReason(SDK::AMP_PlayerState_C* player, const std::string& reason) {
    auto* fn = player->Class->GetFunction("MP_PlayerState_C", "Set_MuteReason");
    if (!fn) return false;
    const auto wide = Wide(reason);
    struct Params { SDK::FString reason; } params{SDK::FString(wide.c_str())};
    player->ProcessEvent(fn, &params);
    return true;
}
inline void NetUpdate(SDK::AMP_PlayerState_C* player) {
    if (auto* fn = player->Class->GetFunction("Actor", "ForceNetUpdate")) player->ProcessEvent(fn, nullptr);
}
inline void Tick() {
    auto* world = SDK::UWorld::GetWorld();
    if (!world || !world->NetDriver || world->NetDriver->ServerConnection || !world->GameState ||
        !world->GameState->IsA(SDK::AMP_GameState_C::StaticClass())) return;
    auto* game = static_cast<SDK::AMP_GameState_C*>(world->GameState);
    sendMessage = SDK::ASP_Controller_C::StaticClass()->GetFunction("SP_Controller_C", "MP_HUD-SendPlayerMessage");
    receiveMessage = game->Class->GetFunction("MP_GameState_C", "AllRecievePlayerMessage");
    bool ready = sendMessage && receiveMessage && Install(game);
    const int count = game->PlayerArray.Num();
    if (count < 0 || count > 128) return;
    std::vector<Owned> live;
    int active = 0;
    for (int i = 0; i < count; ++i) {
        auto* base = game->PlayerArray[i];
        if (!base || !base->IsA(SDK::AMP_PlayerState_C::StaticClass())) continue;
        auto* player = static_cast<SDK::AMP_PlayerState_C*>(base);
        if (player->SP_Controller) ready = Install(player->SP_Controller) && ready;
        const auto id = player->SteamID.ToString();
        auto existing = std::find_if(owned.begin(), owned.end(), [&](const Owned& entry) {
            return entry.player == player && entry.index == player->Index && entry.id == id;
        });
        PsoMutePolicy::Record record;
        if (Lookup(id, &record)) {
            ++active;
            Owned entry = existing == owned.end() ? Owned{player, player->Index, id, player->PlayerMuted, player->MuteReason.ToString(), {}} : *existing;
            if (entry.appliedReason != record.reason || player->MuteReason.ToString() != record.reason) {
                if (SetReason(player, record.reason)) entry.appliedReason = record.reason;
            }
            const bool changed = !player->PlayerMuted || existing == owned.end() || existing->appliedReason != entry.appliedReason;
            player->PlayerMuted = true;
            if (changed || existing == owned.end()) NetUpdate(player);
            live.push_back(std::move(entry));
        } else if (existing != owned.end()) {

            if (player->MuteReason.ToString() == existing->appliedReason) SetReason(player, existing->previousReason);
            player->PlayerMuted = existing->previousMuted;
            NetUpdate(player);
        }
    }
    owned.swap(live);
    PsoRelay::Diagnostic("GlobalMute", ready ? "SERVER_CHAT_GUARD_READY" : "CHAT_GUARD_NOT_READY");
    PsoRelay::Diagnostic("GlobalMutePlayers", std::to_string(active));
}
}
