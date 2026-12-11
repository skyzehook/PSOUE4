#pragma once

#include "dynamic_rooms.hpp"
#include "ranked_ledger.hpp"
#include <charconv>

namespace PsoRanked {

inline SteamId ReadSteamId(const std::string& value) {
    if (!PsoLobby::ValidClaimedSteamId(value)) return 0;
    SteamId id = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), id);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() ? id : 0;
}

inline std::vector<SteamId> ReadPlayers(const std::string& csv, std::size_t maximum = 3) {
    std::vector<SteamId> players;
    if (csv.empty() || csv.size() > maximum * 20) return {};
    for (std::size_t first = 0; first < csv.size();) {
        const auto comma = csv.find(',', first);
        const auto player = ReadSteamId(csv.substr(first, comma == std::string::npos ? comma : comma-first));
        if (!player || players.size() == maximum) return {};
        players.push_back(player);
        if (comma == std::string::npos) break;
        first = comma + 1;
        if (first == csv.size()) return {};
    }
    std::sort(players.begin(), players.end());
    if (std::adjacent_find(players.begin(), players.end()) != players.end()) return {};
    return players;
}

class Queue {
    struct Search {
        std::string key;
        std::string lobby;
        std::vector<SteamId> party;
        SteamId leader;
        bool requested;
        double joined, expires;
        Preferences roles;
    };
    struct Allocation {
        Match match;
        std::string password;
        double expires;
        bool recorded = false;
        std::map<SteamId,double> lastSeen;
        std::set<SteamId> departed;
        std::set<SteamId> loggedDepartures;
    };
    std::map<SteamId, Search> searches;
    std::map<std::string, Allocation> matches;
    PsoDynamic::Rooms& rooms;
    std::function<std::string()> random;
    std::function<PsoDynamic::Fields(SteamId)> activeBan;
    std::function<bool(const std::string&,SteamId,const std::string&,long long)> logDeparture;
    std::mt19937 roleRandom{std::random_device{}()};

    static bool Includes(const Match& match, SteamId player) {
        return std::find(match.red.begin(), match.red.end(), player) != match.red.end() ||
               std::find(match.blue.begin(), match.blue.end(), player) != match.blue.end();
    }

    static bool SameParty(const Search& a, const Search& b) {
        return a.leader == b.leader && a.lobby == b.lobby && a.party == b.party;
    }

    bool Ready(const Search& search, double now) const {
        return search.requested && std::all_of(search.party.begin(),search.party.end(),[&](SteamId id) {
            const auto member = searches.find(id);
            return member != searches.end() && member->second.expires > now && SameParty(member->second,search) &&
                (!activeBan || activeBan(id).empty());
        });
    }

    std::size_t SearchingPlayers(double now) const {
        std::size_t count = 0;
        for (const auto& [id,search] : searches)
            if (id == search.leader && Ready(search,now)) count += search.party.size();
        return count;
    }

    std::vector<Party> ReadyParties(double now) const {
        std::vector<const Search*> ready;
        for (const auto& [id, search] : searches) {
            if (id == search.leader && Ready(search,now)) ready.push_back(&search);
        }
        std::stable_sort(ready.begin(), ready.end(), [](const Search* a, const Search* b) {
            return a->joined < b->joined;
        });
        std::vector<Party> queue;
        for (const auto* search : ready) queue.push_back({search->party});
        return queue;
    }

public:
    Queue(PsoDynamic::Rooms& manager, std::function<std::string()> generate,
          decltype(activeBan) ban = {}, decltype(logDeparture) departure = {})
        : rooms(manager), random(std::move(generate)), activeBan(std::move(ban)), logDeparture(std::move(departure)) {}

    void Tick(double now) {
        std::erase_if(searches, [now](const auto& entry) { return entry.second.expires <= now; });
        std::erase_if(matches, [&](const auto& entry) {
            return entry.second.expires <= now || rooms.Result(entry.first).code >= 400;
        });
        if (const auto selected = SelectMatch(ReadyParties(now))) {
            const auto captain = selected->red.front();
            const auto password = random();
            if (!PsoLobby::ValidKey(password)) return;
            const auto created = rooms.Create(PsoDynamic::Json({
                {"apikey", searches.at(captain).key}, {"steamid", std::to_string(captain)},
                {"name", "Ranked 3v3"}, {"region", "2"}, {"level", "5"},
                {"maxplayers", "6"}, {"password", password}
            }), now, true);
            if (created.code != 202) return;
            const auto assign = [&](const Team& team) {
                Preferences preferred{};
                for (std::size_t i = 0; i < team.size(); ++i) {
                    const auto& owner = searches.at(searches.at(team[i]).leader);
                    const auto member = std::lower_bound(owner.party.begin(),owner.party.end(),team[i]);
                    preferred[i] = owner.roles[std::distance(owner.party.begin(),member)];
                }
                return AssignPositions(team, preferred, roleRandom);
            };
            Match positioned{assign(selected->red), assign(selected->blue)};
            const auto csv = [](const Team& team) {
                return std::to_string(team[0])+","+std::to_string(team[1])+","+std::to_string(team[2]);
            };
            rooms.SetRankedTeams(created.token,csv(positioned.red),csv(positioned.blue));
            matches.emplace(created.token, Allocation{positioned, password, now + 3600});
            std::erase_if(searches, [&](const auto& entry) { return Includes(*selected, entry.first); });
        }
    }

    PsoLobby::Reply Poll(const PsoDynamic::Fields& fields, double now, bool cancel) {
        const auto id = ReadSteamId(fields.at("steamid"));
        if (!id) return {400, "{}"};
        if (cancel) {
            searches.erase(id);
            return {200, "{\"state\":\"idle\"}"};
        }
        if (activeBan) {
            auto ban = activeBan(id);
            if (!ban.empty()) {
                searches.erase(id);
                return {200, PsoDynamic::Json(ban)};
            }
        }
        const auto mode = fields.find("mode");
        if (mode != fields.end() && mode->second == "status")
            return {200, "{\"state\":\"idle\"}"};
        for (const auto& [token, allocation] : matches) {
            if (allocation.recorded || !Includes(allocation.match, id)) continue;
            if (allocation.departed.contains(id)) continue;
            if (allocation.lastSeen.contains(id))
                return {200, PsoDynamic::Json({{"state","starting"},{"searching",std::to_string(SearchingPlayers(now))}})};
            const auto room = rooms.ReadyRoom(token);
            const auto& red = allocation.match.red;
            const bool onRed = std::find(red.begin(), red.end(), id) != red.end();
            const auto& team = onRed ? red : allocation.match.blue;
            const auto role = std::distance(team.begin(), std::find(team.begin(), team.end(), id));
            return {200, PsoDynamic::Json({
                {"state", room.empty() ? "starting" : "ready"}, {"roomid", room},
                {"password", room.empty() ? "" : allocation.password},
                {"team", onRed ? "red" : "blue"}, {"position", std::string(RoleNames[role])},
                {"searching", std::to_string(SearchingPlayers(now))}
            })};
        }
        const auto partyField = fields.find("party");
        const auto party = partyField == fields.end() || partyField->second.empty()
            ? std::vector<SteamId>{id} : ReadPlayers(partyField->second);
        const auto key = fields.find("apikey");
        if (!std::binary_search(party.begin(), party.end(), id) || key == fields.end() ||
            !PsoLobby::ValidKey(key->second)) return {400, "{\"error\":\"invalid_ranked_search\"}"};

        const auto ownerField = fields.find("leader");
        const auto leader = ownerField == fields.end() && party.size() == 1 ? id
            : ownerField == fields.end() ? 0 : ReadSteamId(ownerField->second);
        const bool following = mode != fields.end() && mode->second == "follow";
        const auto lobbyField = fields.find("lobby");
        const auto lobby = lobbyField == fields.end() ? std::string{} : lobbyField->second;
        if ((mode != fields.end() && mode->second != "start" && !following) ||
            !leader || !std::binary_search(party.begin(),party.end(),leader) || following == (id == leader) ||
            (party.size() > 1 && lobby.empty()) || lobby.size() > 20 ||
            lobby.find_first_not_of("0123456789") != std::string::npos)
            return {400, "{\"error\":\"invalid_ranked_party_owner\"}"};
        if (activeBan && std::any_of(party.begin(),party.end(),[&](SteamId player) {
                return player != id && !activeBan(player).empty();
            })) {
            searches.erase(id);
            return {200, "{\"state\":\"party_banned\"}"};
        }

        Preferences preferred{-1,-1,-1};
        if (!following && !lobby.empty()) {
            const auto positions = fields.find("partyroles");
            if (positions == fields.end() || positions->second.size() != party.size() ||
                positions->second.find_first_not_of("012") != std::string::npos)
                return {400, "{\"error\":\"invalid_ranked_position\"}"};
            for (std::size_t i = 0; i < party.size(); ++i) preferred[i] = positions->second[i]-'0';
        } else if (const auto role = fields.find("position"); role != fields.end() && !role->second.empty()) {
            const auto found = std::find(RoleNames.begin(), RoleNames.end(), role->second);
            if (found == RoleNames.end()) return {400, "{\"error\":\"invalid_ranked_position\"}"};
            preferred[0] = static_cast<int>(std::distance(RoleNames.begin(), found));
        }
        const auto previous = searches.find(id);
        Search search{key->second,lobby,party,leader,!following,now,now+15,preferred};
        if (previous != searches.end() && previous->second.expires > now &&
            previous->second.requested == search.requested && SameParty(previous->second,search))
            search.joined = previous->second.joined;
        const auto entry = searches.insert_or_assign(id,std::move(search)).first;
        const auto owner = searches.find(leader);
        const bool queued = owner != searches.end() && owner->second.expires > now &&
            owner->second.requested && SameParty(owner->second,entry->second);
        const auto state = !queued ? "party_idle" : Ready(owner->second,now) ? "searching" : "party_waiting";
        return {200, PsoDynamic::Json({{"state",state},{"searching",std::to_string(SearchingPlayers(now))}})};
    }

    void ObserveAdmission(const std::string& token, const std::string& player, double now) {
        const auto id = ReadSteamId(player);
        auto match = matches.find(token);
        if (match != matches.end() && Includes(match->second.match,id))
            match->second.lastSeen.try_emplace(id,now);
    }

    void ObserveHeartbeat(const PsoDynamic::Fields& fields, double now) {
        auto match = matches.find(fields.at("key"));
        if (match == matches.end() || fields.at("roomid").empty() ||
            rooms.ReadyRoom(match->first) != fields.at("roomid")) return;
        auto& allocation = match->second;
        const auto events = fields.find("rankeddepartures");
        if (logDeparture && events != fields.end()) {
            PsoDynamic::Fields times, names;
            const auto reportNames = fields.find("departurenames");
            if (reportNames != fields.end()) PsoLobby::LoginJsonReader(reportNames->second).Read(names);
            if (PsoLobby::LoginJsonReader(events->second).Read(times)) for (const auto& [steamid,stamp] : times) {
                const auto id = ReadSteamId(steamid);
                if (!Includes(allocation.match,id) || allocation.loggedDepartures.contains(id)) continue;
                long long when = 0;
                const auto parsed = std::from_chars(stamp.data(),stamp.data()+stamp.size(),when);
                if (parsed.ec == std::errc{} && parsed.ptr == stamp.data()+stamp.size() && when > 0 &&
                    logDeparture(fields.at("roomid"),id,names[steamid],when)) allocation.loggedDepartures.insert(id);
            }
        }
        const auto ended = fields.find("matchended");
        if (allocation.recorded || (ended != fields.end() && ended->second == "1")) return;
        const auto roster = "," + fields.at("roster") + ",";
        const auto update = [&](const Team& team) {
            for (auto id : team) {
                if (allocation.departed.contains(id)) continue;
                if (roster.find("," + std::to_string(id) + ",") != std::string::npos) {
                    allocation.lastSeen[id] = now;
                } else if (const auto previous = allocation.lastSeen.find(id);
                           previous != allocation.lastSeen.end() && now-previous->second >= 6) {
                    allocation.departed.insert(id);
                }
            }
        };
        update(allocation.match.red);
        update(allocation.match.blue);
    }

    bool MayJoin(const std::string& room, const std::string& steamId) const {
        for (const auto& [token, allocation] : matches) {
            if (!room.empty() && rooms.ReadyRoom(token) == room)
                return !allocation.recorded && Includes(allocation.match, ReadSteamId(steamId)) &&
                       !allocation.departed.contains(ReadSteamId(steamId)) &&
                       (!activeBan || activeBan(ReadSteamId(steamId)).empty());
        }
        return true;
    }

    const char* Record(const PsoDynamic::Fields& fields, Ledger& ledger, double now) {
        const auto token = fields.find("key");
        if (token == fields.end()) return "unknown_match";
        auto match = matches.find(token->second);
        if (match == matches.end() || fields.at("roomid").empty() ||
            rooms.ReadyRoom(token->second) != fields.at("roomid")) return "unknown_match";
        if (match->second.recorded) return "saved";
        auto expectedRed = match->second.match.red, expectedBlue = match->second.match.blue;
        std::sort(expectedRed.begin(), expectedRed.end());
        std::sort(expectedBlue.begin(), expectedBlue.end());
        const auto red = ReadPlayers(fields.at("redteam")), blue = ReadPlayers(fields.at("blueteam"));
        if (!std::equal(red.begin(), red.end(), expectedRed.begin(), expectedRed.end()) ||
            !std::equal(blue.begin(), blue.end(), expectedBlue.begin(), expectedBlue.end())) return "roster_mismatch";
        const auto goals = [&](const char* key) {
            const auto& value = fields.at(key);
            int count = -1;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), count);
            return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && count >= 0 && count <= 999
                ? count : -1;
        };
        const auto redGoals = goals("redgoals"), blueGoals = goals("bluegoals");
        if (redGoals < 0 || blueGoals < 0) return "invalid_score";
        const auto reported = fields.find("finishers");
        if (reported == fields.end()) return "finishers_missing";
        const auto& lineup = match->second.match;
        const auto finishers = ReadPlayers(reported->second,lineup.red.size()+lineup.blue.size());
        if ((!reported->second.empty() && finishers.empty()) ||
            !std::all_of(finishers.begin(),finishers.end(),[&](SteamId id) { return Includes(lineup,id); }))
            return "invalid_finishers";
        unsigned winnerMask = 0;
        for (std::size_t i = 0; i < lineup.red.size(); ++i) {
            if (std::binary_search(finishers.begin(),finishers.end(),lineup.red[i])) winnerMask |= 1u << i;
            if (std::binary_search(finishers.begin(),finishers.end(),lineup.blue[i])) winnerMask |= 1u << (i+lineup.red.size());
        }
        int forfeitWinner = 0;
        if (const auto forfeit = fields.find("forfeitwinner"); forfeit != fields.end()) {
            if (forfeit->second != "1" && forfeit->second != "2") return "invalid_forfeit";
            forfeitWinner = forfeit->second[0] - '0';
            const bool redPresent = (winnerMask & ((1u << lineup.red.size())-1)) != 0;
            const bool bluePresent = (winnerMask >> lineup.red.size()) != 0;
            if (redPresent == bluePresent || forfeitWinner != (redPresent ? 1 : 2))
                return "invalid_forfeit";
        }
        if (!ledger.Record(token->second,lineup,redGoals,blueGoals,winnerMask,forfeitWinner)) return "storage_failed";
        match->second.recorded = true;
        rooms.CloseRankedAfterResult(token->second,now);
        return "saved";
    }
};

}
