#pragma once
#include "host_network.hpp"

namespace PsoVds {
    inline constexpr const char* Protocol = "vds-listen-v1";

    inline constexpr const char* MapName3v3 = "MP_3v3_ProspectArena_Day";
    inline constexpr const char* MapName5v5 = "MP_5v5_Template";
    inline constexpr const char* MapName6v6 = "MP_6v6_BedfordPark_Day";
    inline constexpr const char* MapPath6v6 = "/Game/Levels/6v6_BedfordPark/MP_6v6_BedfordPark_Day";
    inline constexpr const char* MapName8v8 = "MP_8v8_SkywallStadium_Day";
    inline constexpr const char* MapPath8v8 = "MP_8v8_SkywallStadium_Day";
    inline constexpr const char* MapName11v11 = "MP_11v11_Template";
    inline constexpr const char* MapPath11v11 = "MP_11v11_Template";
    struct Config {
        bool enabled = false;
        bool allHosts = false;
        bool christmas = false;
        std::string jobKey, creator;
        std::array<std::string,3> rankedRed{}, rankedBlue{};
        bool ranked = false;
        std::string name = "6v6 Direct UDP Test";
        int maximum = 13;
        std::string level = "0";
        std::string mapName = MapName6v6;
        std::string mapPath = MapPath6v6;
        int teamSize = 6;
        int gamePort = PsoNet::FirstGamePort;
        std::string error;
    };
    inline Config Parse(const std::vector<std::string>& args) {
        Config c;
        bool nameSeen = false, maximumSeen = false, mapSeen = false, flagSeen = false, portSeen = false;
        int enginePort = 0;
        for (const auto& arg : args) {
            if (arg == "-pso-vds-host") {
                if (flagSeen) c.error = "duplicate_host_flag";
                c.enabled = flagSeen = true;
            }
            else if (arg.rfind("-pso-job=", 0) == 0) {
                if (!c.jobKey.empty()) c.error = "duplicate_job_key";
                c.jobKey = arg.substr(9);
                if (!PsoNet::ValidKey(c.jobKey)) c.error = "invalid_job_key";
            }
            else if (arg == "-pso-all-hosts") {
                c.allHosts = true;
            }
            else if (arg.rfind("-pso-room-name=", 0) == 0) {
                if (nameSeen) c.error = "duplicate_room_name";
                nameSeen = true; c.name = arg.substr(15);
            }
            else if (arg.rfind("-pso-maxplayers=", 0) == 0) {
                if (maximumSeen) c.error = "duplicate_maxplayers";
                maximumSeen = true; c.maximum = PsoNet::RoomMaximum(arg.substr(16));
                if (c.maximum < 2) c.error = "maxplayers_must_be_2_to_100";
            }
            else if (arg.rfind("-pso-gameport=", 0) == 0) {
                if (portSeen) c.error = "duplicate_game_port";
                portSeen = true;
                const auto value = arg.substr(14);
                const int port = PsoNet::AssignedPort(value);
                if (value.size() != 4 || port < PsoNet::FirstGamePort)
                    c.error = "gameport_must_be_" + std::to_string(PsoNet::FirstGamePort) + "_to_" + std::to_string(PsoNet::LastGamePort);
                else c.gamePort = port;
            }
            else if (arg.rfind("-port=", 0) == 0) {
                enginePort = PsoNet::AssignedPort(arg.substr(6));
                if (!enginePort) c.error = "invalid_engine_port";
            }
            else if (arg.rfind("-pso-map=", 0) == 0) {
                if (mapSeen) c.error = "duplicate_map";
                mapSeen = true;
                const auto value = arg.substr(9);
                if (value == "3v3") {
                    c.level = "5"; c.mapName = MapName3v3; c.mapPath = MapName3v3; c.teamSize = 3;
                }
                else if (value == "5v5") {
                    c.level = "6"; c.mapName = MapName5v5; c.mapPath = MapName5v5; c.teamSize = 5;
                }
                else if (value == "6v6") {
                    c.level = "0"; c.mapName = MapName6v6; c.mapPath = MapPath6v6; c.teamSize = 6;
                }
                else if (value == "8v8") {
                    c.level = "3"; c.mapName = MapName8v8; c.mapPath = MapPath8v8; c.teamSize = 8;
                }
                else if (value == "11v11") {
                    c.level = "4"; c.mapName = MapName11v11; c.mapPath = MapPath11v11; c.teamSize = 11;
                }
                else c.error = "map_must_be_3v3_5v5_6v6_8v8_or_11v11";
            }
            else if (arg.rfind("-pso-", 0) == 0) c.error = "unknown_pso_option";
        }

        if (c.name.empty() || c.name.size() > 96 || c.name.front() == ' ' || c.name.back() == ' ')
            c.error = "invalid_room_name";
        for (unsigned char ch : c.name) if (ch < 32 || ch > 126) c.error = "pilot_room_name_requires_printable_ASCII";
        if (enginePort && enginePort != c.gamePort) c.error = "engine_port_and_pso_gameport_mismatch";
        if (!c.enabled && (nameSeen || maximumSeen || mapSeen || portSeen || c.allHosts || !c.jobKey.empty())) c.error = "missing_pso_vds_host_flag";
        return c;
    }
    inline bool ApplyJobConfig(Config& c, const std::string& json) {
        std::unordered_map<std::string,std::string> f;
        if (!PsoNet::LoginJsonReader(json).Read(f) || f["protocol"] != "dynamic-rooms-v1" ||
            !PsoNet::ValidClaimedSteamId(f["creator"]) || f["port"] != std::to_string(c.gamePort)) return false;
        static constexpr const char* maps[] = {"MP_6v6_BedfordPark_Day", "MP_6v6_ProspectPark_Day",
            "MP_6v6_TrainingAcademy_Day", "MP_8v8_SkywallStadium_Day", "MP_11v11_Template",
            "MP_3v3_ProspectArena_Day", "MP_5v5_Template", "MP_7v7_Template"};
        static constexpr int sizes[] = {6,6,6,8,11,3,5,7};
        if (f["level"].size()!=1 || f["level"][0]<'0' || f["level"][0]>'7') return false;
        const int level=f["level"][0]-'0';
        const std::string path=level==0 ? MapPath6v6 : maps[level];
        const int maximum=PsoNet::RoomMaximum(f["maximum"]);
        if (f["mapname"]!=maps[level] || f["mappath"]!=path || f["teamsize"]!=std::to_string(sizes[level]) || maximum<3 || maximum>45 ||
            f["name"].empty() || f["name"].size()>96) return false;
        c.name=f["name"];c.creator=f["creator"];c.level=f["level"];c.mapName=maps[level];c.mapPath=path;
        if ((!f["christmas"].empty() && f["christmas"] != "0" && f["christmas"] != "1") ||
            (f["christmas"] == "1" && level != 0)) return false;
        c.christmas = f["christmas"] == "1";
        const auto parseTeam = [](const std::string& csv, auto& team) {
            if (csv.size() != 53 || csv[17] != ',' || csv[35] != ',') return false;
            for (std::size_t i = 0; i < team.size(); ++i) {
                team[i] = csv.substr(i * 18,17);
                if (!PsoNet::ValidClaimedSteamId(team[i])) return false;
            }
            return true;
        };
        c.ranked = !f["rankedRed"].empty() || !f["rankedBlue"].empty();
        if (c.ranked && (level != 5 || maximum != 7 || c.christmas ||
            !parseTeam(f["rankedRed"],c.rankedRed) || !parseTeam(f["rankedBlue"],c.rankedBlue))) return false;
        if (c.ranked) {
            std::array<std::string,6> ids{c.rankedRed[0],c.rankedRed[1],c.rankedRed[2],
                c.rankedBlue[0],c.rankedBlue[1],c.rankedBlue[2]};
            std::sort(ids.begin(),ids.end());
            if (std::adjacent_find(ids.begin(),ids.end()) != ids.end()) return false;
        }
        c.maximum=maximum;c.teamSize=sizes[level];c.allHosts=false;return true;
    }
    struct Bootstrap {
        std::string room, ticket, map;
        int port = 0, maximum = 0;
    };
    inline bool Decode(const std::string& body, const Config& config, Bootstrap& out) {
        std::unordered_map<std::string, std::string> f;
        if (!PsoNet::LoginJsonReader(body).Read(f) || f["status"] != "ready" ||
            f["protocol"] != Protocol || f["map"] != config.mapPath || f["name"] != config.name ||
            f["roomid"].rfind("radmin-", 0) != 0 || !PsoNet::ValidKey(f["roomid"].substr(7)) ||
            !PsoNet::ValidKey(f["ticket"])) return false;
        const int port = PsoNet::AssignedPort(f["port"]), maximum = PsoNet::RoomMaximum(f["maximum"]);
        if (port != config.gamePort || maximum != config.maximum || f["map"].empty()) return false;
        out = { f["roomid"], f["ticket"], f["map"], port, maximum };
        return true;
    }
    inline std::string Request(const Config& c, const std::string& key, const std::string& owner) {
        return "{\"apikey\":" + PsoNet::JsonQuote(key) + ",\"steamid\":" + PsoNet::JsonQuote(owner) +
            ",\"region\":\"2\",\"level\":" + PsoNet::JsonQuote(c.level) + ",\"name\":" + PsoNet::JsonQuote(c.name) +
            ",\"password\":\"\",\"maxplayers\":" + PsoNet::JsonQuote(std::to_string(c.maximum)) + ",\"gameport\":" + PsoNet::JsonQuote(std::to_string(c.gamePort)) + "}";
    }
}
