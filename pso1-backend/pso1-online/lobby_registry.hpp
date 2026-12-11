#pragma once
#include <algorithm>
#include <chrono>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <functional>
#include <vector>

namespace PsoLobby {
    inline constexpr int FirstDirectGamePort = 7777;
    inline constexpr int LastDirectGamePort = 7800;
    inline constexpr int DirectRoomSlots = LastDirectGamePort - FirstDirectGamePort + 1;

    class LoginJsonReader {
        const std::string& input;
        size_t position = 0;
        void Space() {
            while (position < input.size() && (input[position] == ' ' ||
                input[position] == '\t' || input[position] == '\r' || input[position] == '\n'))
                ++position;
        }
        bool Take(char c) {
            Space();
            if (position >= input.size() || input[position] != c) return false;
            ++position; return true;
        }
        bool Hex4(uint32_t& value) {
            value = 0;
            for (int n = 0; n < 4; ++n) {
                if (position >= input.size()) return false;
                unsigned char c = static_cast<unsigned char>(input[position++]);
                unsigned int digit;
                if (c >= '0' && c <= '9') digit = c - '0';
                else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
                else return false;
                value = (value << 4) | digit;
            }
            return true;
        }
        static void Utf8(std::string& out, uint32_t code) {
            if (code <= 0x7f) out.push_back(static_cast<char>(code));
            else if (code <= 0x7ff) {
                out.push_back(static_cast<char>(0xc0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 63)));
            }
            else if (code <= 0xffff) {
                out.push_back(static_cast<char>(0xe0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 63)));
                out.push_back(static_cast<char>(0x80 | (code & 63)));
            }
            else {
                out.push_back(static_cast<char>(0xf0 | (code >> 18)));
                out.push_back(static_cast<char>(0x80 | ((code >> 12) & 63)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 63)));
                out.push_back(static_cast<char>(0x80 | (code & 63)));
            }
        }
        bool String(std::string& out) {
            if (!Take('"')) return false;
            out.clear();
            while (position < input.size()) {
                unsigned char c = static_cast<unsigned char>(input[position++]);
                if (c == '"') return true;
                if (c < 0x20) return false;
                if (c != '\\') { out.push_back(static_cast<char>(c)); continue; }
                if (position >= input.size()) return false;
                c = static_cast<unsigned char>(input[position++]);
                switch (c) {
                case '"': case '\\': case '/': out.push_back(static_cast<char>(c)); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t code;
                    if (!Hex4(code)) return false;
                    if (code >= 0xd800 && code <= 0xdbff) {
                        if (position + 2 > input.size() || input[position] != '\\' ||
                            input[position + 1] != 'u') return false;
                        position += 2;
                        uint32_t low;
                        if (!Hex4(low) || low < 0xdc00 || low > 0xdfff) return false;
                        code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                    }
                    else if (code >= 0xdc00 && code <= 0xdfff) return false;
                    Utf8(out, code); break;
                }
                default: return false;
                }
            }
            return false;
        }
    public:
        explicit LoginJsonReader(const std::string& text) : input(text) {}
        bool Read(std::unordered_map<std::string, std::string>& fields) {
            fields.clear();
            if (!Take('{')) return false;
            Space();
            if (position < input.size() && input[position] == '}') ++position;
            else for (;;) {
                std::string key, value;
                if (!String(key) || !Take(':') || !String(value)) return false;
                if (!fields.emplace(key, value).second || fields.size() > 32) return false;
                Space();
                if (position < input.size() && input[position] == '}') { ++position; break; }
                if (!Take(',')) return false;
            }
            Space(); return position == input.size();
        }
    };

    inline std::string JsonQuote(const std::string& text) {
        static constexpr char hex[] = "0123456789abcdef";
        std::string out = "\"";
        for (unsigned char c : text) {
            if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(static_cast<char>(c)); }
            else if (c < 0x20) {
                out += "\\u00"; out.push_back(hex[c >> 4]); out.push_back(hex[c & 15]);
            }
            else out.push_back(static_cast<char>(c));
        }
        return out + "\"";
    }

    inline bool ValidClaimedSteamId(const std::string& id) {
        if (id.size() != 17) return false;
        for (unsigned char c : id) if (c < '0' || c > '9') return false;
        return true;
    }

    struct Reply { int code; std::string body; };
    inline bool ValidKey(const std::string& key) {
        if (key.size() != 36) return false;
        for (size_t i = 0; i < key.size(); ++i) {
            const char c = key[i];
            if (i == 8 || i == 13 || i == 18 || i == 23) {
                if (c != '-') return false;
            }
            else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return key != "00000000-0000-0000-0000-000000000000";
    }
    inline bool ValidAddress(const std::string& s) {
        if (s != "127.0.0.1") return false;
        size_t pos = 0;
        for (int part = 0; part < 4; ++part) {
            const auto end = part == 3 ? s.size() : s.find('.', pos);
            if (end == std::string::npos || end == pos || end - pos > 3) return false;
            if (end - pos > 1 && s[pos] == '0') return false;
            int n = 0;
            for (size_t i = pos; i < end; ++i) {
                if (s[i] < '0' || s[i] > '9') return false;
                n = n * 10 + s[i] - '0';
            }
            if (n > 255) return false;
            pos = end + 1;
        }
        return true;
    }
    inline bool ValidDirectAddress(const std::string& s) {
        if (s.empty() || s.size() > 15 || s.rfind("127.", 0) == 0 || s.rfind("0.", 0) == 0) return false;
        size_t pos = 0;
        for (int part = 0; part < 4; ++part) {
            const auto end = part == 3 ? s.size() : s.find('.', pos);
            if (end == std::string::npos || end == pos || end - pos > 3) return false;
            if (end - pos > 1 && s[pos] == '0') return false;
            int n = 0;
            for (size_t i = pos; i < end; ++i) {
                if (s[i] < '0' || s[i] > '9') return false;
                n = n * 10 + s[i] - '0';
            }
            if (n > 255) return false;
            pos = end + 1;
        }
        const int first = std::stoi(s.substr(0, s.find('.')));
        return first < 224;
    }
    inline bool ValidName(const std::string& s) {
        if (s.empty() || s.size() > 96 || s.front() == ' ' || s.back() == ' ') return false;

        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i++]);
            if (c < 32 || c == 127) return false;
            if (c < 128) continue;
            unsigned code; int extra; unsigned minimum;
            if (c >= 0xc2 && c <= 0xdf) { code = c & 31; extra = 1; minimum = 0x80; }
            else if (c >= 0xe0 && c <= 0xef) { code = c & 15; extra = 2; minimum = 0x800; }
            else if (c >= 0xf0 && c <= 0xf4) { code = c & 7; extra = 3; minimum = 0x10000; }
            else return false;
            while (extra--) {
                if (i == s.size()) return false;
                const auto next = static_cast<unsigned char>(s[i++]);
                if ((next & 0xc0) != 0x80) return false;
                code = (code << 6) | (next & 63);
            }
            if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
        }
        return true;
    }

    struct MapChoice { const char* id; const char* name; const char* travel; };
    inline const MapChoice* FindMap(const std::string& id) {
        static constexpr MapChoice maps[] = {
            {"0", "MP_6v6_BedfordPark_Day", "/Game/Levels/6v6_BedfordPark/MP_6v6_BedfordPark_Day"},
            {"1", "MP_6v6_ProspectPark_Day", "MP_6v6_ProspectPark_Day"},
            {"2", "MP_6v6_TrainingAcademy_Day", "MP_6v6_TrainingAcademy_Day"},
            {"3", "MP_8v8_SkywallStadium_Day", "MP_8v8_SkywallStadium_Day"},
            {"4", "MP_11v11_Template", "MP_11v11_Template"},
            {"5", "MP_3v3_ProspectArena_Day", "MP_3v3_ProspectArena_Day"},
            {"6", "MP_5v5_Template", "MP_5v5_Template"},
            {"7", "MP_7v7_Template", "MP_7v7_Template"}
        };
        for (const auto& map : maps) if (id == map.id) return &map;
        return nullptr;
    }
    class Registry {
        struct Admission {
            std::string steamId;
            bool host = false;
            double expires = 0;
        };
        struct FailedJoins { unsigned count = 0; double reset = 0; };
        struct Host {
            std::string address, roomId, lastWorld;
            std::vector<int> busyPorts;
            double expires = 0;
        };
        struct Room {
            std::string id, secret, hostKey, name, owner, address, world, previousWorld;
            std::string passwordSalt, passwordHash;
            std::string level = "0", map = "MP_6v6_BedfordPark_Day";
            std::unordered_map<std::string, Admission> admissions;
            std::unordered_map<std::string, FailedJoins> failedJoins;
            bool active = false, travelIssued = false, hostAdmitted = false;

            std::string bootstrapTicket;
            int players = 0, maximum = 18;
            int port = 0;
            double expires = 0;
        };
        std::string directGameAddress;
        std::unordered_map<std::string, Host> hosts;
        std::unordered_map<std::string, Room> rooms;
        std::function<std::string()> randomKey;
        std::function<std::string(const std::string&, const std::string&)> hashPassword;
        std::function<std::string(const std::string&, const std::string&, const std::string&, const std::string&)> adminPoll;
        std::function<bool(const std::string&, const std::string&, int)> relayOpen;
        std::function<bool(const std::string&, const std::string&, const std::string&)> relayJoin;
        std::function<void(const std::string&, const std::string&)> relayClose;
        static constexpr size_t MaxHosts = 128, MaxRooms = 30;
        static constexpr int FirstPort = 7777, LastPort = 7876;
        static Reply Error(int code, const char* message) {
            return { code, std::string("{\"error\":") + JsonQuote(message) + "}" };
        }
        static Reply AdmissionError(const char* message) {

            return { 403, "{\"error\":" + JsonQuote(message) +
                ",\"SK\":\"0\",\"GSI_SK\":\"\",\"CurrentVersion\":\"Beta1.6.4\","
                "\"BanReason\":\"\",\"MuteReason\":\"\",\"CustomName\":\"\",\"SteamName\":\"\"}" };
        }
        static Reply BootstrapReply(const Room& r) {
            return { 200, "{\"status\":\"ready\",\"protocol\":\"vds-listen-v1\",\"roomid\":" +
                JsonQuote(r.id) + ",\"ticket\":" + JsonQuote(r.bootstrapTicket) +
                ",\"map\":" + JsonQuote(FindMap(r.level)->travel) +
                ",\"name\":" + JsonQuote(r.name) + ",\"port\":" + JsonQuote(std::to_string(r.port)) +
                ",\"maximum\":" + JsonQuote(std::to_string(r.maximum)) + "}" };
        }
        static bool ValidPassword(const std::string& password) {
            return password.size() <= 64 && ValidName("x" + password + "x");
        }
        static bool SameDigest(const std::string& a, const std::string& b) {
            if (a.size() != 64 || b.size() != 64) return false;
            unsigned difference = 0;
            for (size_t i = 0; i < 64; ++i)
                difference |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
            return difference == 0;
        }
        std::string IssueTicket(Room& room, const std::string& id, bool host, double now) {
            if (room.admissions.size() >= 256) return {};
            const auto ticket = randomKey();
            if (!ValidKey(ticket) || room.admissions.find(ticket) != room.admissions.end()) return {};
            room.admissions.emplace(ticket, Admission{ id, host, now + 90 });
            return ticket;
        }
        static int Number(const std::string& s, int upper) {
            if (s.empty() || s.size() > 3) return -1;
            int n = 0;
            for (char c : s) { if (c < '0' || c > '9') return -1; n = n * 10 + c - '0'; }
            return n <= upper ? n : -1;
        }
        static bool ParseBusyPorts(const std::string& text, std::vector<int>& ports) {
            if (text.size() > 600) return false;
            if (text.empty()) return true;
            size_t start = 0;
            for (;;) {
                const auto end = text.find(',', start);
                const auto word = text.substr(start, end == std::string::npos ? end : end - start);
                if (word.empty() || word.size() > 5) return false;
                int n = 0;
                for (char c : word) { if (c < '0' || c > '9') return false; n = n * 10 + c - '0'; }
                if (n < FirstPort || n > LastPort) return false;
                ports.push_back(n);
                if (end == std::string::npos) break;
                start = end + 1;
            }
            std::sort(ports.begin(), ports.end());
            ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
            return true;
        }
        int AllocatePort(const Host& host) const {
            for (int port = FirstPort; port <= LastPort; ++port) {
                if (std::find(host.busyPorts.begin(), host.busyPorts.end(), port) != host.busyPorts.end()) continue;

                return port;
            }
            return 0;
        }
        static bool ValidWorld(const std::string& world) {
            return !world.empty() && world.size() <= 20 &&
                world.find_first_not_of("0123456789") == std::string::npos;
        }
        void EraseRoom(const std::string& id) {
            auto r = rooms.find(id);
            if (r == rooms.end()) return;
            auto h = hosts.find(r->second.hostKey);
            if (h != hosts.end() && h->second.roomId == id) h->second.roomId.clear();
            if (relayClose) relayClose(r->second.hostKey, id);
            if (adminPoll) adminPoll(id, "", "", "");
            rooms.erase(r);
        }
        void Expire(double now) {
            std::vector<std::string> expired;
            for (const auto& r : rooms) if (now >= r.second.expires) expired.push_back(r.first);
            for (const auto& id : expired) EraseRoom(id);
            for (auto& entry : rooms) {
                auto& tickets = entry.second.admissions;
                for (auto t = tickets.begin(); t != tickets.end();)
                    if (now >= t->second.expires) t = tickets.erase(t); else ++t;
                auto& failures = entry.second.failedJoins;
                for (auto f = failures.begin(); f != failures.end();)
                    if (now >= f->second.reset) f = failures.erase(f); else ++f;
            }
            for (auto h = hosts.begin(); h != hosts.end();) {
                if (now >= h->second.expires && h->second.roomId.empty()) h = hosts.erase(h);
                else ++h;
            }
        }
    public:
        Registry(std::function<std::string()> generator,
            std::function<std::string(const std::string&, const std::string&)> hasher)
            : randomKey(std::move(generator)), hashPassword(std::move(hasher)) {
        }
        struct RoomInfo { bool exists = false, active = false; int players = 0, port = 0; };
        bool Registered(const std::string& key, double now) const {
            const auto h = hosts.find(key); return h != hosts.end() && now < h->second.expires;
        }
        RoomInfo Inspect(const std::string& id, double now) {
            Expire(now); const auto r = rooms.find(id);
            if (r == rooms.end()) return {};
            return { true, r->second.active, r->second.players, r->second.port };
        }
        void DropManagedRoom(const std::string& id) { EraseRoom(id); }
        bool SetDirectAddress(const std::string& address) {
            if (!ValidDirectAddress(address) || !rooms.empty()) return false;
            directGameAddress = address; return true;
        }
        void SetRelay(
            std::function<bool(const std::string&, const std::string&, int)> open,
            std::function<bool(const std::string&, const std::string&, const std::string&)> join,
            std::function<void(const std::string&, const std::string&)> close) {
            relayOpen = std::move(open);relayJoin = std::move(join);relayClose = std::move(close);
        }
        void SetAdminPoll(std::function<std::string(const std::string&, const std::string&, const std::string&, const std::string&)> poll) {
            adminPoll = std::move(poll);
        }
        static double Now() {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        std::optional<Reply> Handle(const std::string& path, const std::string& method,
            const std::string& body, double now = Now()) {
            if (path != "/PSO-RequestServerList" && path != "/PSO-CreateGameSession" &&
                path != "/PSO-JoinGameSession" && path != "/api/host/register" &&
                path != "/api/host/heartbeat" && path != "/api/lobbies" &&
                path != "/PSO-LoginMP1-6-4" && path != "/api/host/bootstrap") return std::nullopt;
            Expire(now);
            if (path == "/api/lobbies") {
                if (method != "GET") return Error(405, "method_not_allowed");
                std::string out = "{\"lobbies\":[";
                bool first = true;
                for (const auto& entry : rooms) {
                    const auto& r = entry.second;
                    if (!r.active) continue;
                    if (!first) out += ',';
                    first = false;
                    out += "{\"id\":" + JsonQuote(r.id) + ",\"name\":" + JsonQuote(r.name) +
                        ",\"address\":" + JsonQuote((directGameAddress.empty() ? r.address : directGameAddress) + ":" + std::to_string(r.port)) +
                        ",\"region\":\"EU (Milan)\",\"map\":" + JsonQuote(r.map) + ",\"maximum\":" + std::to_string(directGameAddress.empty()?r.maximum:r.maximum-1) + ",\"players\":" + std::to_string(directGameAddress.empty()?r.players:std::max(0,r.players-1)) +
                        ",\"hasPassword\":" + (r.passwordHash.empty() ? "false" : "true") + "}";
                }
                return Reply{ 200, out + "]}" };
            }
            if (method != "POST") return Error(405, "method_not_allowed");
            std::unordered_map<std::string, std::string> f;
            LoginJsonReader reader(body);
            if (!reader.Read(f)) return Error(400, "expected_flat_string_json");
            if (path == "/PSO-LoginMP1-6-4") {

                auto h = hosts.find(f["apikey"]);
                if (h == hosts.end()) return AdmissionError("unknown_room_host");
                auto found = rooms.find(h->second.roomId);
                if (found == rooms.end()) return AdmissionError("room_not_found");
                auto& room = found->second;
                if (!ValidKey(f["room_ticket"])) return AdmissionError("room_ticket_required");
                auto ticket = room.admissions.find(f["room_ticket"]);
                if (ticket == room.admissions.end()) return AdmissionError("invalid_expired_or_used_room_ticket");
                if (!ValidClaimedSteamId(f["steamid"]) || ticket->second.steamId != f["steamid"])
                    return AdmissionError("room_ticket_identity_mismatch");
                if (!room.active && !ticket->second.host) return AdmissionError("host_still_starting");
                if (ticket->second.host) room.hostAdmitted = true;
                room.admissions.erase(ticket);
                return std::nullopt;
            }
            if (path == "/PSO-RequestServerList") {
                std::string out = "{\"JsonKey\":[";
                bool first = true;
                if (f["region"] == "2") for (const auto& entry : rooms) {
                    const auto& r = entry.second;
                    if (!r.active) continue;
                    if (!first) out += ',';
                    first = false;
                    out += "[" + JsonQuote(r.id) + "," + JsonQuote(r.name) + "," +
                        JsonQuote(std::to_string(directGameAddress.empty()?r.players:std::max(0,r.players-1))) + "," + JsonQuote(std::to_string(directGameAddress.empty()?r.maximum:r.maximum-1)) +
                        "," + JsonQuote(r.map) + "," + JsonQuote(r.passwordHash.empty() ? "false" : "true") + "]";
                }
                return Reply{ 200, out + "]}" };
            }
            if (path == "/api/host/register") {

                if (!ValidKey(f["key"]) || !ValidAddress(f["address"]) || f["port"] != "auto")
                    return Error(400, "valid_host_key_Radmin_address_and_auto_port_required");
                std::vector<int> busyPorts;
                if (!ParseBusyPorts(f["busyports"], busyPorts)) return Error(400, "invalid_busy_port_list");
                auto h = hosts.find(f["key"]);
                if (h == hosts.end()) {
                    if (hosts.size() >= MaxHosts) return Error(429, "host_registry_capacity_reached");
                    h = hosts.emplace(f["key"], Host{ f["address"], {}, {}, std::move(busyPorts), now + 180 }).first;
                }
                else {
                    h->second.address = f["address"];
                    h->second.busyPorts = std::move(busyPorts);
                    h->second.expires = now + 180;
                }
                const auto r = rooms.find(h->second.roomId);

                return Reply{ 200, "{\"status\":\"ready\",\"protocol\":\"admin-control-v6\",\"roomid\":" +
                    JsonQuote(r == rooms.end() ? "" : r->second.id) + ",\"roomkey\":" +
                    JsonQuote(r == rooms.end() ? "" : r->second.secret) + ",\"port\":" +
                    JsonQuote(r == rooms.end() ? "0" : std::to_string(r->second.port)) + ",\"maximum\":" +
                    JsonQuote(r == rooms.end() ? "0" : std::to_string(r->second.maximum)) + "}" };
            }
            if (path == "/PSO-CreateGameSession" || path == "/api/host/bootstrap") {
                if (!directGameAddress.empty() && path == "/PSO-CreateGameSession")
                    return Error(403, "direct_test_room_is_created_by_VDS_bootstrap");
                const bool bootstrap = path == "/api/host/bootstrap";
                auto h = hosts.find(f["apikey"]);
                if (h == hosts.end() || now >= h->second.expires) return Error(403, "host_not_registered_press_F5_after_Radmin_ready");
                if (!ValidClaimedSteamId(f["steamid"])) return Error(400, "invalid_steamid");
                if (f["region"] != "2") return Error(400, "select_EU_Milan");
                const auto* map = FindMap(f["level"]);
                if (!map) return Error(400, "unsupported_level_select_an_existing_game_map");
                const auto& portText = f["gameport"];
                int requestedPort = FirstDirectGamePort;
                if (!directGameAddress.empty() && !portText.empty()) {
                    const auto* end = portText.data() + portText.size();
                    const auto parsed = std::from_chars(portText.data(), end, requestedPort);
                    if (portText.size() != 4 || parsed.ec != std::errc{} || parsed.ptr != end ||
                        requestedPort < FirstDirectGamePort || requestedPort > LastDirectGamePort)
                        return Error(400, "invalid_direct_gameport");
                }
                const int maximum = Number(f["maxplayers"], bootstrap ? 100 : 44);
                if (maximum < 2) return Error(400, "maxplayers_required_2_to_44_update_DLL");
                if (!ValidPassword(f["password"])) return Error(400, "password_max_64_UTF8_bytes_no_controls");
                if (!ValidName(f["name"])) return Error(400, "room_name_required_max_96_UTF8_bytes");
                if (!h->second.roomId.empty()) {
                    const auto existing = rooms.find(h->second.roomId);
                    if (bootstrap && existing != rooms.end()) {
                        const auto& pending = existing->second;
                        if (!pending.active && !pending.hostAdmitted && !pending.bootstrapTicket.empty() &&
                            pending.owner == f["steamid"] && pending.name == f["name"] &&
                            pending.level == f["level"] && pending.maximum == maximum &&
                            (directGameAddress.empty() || pending.port == requestedPort) &&
                            pending.admissions.count(pending.bootstrapTicket)) return BootstrapReply(pending);
                    }
                    return Error(409, "your_room_already_pending_or_online");
                }
                if (rooms.size() >= MaxRooms) return Error(429, "room_registry_capacity_reached");
                int port = directGameAddress.empty() ? AllocatePort(h->second) : requestedPort;
                if (!directGameAddress.empty()) {
                    if (std::find(h->second.busyPorts.begin(), h->second.busyPorts.end(), port) != h->second.busyPorts.end()) port = 0;
                    for (const auto& entry : rooms) if (entry.second.port == requestedPort) port = 0;
                }
                if (!port) return Error(429, directGameAddress.empty() ? "no_free_game_port_7777_to_7876" : "direct_gameport_busy_or_reserved");
                const auto idPart = randomKey(), secret = randomKey();
                if (!ValidKey(idPart) || !ValidKey(secret)) return Error(503, "random_generator_failed");
                const auto id = "radmin-" + idPart;
                if (rooms.find(id) != rooms.end()) return Error(503, "room_id_collision_retry");
                Room r;
                r.id = id; r.secret = secret; r.hostKey = f["apikey"]; r.name = f["name"];
                r.owner = f["steamid"]; r.address = h->second.address;
                r.port = port; r.level = f["level"]; r.map = map->name; r.maximum = maximum;
                r.previousWorld = h->second.lastWorld; r.expires = now + 90;
                if (!f["password"].empty()) {
                    if (!hashPassword) return Error(503, "password_derivation_unavailable");
                    r.passwordSalt = randomKey();
                    if (!ValidKey(r.passwordSalt)) return Error(503, "random_generator_failed");
                    r.passwordHash = hashPassword(r.passwordSalt, f["password"]);
                    if (r.passwordHash.size() != 64) return Error(503, "password_derivation_failed");
                }
                if (bootstrap) {
                    r.bootstrapTicket = IssueTicket(r, r.owner, true, now);
                    if (r.bootstrapTicket.empty()) return Error(503, "admission_ticket_unavailable");
                    r.travelIssued = true;
                }
                if (directGameAddress.empty() && (!relayOpen || !relayOpen(r.hostKey, id, port))) return Error(503, "relay_host_not_ready");
                rooms.emplace(id, std::move(r));
                h->second.roomId = id;
                if (bootstrap) return BootstrapReply(rooms.at(id));
                return Reply{ 200, JsonQuote("Success: " + id) };
            }
            auto found = rooms.find(f["roomid"]);
            if (path == "/api/host/heartbeat") {
                if (found == rooms.end()) return Error(404, "room_not_found_or_expired");
                auto& r = found->second;
                if (f["key"] != r.hostKey || f["roomkey"] != r.secret || f["steamid"] != r.owner)
                    return Error(403, "room_management_capability_mismatch");
                if (f["active"] == "0") {

                    EraseRoom(found->first);
                    return Reply{ 200, "{\"status\":\"removed\"}" };
                }
                if (f["port"] != std::to_string(r.port)) return Error(409, "reported_port_does_not_match_room");
                if (f["active"] != "1" || f["map"] != r.map || !r.travelIssued || !ValidWorld(f["world"]))
                    return Error(400, "host_not_ready");
                if (!r.hostAdmitted) return Error(403, "host_admission_not_completed");
                if ((!r.active && f["world"] == r.previousWorld) ||
                    (r.active && r.world != f["world"])) return Error(409, "host_world_generation_mismatch");
                const int players = Number(f["players"], 128), maximum = Number(f["maximum"], 128);
                if (players < 1 || players > r.maximum) return Error(400, "invalid_player_counts");
                if (maximum != r.maximum) return Error(409, "host_capacity_not_applied_yet");
                auto h = hosts.find(r.hostKey);
                if (h == hosts.end()) return Error(403, "host_registration_expired");

                for (const auto& entry : rooms)
                    if (entry.first != r.id && entry.second.hostKey == r.hostKey && entry.second.port == r.port)
                        return Error(409, "room_endpoint_collision");
                r.address = h->second.address; r.players = players;
                r.world = f["world"]; r.active = true; r.expires = now + 45;
                h->second.lastWorld = r.world; h->second.expires = now + 180;
                std::string command;
                if (adminPoll) {

                    const std::string snapshot = "{\"id\":" + JsonQuote(r.id) + ",\"name\":" + JsonQuote(r.name) +
                        ",\"map\":" + JsonQuote(r.map) + ",\"players\":" + JsonQuote(std::to_string(r.players)) +
                        ",\"maximum\":" + JsonQuote(std::to_string(r.maximum)) + ",\"owner\":" + JsonQuote(r.owner) +
                        ",\"roster\":" + JsonQuote(f["roster"].size() <= 2400 ? f["roster"] : "") +
                        ",\"playernames\":" + JsonQuote(f["playernames"].size() <= 16000 ? f["playernames"] : "") + "}";
                    command = adminPoll(r.id, f["admin_ack"], f["admin_result"], snapshot);
                }
                return Reply{ 200, "{\"status\":\"online\",\"admin\":" + JsonQuote(command) + "}" };
            }
            found = rooms.find(f["gamesessionid"]);
            if (found == rooms.end() || f["region"] != "2") return Error(404, "room_not_found");
            auto& r = found->second;
            if (!ValidClaimedSteamId(f["steamid"])) return Error(400, "invalid_steamid");
            if (!r.active && !r.travelIssued && f["apikey"] == r.hostKey && f["steamid"] == r.owner) {
                const auto ticket = IssueTicket(r, r.owner, true, now);
                if (ticket.empty()) return Error(503, "admission_ticket_unavailable");
                r.travelIssued = true;
                return Reply{ 200, "{\"JsonKey\":[" + JsonQuote(ticket) +
                    "," + JsonQuote(std::string(FindMap(r.level)->travel) + "?listen?port=" + std::to_string(r.port) + "?MaxPlayers=" + std::to_string(r.maximum)) + "]}" };
            }
            if (!r.active) return Error(409, "host_still_starting");
            if (r.players >= r.maximum) return Error(409, "room_full");
            auto guest = hosts.find(f["apikey"]);
            if (guest == hosts.end() || now >= guest->second.expires) return Error(403, "client_not_registered_update_DLL");
            if (!guest->second.roomId.empty()) return Error(409, "close_your_room_before_joining_another");
            if (!r.passwordHash.empty()) {
                auto& failures = r.failedJoins[f["apikey"]];
                if (now >= failures.reset) failures = FailedJoins{ 0, now + 30 };
                if (failures.count >= 5) return Error(429, "too_many_password_attempts_wait_30_seconds");
                if (!ValidPassword(f["password"])) return Error(400, "invalid_password_input");
                if (f["password"].empty()) { ++failures.count; return Error(403, "wrong_password"); }
                const auto digest = hashPassword(r.passwordSalt, f["password"]);
                if (digest.size() != 64) return Error(503, "password_derivation_failed");
                if (!SameDigest(digest, r.passwordHash)) { ++failures.count; return Error(403, "wrong_password"); }
                r.failedJoins.erase(f["apikey"]);
            }
            const auto ticket = IssueTicket(r, f["steamid"], false, now);
            if (ticket.empty()) return Error(503, "admission_ticket_unavailable");
            if (directGameAddress.empty() && (!relayJoin || !relayJoin(f["apikey"], r.hostKey, r.id))) return Error(503, "relay_route_not_ready");
            const auto endpoint = directGameAddress.empty() ? std::string("127.0.0.1:17777") :
                directGameAddress + ":" + std::to_string(r.port);
            return Reply{ 200, "{\"JsonKey\":[" + JsonQuote(ticket) + "," + JsonQuote(endpoint) + "]}" };
        }
    };
}
