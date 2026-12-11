#pragma once
#include "host_network.hpp"

namespace PsoVds {
    inline constexpr const char* Protocol = "vds-listen-v1";

    inline constexpr const char* MapName6v6 = "MP_6v6_BedfordPark_Day";
    inline constexpr const char* MapPath6v6 = "/Game/Levels/6v6_BedfordPark/MP_6v6_BedfordPark_Day";
    inline constexpr const char* MapName8v8 = "MP_8v8_SkywallStadium_Day";
    inline constexpr const char* MapPath8v8 = "MP_8v8_SkywallStadium_Day";
    inline constexpr const char* MapName11v11 = "MP_11v11_Template";
    inline constexpr const char* MapPath11v11 = "MP_11v11_Template";
    struct Config {
        bool enabled = false;
        bool extraPosition = false;
        std::string name = "11v11 VDS Ping Testi";
        int maximum = 100;
        std::string level = "4";
        std::string mapName = MapName11v11;
        std::string mapPath = MapPath11v11;
        int teamSize = 11;
        std::string error;
    };
    inline Config Parse(const std::vector<std::string>& args) {
        Config c;
        bool nameSeen = false, maximumSeen = false, mapSeen = false, flagSeen = false;
        for (const auto& arg : args) {
            if (arg == "-pso-vds-host") {
                if (flagSeen) c.error = "duplicate_host_flag";
                c.enabled = flagSeen = true;
            }
            else if (arg == "-pso-as-position") {
                if (c.extraPosition) c.error = "duplicate_as_position_flag";
                c.extraPosition = true;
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
            else if (arg.rfind("-pso-map=", 0) == 0) {
                if (mapSeen) c.error = "duplicate_map";
                mapSeen = true;
                const auto value = arg.substr(9);
                if (value == "6v6") {
                    c.level = "0"; c.mapName = MapName6v6; c.mapPath = MapPath6v6; c.teamSize = 6;
                }
                else if (value == "8v8") {
                    c.level = "3"; c.mapName = MapName8v8; c.mapPath = MapPath8v8; c.teamSize = 8;
                }
                else if (value == "11v11") {
                    c.level = "4"; c.mapName = MapName11v11; c.mapPath = MapPath11v11; c.teamSize = 11;
                }
                else c.error = "map_must_be_6v6_8v8_or_11v11";
            }
            else if (arg.rfind("-pso-", 0) == 0) c.error = "unknown_pso_option";
        }

        if (c.name.empty() || c.name.size() > 96 || c.name.front() == ' ' || c.name.back() == ' ')
            c.error = "invalid_room_name";
        for (unsigned char ch : c.name) if (ch < 32 || ch > 126) c.error = "pilot_room_name_requires_printable_ASCII";
        if (!c.enabled && (nameSeen || maximumSeen || mapSeen || c.extraPosition)) c.error = "missing_pso_vds_host_flag";
        return c;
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
        if (port < PsoNet::FirstGamePort || maximum != config.maximum || f["map"].empty()) return false;
        out = { f["roomid"], f["ticket"], f["map"], port, maximum };
        return true;
    }
    inline std::string Request(const Config& c, const std::string& key, const std::string& owner) {
        return "{\"apikey\":" + PsoNet::JsonQuote(key) + ",\"steamid\":" + PsoNet::JsonQuote(owner) +
            ",\"region\":\"2\",\"level\":" + PsoNet::JsonQuote(c.level) + ",\"name\":" + PsoNet::JsonQuote(c.name) +
            ",\"password\":\"\",\"maxplayers\":" + PsoNet::JsonQuote(std::to_string(c.maximum)) + "}";
    }
}
