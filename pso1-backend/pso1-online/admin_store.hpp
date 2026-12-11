#pragma once
#include "lobby_registry.hpp"
#include <filesystem>
#include <fstream>
#include <ctime>
#include <system_error>
namespace PsoAdmin {
    inline bool ValidRoom(const std::string& id) {
        return id.rfind("radmin-", 0) == 0 && PsoLobby::ValidKey(id.substr(7));
    }
    inline bool ValidCommand(const std::string& action, const std::string& target) {
        if (action == "start" || action == "reset" || action == "bench_all") return target.empty();
        if (action == "kick" || action == "ban" || action == "spectate") return PsoLobby::ValidClaimedSteamId(target);
        if (action == "autostart_on" || action == "autostart_off" || action == "singlekeeper_on" ||
            action == "singlekeeper_off" || action == "firstperson_on" || action == "firstperson_off" ||
            action == "captains_on" || action == "captains_off" || action == "coaches_on" || action == "coaches_off") return target.empty();
        return false;
    }
    class Store {
        std::filesystem::path directory;
        std::function<long long()> clock;
        static std::string Read(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);if (!in)return {};
            std::string text(16385, '\0');in.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<size_t>(in.gcount()));return text.size() <= 16384 ? text : std::string{};
        }
        static bool WriteAtomic(const std::filesystem::path& path, const std::string& data, bool durable = true) {
            auto temporary = path;temporary += ".backend-tmp";
            { std::ofstream out(temporary, std::ios::binary | std::ios::trunc);if (!out)return false;out << data;if (!out)return false; }

#ifdef _WIN32
            const DWORD flags = MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0);
            if (!MoveFileExW(temporary.c_str(), path.c_str(), flags))return false;
#else
            std::error_code error;std::filesystem::rename(temporary, path, error);if (error)return false;
#endif
            return true;
        }
    public:
        explicit Store(std::filesystem::path folder = "C:/PSO-Backend/admin-private",
            std::function<long long()> now = [] {return static_cast<long long>(std::time(nullptr));})
            :directory(std::move(folder)), clock(std::move(now)) {
        }
        void Queue(const std::string& room,const std::string& command) {
            if(!ValidRoom(room))return;
            auto path=directory/("cmd-"+room+".json");
            std::unordered_map<std::string,std::string> old;
            if(PsoLobby::LoginJsonReader(Read(path)).Read(old)){
                try{if(std::stoll(old["expires"])>clock())return;}catch(...){}
            }
            WriteAtomic(path,command);
        }
        std::string Poll(const std::string& room, const std::string& ack, const std::string& result, const std::string& snapshot) {
            if (!ValidRoom(room))return {};
            std::error_code error;
            if (!std::filesystem::is_directory(directory, error))return {};
            if (snapshot.empty()) {
                for (const auto* prefix : { "room-","cmd-","ack-" })std::filesystem::remove(directory / (std::string(prefix) + room + ".json"), error);
                return {};
            }
            std::unordered_map<std::string, std::string> info;
            if (!PsoLobby::LoginJsonReader(snapshot).Read(info) || info["id"] != room)return {};

            const auto now = clock();
            auto live = snapshot;live.pop_back();live += ",\"expires\":" + PsoLobby::JsonQuote(std::to_string(now + 45)) + "}";
            if (!WriteAtomic(directory / ("room-" + room + ".json"), live, false))return {};
            const auto commandPath = directory / ("cmd-" + room + ".json");
            const auto text = Read(commandPath);
            std::unordered_map<std::string, std::string> cmd;
            if (text.empty() || !PsoLobby::LoginJsonReader(text).Read(cmd) || cmd["room"] != room ||
                !PsoLobby::ValidKey(cmd["id"]) || !ValidCommand(cmd["action"], cmd["target"]))return {};
            long long expires = 0;
            try { size_t used = 0;expires = std::stoll(cmd["expires"], &used);if (used != cmd["expires"].size())return {}; }
            catch (...) { return {}; }
            if (expires <= now || expires > now + 60) { std::filesystem::remove(commandPath, error);return {}; }
            if (ack == cmd["id"] && !result.empty() && result.size() <= 64 &&
                result.find_first_not_of("abcdefghijklmnopqrstuvwxyz_0123456789") == std::string::npos) {
                const auto receipt = "{\"id\":" + PsoLobby::JsonQuote(ack) + ",\"result\":" + PsoLobby::JsonQuote(result) +
                    ",\"action\":" + PsoLobby::JsonQuote(cmd["action"]) + ",\"time\":" + PsoLobby::JsonQuote(std::to_string(now)) + "}";
                if (WriteAtomic(directory / ("ack-" + room + ".json"), receipt))std::filesystem::remove(commandPath, error);
                return {};
            }
            return text;
        }
    };
}
