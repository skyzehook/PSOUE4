#pragma once

#include <Windows.h>
#include <cstdint>
#include <charconv>
#include <atomic>
#include <array>
#include <string>
#include <string_view>
#include <sstream>
#include <algorithm>

namespace PsoRankedInvite {
using Handle = std::uint64_t;
struct LobbyCreated {
    std::int32_t result;
    Handle lobby;
};
static_assert(sizeof(LobbyCreated) == 16);

inline Handle lobby = 0, pending = 0;
inline bool inviteWhenReady = false, joining = false, openRequested = false;
inline std::atomic<Handle> requested{};
inline constexpr char PartyKey[] = "pso_ranked_party";
inline constexpr char RolesKey[] = "pso_ranked_roles";
inline constexpr char PlayerKey[] = "pso_ranked_player";
inline Handle publishedLobby = 0;
inline std::string publishedId;
struct LobbyEntered {
    Handle lobby;
    std::uint32_t permissions;
    bool locked;
    std::uint32_t response;
};
static_assert(sizeof(LobbyEntered) == 24);
struct JoinCallback {
    virtual void Run(void* data) {
        if (data) requested.store(*static_cast<const Handle*>(data));
    }
    virtual void Run(void*,bool,Handle) {}
    virtual int Size() { return 16; }
    unsigned char flags = 0;
    int type = 0;
};
inline JoinCallback joinCallback;
inline bool registered = false;

template<class T>
T Steam(const char* name) {
    auto module = GetModuleHandleW(L"steam_api64.dll");
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

inline void Listen(bool active) {
    if (active == registered) return;
    if (active) {
        constexpr int gameLobbyJoinRequested = 333;
        if (auto add = Steam<void(*)(JoinCallback*,int)>("SteamAPI_RegisterCallback")) {
            add(&joinCallback,gameLobbyJoinRequested);
            registered = true;
        }
    } else if (auto remove = Steam<void(*)(JoinCallback*)>("SteamAPI_UnregisterCallback")) {
        remove(&joinCallback);
        registered = false;
        requested.store(0);
    }
}

inline void* Matchmaking() {
    auto api = Steam<void*(*)()>("SteamAPI_SteamMatchmaking_v009");
    return api ? api() : nullptr;
}

inline const char* LobbyData(void* mm, Handle id, const char* key) {
    auto get = Steam<const char*(*)(void*,Handle,const char*)>("SteamAPI_ISteamMatchmaking_GetLobbyData");
    const auto* value = get ? get(mm,id,key) : nullptr;
    return value ? value : "";
}

inline bool SetData(void* mm, Handle id, const char* key, const char* value) {
    auto set = Steam<bool(*)(void*,Handle,const char*,const char*)>("SteamAPI_ISteamMatchmaking_SetLobbyData");
    return set && set(mm,id,key,value);
}

struct Party {
    std::array<Handle,3> players{};
    std::array<int,3> roles{};
    bool owner = false;
};

inline Party Roster() {
    Party view;
    if (!lobby) return view;
    auto* mm = Matchmaking();
    auto count = Steam<int(*)(void*,Handle)>("SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");
    auto member = Steam<Handle(*)(void*,Handle,int)>("SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
    auto owner = Steam<Handle(*)(void*,Handle)>("SteamAPI_ISteamMatchmaking_GetLobbyOwner");
    auto user = Steam<void*(*)()>("SteamAPI_SteamUser_v021");
    auto id = Steam<Handle(*)(void*)>("SteamAPI_ISteamUser_GetSteamID");
    if (!mm || !count || !member || !owner) return view;
    const auto leader = owner(mm,lobby);
    auto* local = user ? user() : nullptr;
    view.owner = local && id && leader && leader == id(local);
    if (!leader) return view;
    view.players[0] = leader;
    int next = 1;
    for (int i = 0, n = count(mm,lobby); i < n && next < 3; ++i) {
        const auto player = member(mm,lobby,i);
        if (player && player != leader) view.players[next++] = player;
    }
    std::array<Handle,3> assigned{};
    std::istringstream roles(LobbyData(mm,lobby,RolesKey));
    roles >> assigned[0] >> assigned[1] >> assigned[2];
    view.roles.fill(-1);
    std::array<bool,3> used{};
    for (int i = 0; i < next; ++i) {
        for (int role = 0; role < 3; ++role) {
            if (!used[role] && view.players[i] == assigned[role]) {
                view.roles[i] = role;
                used[role] = true;
                break;
            }
        }
    }
    for (int i = 0; i < next; ++i) {
        if (view.roles[i] >= 0) continue;
        for (int role = 0; role < 3; ++role) {
            if (!used[role]) {
                view.roles[i] = role;
                used[role] = true;
                break;
            }
        }
    }
    return view;
}

inline bool Assign(Party& view, int row, int role) {
    if (!view.owner || !view.players[row] || role < 0 || role > 2) return false;
    auto* mm = Matchmaking();
    if (!mm) return false;
    auto updated = view;
    for (int i = 0; i < 3; ++i) {
        if (i != row && updated.players[i] && updated.roles[i] == role)
            updated.roles[i] = updated.roles[row];
    }
    updated.roles[row] = role;
    std::array<Handle,3> byRole{};
    for (int i = 0; i < 3; ++i) {
        if (updated.players[i]) byRole[updated.roles[i]] = updated.players[i];
    }
    const auto value = std::to_string(byRole[0]) + " " + std::to_string(byRole[1]) + " " + std::to_string(byRole[2]);
    if (!SetData(mm,lobby,RolesKey,value.c_str())) return false;
    view = updated;
    return true;
}

inline void PublishPlayer(const std::string& id) {
    auto* mm = Matchmaking();
    if (!lobby || !mm || id.size() != 17) return;
    auto set = Steam<void(*)(void*,Handle,const char*,const char*)>("SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
    if (!set) return;
    if (lobby == publishedLobby && id == publishedId) return;
    set(mm,lobby,PlayerKey,id.c_str());
    publishedLobby = lobby;
    publishedId = id;
}

inline Handle MatchPlayer(Handle steam) {
    auto* mm = Matchmaking();
    auto get = Steam<const char*(*)(void*,Handle,Handle,const char*)>("SteamAPI_ISteamMatchmaking_GetLobbyMemberData");
    const auto* value = lobby && mm && get && steam ? get(mm,lobby,steam,PlayerKey) : nullptr;
    const std::string_view text = value ? value : "";
    if (text.size() != 17) return 0;
    Handle id = 0;
    const auto parsed = std::from_chars(text.data(),text.data()+text.size(),id);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size()) return 0;
    return text.front() == '9' || id == steam ? id : 0;
}

inline bool Guest(Handle id) { return id >= 90000000000000000ULL && id < 100000000000000000ULL; }

inline std::wstring Name(Handle player) {
    if (Guest(player)) return L"Guest " + std::to_wstring(player).substr(11);
    auto api = Steam<void*(*)()>("SteamAPI_SteamFriends_v017");
    auto name = Steam<const char*(*)(void*,Handle)>("SteamAPI_ISteamFriends_GetFriendPersonaName");
    auto* friends = api ? api() : nullptr;
    const auto* utf8 = friends && name ? name(friends,player) : nullptr;
    const int size = utf8 ? MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8,-1,nullptr,0) : 0;
    if (size <= 1 || std::string_view(utf8) == "[unknown]") return std::to_wstring(player);
    std::wstring text(size,L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8,-1,text.data(),size);
    text.pop_back();
    return text;
}

inline const wchar_t* Tick(bool clicked, bool menuOpen, bool mainMenu = false) {
    Listen(mainMenu);
    const auto target = requested.exchange(0);
    if (!pending && !clicked && !lobby && !target) return nullptr;
    const auto matchmaking = Steam<void*(*)()>("SteamAPI_SteamMatchmaking_v009");
    const auto utils = Steam<void*(*)()>("SteamAPI_SteamUtils_v010");
    const auto friends = Steam<void*(*)()>("SteamAPI_SteamFriends_v017");
    auto* mm = matchmaking ? matchmaking() : nullptr;
    auto* utility = utils ? utils() : nullptr;
    auto* social = friends ? friends() : nullptr;
    const auto create = Steam<Handle(*)(void*,int,int)>("SteamAPI_ISteamMatchmaking_CreateLobby");
    const auto completed = Steam<bool(*)(void*,Handle,bool*)>("SteamAPI_ISteamUtils_IsAPICallCompleted");
    const auto result = Steam<bool(*)(void*,Handle,void*,int,int,bool*)>("SteamAPI_ISteamUtils_GetAPICallResult");
    const auto leave = Steam<void(*)(void*,Handle)>("SteamAPI_ISteamMatchmaking_LeaveLobby");
    const auto overlay = Steam<bool(*)(void*)>("SteamAPI_ISteamUtils_IsOverlayEnabled");
    const auto invite = Steam<void(*)(void*,Handle)>("SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog");
    if (!mm || !utility || !social || !create || !completed || !result || !leave || !overlay || !invite)
        return clicked ? L"Steam matchmaking is unavailable" : nullptr;

    if (!menuOpen) {
        inviteWhenReady = false;
        if (lobby) {
            leave(mm,lobby);
            lobby = 0;
            publishedLobby = 0;
        }
    }
    if (mainMenu && target && target != lobby && !pending) {
        if (lobby) return L"Close and reopen Ranked to accept another party invite";
        auto join = Steam<Handle(*)(void*,Handle)>("SteamAPI_ISteamMatchmaking_JoinLobby");
        pending = join ? join(mm,target) : 0;
        joining = pending != 0;
        if (!pending) return L"Steam could not join the test party";
    }
    if (clicked && !joining) {
        if (!overlay(utility)) return L"Enable the Steam Overlay to send invites";
        inviteWhenReady = true;
        if (!lobby && !pending) {
            constexpr int privateLobby = 0;
            pending = create(mm,privateLobby,3);
            if (!pending) {
                inviteWhenReady = false;
                return L"Steam could not create the test party";
            }
        }
    }
    if (pending) {
        bool failed = false;
        if (!completed(utility,pending,&failed)) return clicked ? L"Creating a private Steam party..." : nullptr;
        Handle entered = 0;
        const bool wasJoining = joining;
        if (wasJoining) {
            LobbyEntered joined{};
            if (!failed && result(utility,pending,&joined,sizeof(joined),504,&failed) &&
                !failed && joined.response == 1) entered = joined.lobby;
        } else {
            LobbyCreated created{};
            if (!failed && result(utility,pending,&created,sizeof(created),513,&failed) &&
                !failed && created.result == 1) entered = created.lobby;
        }
        pending = 0;
        joining = false;
        const bool tagged = entered && (wasJoining
            ? mainMenu && std::string_view(LobbyData(mm,entered,PartyKey)) == "1"
            : menuOpen && SetData(mm,entered,PartyKey,"1"));
        if (!tagged) {
            if (entered) leave(mm,entered);
            inviteWhenReady = false;
            return menuOpen ? L"Could not open a Ranked test party" : nullptr;
        }
        lobby = entered;
        if (wasJoining) {
            openRequested = true;
            return L"Joined the Ranked test party";
        }
    }
    if (lobby && inviteWhenReady) {
        inviteWhenReady = false;
        invite(social,lobby);
        return L"Choose a friend in the Steam Overlay";
    }
    return nullptr;
}
}
