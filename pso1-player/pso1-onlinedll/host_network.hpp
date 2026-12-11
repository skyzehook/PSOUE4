#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <algorithm>
#include <utility>
#include <cstring>
#include <cstddef>
#include <initializer_list>
#ifdef _WIN32
#include <WinSock2.h>
#include <Windows.h>
#include <iphlpapi.h>
#include <bcrypt.h>
#include <Winhttp.h>
#pragma comment(lib, "Iphlpapi.lib")
#pragma comment(lib, "Bcrypt.lib")
#pragma comment(lib, "Winhttp.lib")
#pragma comment(lib, "Ws2_32.lib")
#endif
namespace PsoNet {
    inline bool ValidAdminAction(const std::string& action, const std::string& target) {
        if (action == "kick" || action == "ban" || action == "spectate") {
            if (target.size() != 17) return false;
            for (char c : target) if (c < '0' || c > '9') return false;
            return true;
        }
        if (!target.empty()) return false;
        static constexpr const char* allowed[] = { "start","reset","bench_all","autostart_on","autostart_off",
            "singlekeeper_on","singlekeeper_off","firstperson_on","firstperson_off",
            "captains_on","captains_off","coaches_on","coaches_off" };
        for (auto* item : allowed) if (action == item) return true;
        return false;
    }
    inline bool IsMatchMap(const std::string& name) {
        static constexpr const char* maps[] = { "MP_6v6_BedfordPark_Day", "MP_6v6_ProspectPark_Day",
            "MP_6v6_TrainingAcademy_Day", "MP_8v8_SkywallStadium_Day", "MP_11v11_Template",
            "MP_3v3_ProspectArena_Day", "MP_5v5_Template", "MP_7v7_Template" };
        for (const auto* map : maps) if (name == map) return true;
        return false;
    }
    inline int RoomMaximum(const std::string& value) {
        if (value == "0") return 0;
        if (value.empty() || value.size() > 3) return -1;
        int n = 0;
        for (char c : value) { if (c < '0' || c > '9') return -1; n = n * 10 + c - '0'; }
        return n >= 2 && n <= 100 ? n : -1;
    }

    inline bool BuildCapacityStatement(const unsigned char* s, size_t size, unsigned char* out) {
        if (!s || !out || size != 20869 || s[size - 1] != 0x53 ||
            s[9187] != 0x68 || s[9196] != 0x01 || s[9205] != 0x16 || s[12623] != 0x01 ||
            s[8252] != 0x19 || s[8253] != 0x00 || s[8274] != 0x1c) return false;
        std::memset(out, 0x0b, 76);
        std::memcpy(out, s + 8252, 31);
        const uint32_t skip = 41;
        std::memcpy(out + 10, &skip, sizeof(skip));
        out[31] = 0x1f; std::memcpy(out + 32, "maxplayers", 11);
        std::memcpy(out + 43, s + 9187, 19);
        std::memcpy(out + 53, s + 12624, 8);
        out[62] = 0x16;
        return true;
    }
    inline int CapacityStatementState(const unsigned char* s, size_t size) {
        unsigned char wanted[76]{};
        if (!BuildCapacityStatement(s, size, wanted)) return 0;
        if (std::memcmp(s + 8252, wanted, 76) == 0) return 2;
        if (s[8283] == 0x1f && std::memcmp(s + 8284, "steamticket", 12) == 0 &&
            s[8296] == 0x19 && s[8297] == 1 && s[8318] == 1 && s[8327] == 0x16) return 1;
        return 0;
    }
    inline bool ApplyCapacitySettings(unsigned char* s, size_t size) {
        const int state = CapacityStatementState(s, size);
        if (!state) return false;
        struct Limit { size_t vm; int before; int after; };
        static constexpr Limit limits[] = {
            {13489,10,2},{13512,20,44},{14003,6,2},{14026,12,44},
            {14747,22,2},{14770,44,44},{15268,16,2},{15291,32,44},
            {15885,12,2},{15908,24,44},{16253,12,2},{16276,24,44},
            {16617,12,2},{16640,24,44},{17124,14,2},{17147,28,44}
        };
        for (auto limit : limits) {
            int value = 0;
            if (s[limit.vm] != 0x1d) return false;
            std::memcpy(&value, s + limit.vm + 1, 4);
            if (value != limit.before && value != limit.after) return false;
        }
        unsigned char wanted[76]{};
        if (!BuildCapacityStatement(s, size, wanted)) return false;
        std::memcpy(s + 8252, wanted, 76);
        for (auto limit : limits) std::memcpy(s + limit.vm + 1, &limit.after, 4);
        return true;
    }
    inline constexpr int FirstGamePort = 7777;
    inline constexpr int LastGamePort = 7800;
    inline int AssignedPort(const std::string& text) {
        if (text == "0") return 0;
        if (text.empty() || text.size() > 5) return -1;
        int n = 0;
        for (char c : text) { if (c < '0' || c > '9') return -1; n = n * 10 + c - '0'; }
        return n >= FirstGamePort && n <= LastGamePort ? n : -1;
    }
    struct UdpPorts {
        bool ready = false;
        uint32_t error = 0;
        std::vector<int> busy, own;
    };
    inline bool OwnsRoomPort(const UdpPorts& ports, int assigned) {
        return ports.ready && assigned >= FirstGamePort && assigned <= LastGamePort &&
            ports.own.size() == 1 && ports.own.front() == assigned;
    }
    inline std::string PortList(const std::vector<int>& ports) {
        std::string text;
        for (int port : ports) { if (!text.empty()) text += ','; text += std::to_string(port); }
        return text;
    }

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

    inline std::string DisplayPlayerName(const std::string& text) {
        std::string out;
        for (size_t i = 0; i < text.size();) {
            const auto c = static_cast<unsigned char>(text[i]);
            size_t n = c < 0x80 ? 1 : (c >= 0xc2 && c <= 0xdf ? 2 :
                (c >= 0xe0 && c <= 0xef ? 3 : (c >= 0xf0 && c <= 0xf4 ? 4 : 0)));
            if (!n || i + n > text.size()) return {};
            for (size_t j = 1; j < n; ++j)
                if ((static_cast<unsigned char>(text[i + j]) & 0xc0) != 0x80) return {};
            if (n == 3 && ((c == 0xe0 && static_cast<unsigned char>(text[i + 1]) < 0xa0) ||
                (c == 0xed && static_cast<unsigned char>(text[i + 1]) >= 0xa0))) return {};
            if (n == 4 && ((c == 0xf0 && static_cast<unsigned char>(text[i + 1]) < 0x90) ||
                (c == 0xf4 && static_cast<unsigned char>(text[i + 1]) >= 0x90))) return {};
            if (out.size() + n > 128) break;
            if (n != 1 || (c >= 0x20 && c != 0x7f)) out.append(text, i, n);
            i += n;
        }
        return out;
    }
    class PlayerNames {
        std::string json = "{";
        std::vector<std::string> ids;
    public:
        void Add(const std::string& id, const std::string& source) {
            if (!ValidClaimedSteamId(id) || ids.size() >= 128 ||
                std::find(ids.begin(), ids.end(), id) != ids.end()) return;
            const auto name = DisplayPlayerName(source);
            if (name.empty()) return;
            const auto entry = JsonQuote(id) + ":" + JsonQuote(name);
            if (json.size() + entry.size() + 2 > 16000) return;
            if (!ids.empty()) json += ',';
            json += entry; ids.push_back(id);
        }
        std::string Json() const { return json + "}"; }
    };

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
        if (s == "127.0.0.1") return true;
        if (s.rfind("26.", 0) != 0) return false;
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
    struct AdapterCandidate {
        std::string address;
        std::wstring label;
        unsigned index = 0;
    };
    inline bool IsRadminLabel(std::wstring text) {
        for (auto& c : text) if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
        return text.find(L"radmin") != std::wstring::npos;
    }
    class AdapterSelection {
        std::vector<AdapterCandidate> candidates;
        std::string selected;
    public:
        void Update(std::vector<AdapterCandidate> next) {
            next.erase(std::remove_if(next.begin(), next.end(), [](const AdapterCandidate& c) {
                return !ValidAddress(c.address);
                }), next.end());
            std::sort(next.begin(), next.end(), [](const AdapterCandidate& a, const AdapterCandidate& b) {
                return a.address < b.address;
                });
            next.erase(std::unique(next.begin(), next.end(), [](const AdapterCandidate& a, const AdapterCandidate& b) {
                return a.address == b.address;
                }), next.end());
            candidates = std::move(next);
            if (candidates.size() == 1) selected = candidates.front().address;
            else if (std::none_of(candidates.begin(), candidates.end(), [&](const AdapterCandidate& c) {
                return c.address == selected;
                })) selected.clear();
        }
        void Cycle() {
            if (candidates.empty()) return;
            const auto i = std::find_if(candidates.begin(), candidates.end(), [&](const AdapterCandidate& c) {
                return c.address == selected;
                });
            selected = i == candidates.end() || i + 1 == candidates.end() ? candidates.front().address : (i + 1)->address;
        }
        const std::string& Address() const { return selected; }
        size_t Count() const { return candidates.size(); }
    };

    inline int TicketForwardingState(const unsigned char* script, size_t size) {
        if (!script || size != 19703 || script[size - 1] != 0x53 ||
            script[7839] != 0x1f || script[7851] != 0 || script[7852] != 0 ||
            script[7861] != 0x16 || script[8329] != 0) return 0;
        const bool original = std::memcmp(script + 7840, "steamticket", 11) == 0;
        const bool patched = std::memcmp(script + 7840, "room_ticket", 11) == 0;
        uint64_t source = 0, target = 0;
        std::memcpy(&source, script + 8330, sizeof(source));
        std::memcpy(&target, script + 7853, sizeof(target));
        if (!source || !target || (!original && !patched) || (patched && source != target)) return 0;
        return patched ? 2 : 1;
    }
    inline bool ApplyTicketForwarding(unsigned char* script, size_t size) {
        const int state = TicketForwardingState(script, size);
        if (!state) return false;
        if (state == 1) {
            std::memcpy(script + 7853, script + 8330, sizeof(uint64_t));
            std::memcpy(script + 7840, "room_ticket", 11);
        }
        return TicketForwardingState(script, size) == 2;
    }

#ifdef _WIN32
    inline UdpPorts ReadUdpPorts() {
        UdpPorts result;
        ULONG size = 15 * 1024;
        std::vector<unsigned char> storage(size);
        for (int attempt = 0; attempt < 3; ++attempt) {
            const auto status = GetExtendedUdpTable(storage.data(), &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
            if (status == ERROR_INSUFFICIENT_BUFFER && size <= 1024 * 1024) { storage.resize(size); continue; }
            if (status != NO_ERROR) { result.error = status; return result; }
            auto* table = reinterpret_cast<MIB_UDPTABLE_OWNER_PID*>(storage.data());
            const size_t bytes = (std::min)(static_cast<size_t>(size), storage.size());
            if (bytes < offsetof(MIB_UDPTABLE_OWNER_PID, table) || table->dwNumEntries >
                (bytes - offsetof(MIB_UDPTABLE_OWNER_PID, table)) / sizeof(MIB_UDPROW_OWNER_PID)) {
                result.error = ERROR_INVALID_DATA; return result;
            }
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                const int port = ntohs(static_cast<u_short>(row.dwLocalPort));
                if (port < FirstGamePort || port > LastGamePort) continue;
                result.busy.push_back(port);
                if (row.dwOwningPid == GetCurrentProcessId()) result.own.push_back(port);
            }
            for (auto* ports : { &result.busy, &result.own }) {
                std::sort(ports->begin(), ports->end());
                ports->erase(std::unique(ports->begin(), ports->end()), ports->end());
            }
            result.ready = true; return result;
        }
        result.error = ERROR_INSUFFICIENT_BUFFER; return result;
    }
    inline std::string RandomKey() {
        unsigned char bytes[16]{};
        if (BCryptGenRandom(nullptr, bytes, static_cast<ULONG>(sizeof(bytes)), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
        bytes[6] = static_cast<unsigned char>((bytes[6] & 15) | 0x40);
        bytes[8] = static_cast<unsigned char>((bytes[8] & 63) | 0x80);
        static constexpr char hex[] = "0123456789abcdef";
        std::string out;
        for (int i = 0; i < 16; ++i) {
            if (i == 4 || i == 6 || i == 8 || i == 10) out += '-';
            out += hex[bytes[i] >> 4]; out += hex[bytes[i] & 15];
        }
        return out;
    }
    inline std::vector<AdapterCandidate> FindRadminCandidates() {

        return { {"127.0.0.1", L"PSO direct registration", 0} };
    }

    struct HttpHandle {
        HINTERNET handle{};
        explicit HttpHandle(HINTERNET h) : handle(h) {}
        ~HttpHandle() { if (handle) WinHttpCloseHandle(handle); }
        HttpHandle(const HttpHandle&) = delete;
        HttpHandle& operator=(const HttpHandle&) = delete;
    };
    struct HttpReply { DWORD status = 0, error = 0; std::string body; };
    inline HttpReply PostJson(const wchar_t* path, const std::string& body, const std::wstring& extraHeaders = {}) {
        HttpReply out;
        HttpHandle session(WinHttpOpen(L"PSO-MultiHost-Test/2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (!session.handle) { out.error = GetLastError(); return out; }
        WinHttpSetTimeouts(session.handle, 2000, 2000, 2000, 2000);
        HttpHandle connection(WinHttpConnect(session.handle, L"ohiohook.cc", INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!connection.handle) { out.error = GetLastError(); return out; }
        std::wstring testPath = std::wstring(L"/relay-test") + path;
        testPath += testPath.find(L'?') == std::wstring::npos ? L"?v=17" : L"&v=17";
        HttpHandle request(WinHttpOpenRequest(connection.handle, L"POST", testPath.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
        if (!request.handle) { out.error = GetLastError(); return out; }
        const auto headers = L"Content-Type: application/json\r\n" + extraHeaders;

        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
            !WinHttpSendRequest(request.handle, headers.c_str(), static_cast<DWORD>(-1),
                const_cast<char*>(body.data()), static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) ||
            !WinHttpReceiveResponse(request.handle, nullptr)) {
            out.error = GetLastError(); return out;
        }
        DWORD length = sizeof(out.status);
        if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &out.status, &length, WINHTTP_NO_HEADER_INDEX)) {
            out.status = 0; out.error = GetLastError(); return out;
        }
        char buffer[2048];
        for (;;) {
            DWORD count = 0;
            if (!WinHttpReadData(request.handle, buffer, sizeof(buffer), &count)) {
                out.error = GetLastError(); out.status = 0; return out;
            }
            if (!count) break;
            if (out.body.size() + count > 16 * 1024) { out.error = ERROR_BUFFER_OVERFLOW; out.status = 0; return out; }
            out.body.append(buffer, count);
        }
        return out;
    }
#endif
}
