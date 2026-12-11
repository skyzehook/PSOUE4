#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string_view>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace PsoRanked {

using SteamId = std::uint64_t;
using Team = std::array<SteamId, 3>;

struct Match {
    Team red{}, blue{};
};

struct Party {
    std::vector<SteamId> players;
};

inline std::optional<Match> SelectMatch(const std::vector<Party>& queue) {
    struct Selection {
        std::vector<std::size_t> red, blue;
    };
    std::array<std::array<std::optional<Selection>, 4>, 4> choices;
    choices[0][0].emplace();
    std::set<SteamId> accepted;

    for (std::size_t i = 0; i < queue.size(); ++i) {
        const auto count = queue[i].players.size();
        if (!count || count > 3) continue;
        const std::set<SteamId> members(queue[i].players.begin(), queue[i].players.end());
        if (members.size() != count || members.contains(0) ||
            std::any_of(members.begin(), members.end(), [&](SteamId id) { return accepted.contains(id); })) continue;
        accepted.insert(members.begin(), members.end());
        for (int red = 3; red >= 0; --red) {
            for (int blue = 3; blue >= 0; --blue) {
                if (!choices[red][blue]) continue;
                if (red + count <= 3 && !choices[red + count][blue]) {
                    auto next = *choices[red][blue];
                    next.red.push_back(i);
                    choices[red + count][blue] = std::move(next);
                }
                if (blue + count <= 3 && !choices[red][blue + count]) {
                    auto next = *choices[red][blue];
                    next.blue.push_back(i);
                    choices[red][blue + count] = std::move(next);
                }
            }
        }
        if (const auto& selection = choices[3][3]) {
            Match match;
            const auto fill = [&](Team& team, const auto& parties) {
                auto out = team.begin();
                for (auto index : parties)
                    out = std::copy(queue[index].players.begin(), queue[index].players.end(), out);
            };
            fill(match.red, selection->red);
            fill(match.blue, selection->blue);
            return match;
        }
    }
    return std::nullopt;
}

inline constexpr std::array<std::string_view, 3> RoleNames{"LM", "RM", "GK"};
using Preferences = std::array<int, 3>;

template<class Random>
Team AssignPositions(const Team& players, const Preferences& preferred, Random& random) {
    std::array<int, 3> order{0, 1, 2};
    std::array<Team, 6> best{};
    int count = 0, bestScore = -1;
    do {
        int score = 0;
        for (int role = 0; role < 3; ++role) score += preferred[order[role]] == role;
        if (score < bestScore) continue;
        if (score > bestScore) {
            bestScore = score;
            count = 0;
        }
        best[count++] = {players[order[0]], players[order[1]], players[order[2]]};
    } while (std::next_permutation(order.begin(), order.end()));
    return best[std::uniform_int_distribution<int>(0, count - 1)(random)];
}

struct Standing {
    SteamId player;
    std::int64_t score;
    std::size_t rank = 0;
};

class Season {
    std::map<SteamId, std::int64_t> scores;
    std::unordered_set<std::string> recorded;
public:

    static constexpr unsigned AllPlayers = 0x3f;

    bool ApplyResult(const std::string& matchId, const Match& match, int redGoals, int blueGoals,
                     int drawPoints = 0, unsigned winnerMask = AllPlayers, int forfeitWinner = 0) {
        if (matchId.empty() || redGoals < 0 || blueGoals < 0 || winnerMask > AllPlayers ||
            forfeitWinner < 0 || forfeitWinner > 2 || recorded.contains(matchId)) return false;
        std::set<SteamId> roster(match.red.begin(), match.red.end());
        roster.insert(match.blue.begin(), match.blue.end());
        if (roster.size() != 6 || roster.contains(0)) return false;

        const int winner = forfeitWinner ? forfeitWinner : (redGoals == blueGoals ? 0 : redGoals > blueGoals ? 1 : 2);
        const auto delta = [drawPoints,winner](int team) {
            if (!winner) return drawPoints;
            return team == winner ? 25 : -15;
        };
        recorded.insert(matchId);
        const auto update = [&](const Team& team, int points, unsigned eligible) {
            for (std::size_t i = 0; i < team.size(); ++i) {
                if (points > 0 && !(eligible & (1u << i))) continue;
                const auto player = team[i];
                scores[player] = std::max<std::int64_t>(0, scores[player] + points);
            }
        };
        update(match.red, delta(1), winnerMask);
        update(match.blue, delta(2), winnerMask >> match.red.size());
        return true;
    }

    std::vector<Standing> Standings() const {
        std::vector<Standing> rows;
        for (const auto& [player, score] : scores) rows.push_back({player, score});
        std::sort(rows.begin(), rows.end(), [](const Standing& a, const Standing& b) {
            return a.score != b.score ? a.score > b.score : a.player < b.player;
        });
        for (std::size_t i = 0; i < rows.size(); ++i)
            rows[i].rank = i + 1;
        return rows;
    }
};

}
