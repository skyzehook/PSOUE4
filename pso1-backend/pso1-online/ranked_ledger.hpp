#pragma once

#include "ranked_season.hpp"
#include <Windows.h>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace PsoRanked {

class Ledger {
    std::filesystem::path path;
    Season season;
    std::string journal;
    bool available = false;

    static bool ValidMatchId(const std::string& id) {
        return !id.empty() && id.size() <= 96 &&
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == std::string::npos;
    }

public:
    explicit Ledger(std::filesystem::path file) : path(std::move(file)) {
        std::error_code error;
        const bool exists = std::filesystem::exists(path, error);
        if (error) return;
        if (!exists) {
            available = true;
            return;
        }
        std::ifstream input(path, std::ios::binary);
        if (!input) return;
        for (std::string line; std::getline(input, line);) {
            std::istringstream fields(line);
            std::string id, extra;
            Match match;
            int red = -1, blue = -1;
            if (!(fields >> id >> red >> blue) || !ValidMatchId(id)) return;
            for (auto& player : match.red) if (!(fields >> player)) return;
            for (auto& player : match.blue) if (!(fields >> player)) return;

            int drawPoints = 10;
            unsigned winnerMask = Season::AllPlayers;
            int forfeitWinner = 0;
            if (fields >> extra && (extra == "forfeit=1" || extra == "forfeit=2")) {
                forfeitWinner = extra.back() - '0';
                if (!(fields >> extra)) extra.clear();
            }
            if (!extra.empty()) {
                if (extra == "draw0" && red == blue && !forfeitWinner) {
                    drawPoints = 0;
                } else if (extra.starts_with("winmask=") && (red != blue || forfeitWinner)) {
                    const auto* last = extra.data() + extra.size();
                    const auto parsed = std::from_chars(extra.data() + 8,last,winnerMask);
                    if (parsed.ec != std::errc{} || parsed.ptr != last || winnerMask > Season::AllPlayers) return;
                } else return;
                if (fields >> extra) return;
            }
            if (!season.ApplyResult(id, match, red, blue, drawPoints, winnerMask, forfeitWinner)) return;
            journal += line + '\n';
        }
        available = input.eof() && !input.bad();
    }

    bool Available() const { return available; }

    bool Record(const std::string& id, const Match& match, int red, int blue,
                unsigned winnerMask = Season::AllPlayers, int forfeitWinner = 0) {
        if (!available || !ValidMatchId(id)) return false;
        auto updated = season;
        if (!updated.ApplyResult(id, match, red, blue, 0, winnerMask, forfeitWinner)) return false;
        std::ostringstream line;
        line << id << ' ' << red << ' ' << blue;
        for (auto player : match.red) line << ' ' << player;
        for (auto player : match.blue) line << ' ' << player;
        if (forfeitWinner) line << " forfeit=" << forfeitWinner;
        if (red == blue && !forfeitWinner) line << " draw0";
        else if (winnerMask != Season::AllPlayers) line << " winmask=" << winnerMask;
        line << '\n';
        auto next = journal + line.str();

        std::error_code error;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
        if (error) return false;
        auto temporary = path;
        temporary += L".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output << next;
        output.close();
        if (!output || !MoveFileExW(temporary.c_str(), path.c_str(),
                                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
        season = std::move(updated);
        journal = std::move(next);
        return true;
    }

    std::vector<Standing> Standings() const { return season.Standings(); }
};

}
