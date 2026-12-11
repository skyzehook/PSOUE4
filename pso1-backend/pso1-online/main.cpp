#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>

#include <string>
#include <cctype>
#include <climits>
#include <unordered_map>
#include <cstdint>
#include <memory>
#include <fstream>
#include <bcrypt.h>
#include "lobby_registry.hpp"
#include "admin_store.hpp"
#include "relay_native.hpp"
#include "dynamic_rooms.hpp"
#include "ranked_queue.hpp"
#include "vds_processes.hpp"
#include "security_store.hpp"
#include "client_build.hpp"
#include "developer_identity.hpp"
#include "steam_account_session.hpp"
#include "reward_catalog.hpp"
#include <condition_variable>
#include <atomic>
#include <mutex>
#include <thread>

using PsoLobby::LoginJsonReader;
using PsoLobby::JsonQuote;
using PsoLobby::ValidClaimedSteamId;

#pragma comment(lib, "Ws2_32.lib")
#pragma comment(lib, "Bcrypt.lib")

constexpr unsigned short PORT = 1338;
constexpr size_t MAX_HEADERS = 16384;
constexpr size_t MAX_BODY = 1024 * 1024;

struct HttpRequest {
    std::string method;
    std::string path;
    std::string body;
    std::string clientIp;
    std::string accountSession;
    std::string device;
    std::string hardware;
    bool currentBuild = false;
    bool launcherVersion = false;
};

std::unique_ptr<PsoLobby::Registry> lobbyRegistry;
std::string directGameAddress;
std::unique_ptr<PsoSecurity::Store> security;
std::mutex registryMutex;
std::condition_variable roomChanged;
std::unique_ptr<PsoDynamic::Rooms> managedRooms;
std::unique_ptr<PsoRanked::Ledger> rankedLedger;
std::unique_ptr<PsoRanked::Queue> rankedQueue;
std::unique_ptr<PsoProcesses::Manager> processManager;
std::atomic<unsigned> httpWorkers{0};
void Coordinator() {
    while(true){
        {
            std::lock_guard<std::mutex> lock(registryMutex);
            const auto now=PsoLobby::Registry::Now();
            for(const auto& token:processManager->Dead())managedRooms->Fail(token,"game_process_exited_or_DLL_load_failed");
            managedRooms->Tick(now);
            if (rankedQueue) rankedQueue->Tick(now);
            for(const auto& launch:managedRooms->TakeLaunches()){
                try {
                    if(!processManager->Start(launch.token,launch.port))managedRooms->Fail(launch.token,"game_launch_failed_or_UDP_port_busy");
                } catch(const std::exception&) {managedRooms->Fail(launch.token,"game_launcher_exception");}
            }
            for(const auto& token:managedRooms->Stops()){
                if(processManager->Stop(token))managedRooms->Stopped(token,now);
            }
        }
        roomChanged.notify_all();
        Sleep(500);
    }
}

std::string RandomKey() {
    unsigned char bytes[16]{};
    if (BCryptGenRandom(nullptr, bytes, static_cast<ULONG>(sizeof(bytes)), BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) return {};
    bytes[6] = static_cast<unsigned char>((bytes[6] & 15) | 0x40);
    bytes[8] = static_cast<unsigned char>((bytes[8] & 63) | 0x80);
    static constexpr char hex[] = "0123456789abcdef";
    std::string key;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) key += '-';
        key += hex[bytes[i] >> 4]; key += hex[bytes[i] & 15];
    }
    return key;
}

std::string PasswordDigest(const std::string& salt, const std::string& password) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr,
        BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) return {};
    unsigned char digest[32]{};
    const auto status = BCryptDeriveKeyPBKDF2(algorithm,
        reinterpret_cast<PUCHAR>(const_cast<char*>(password.data())), static_cast<ULONG>(password.size()),
        reinterpret_cast<PUCHAR>(const_cast<char*>(salt.data())), static_cast<ULONG>(salt.size()),
        600000, digest, static_cast<ULONG>(sizeof(digest)), 0);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) { SecureZeroMemory(digest, sizeof(digest)); return {}; }
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (unsigned char c : digest) { result += hex[c >> 4]; result += hex[c & 15]; }
    SecureZeroMemory(digest, sizeof(digest));
    return result;
}

std::string Lower(std::string s) {
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string GetHeader(const std::string& headers, const std::string& name) {
    size_t pos = headers.find("\r\n");
    if (pos == std::string::npos)
        return "";
    pos += 2;

    while (pos < headers.size()) {
        size_t end = headers.find("\r\n", pos);
        if (end == std::string::npos || end == pos)
            break;

        std::string line = headers.substr(pos, end - pos);
        size_t colon = line.find(':');
        if (colon != std::string::npos) {
            std::string key = Lower(line.substr(0, colon));
            if (key == Lower(name)) {
                std::string value = line.substr(colon + 1);
                size_t start = value.find_first_not_of(" \t");
                return start == std::string::npos ? "" : value.substr(start);
            }
        }
        pos = end + 2;
    }
    return "";
}

bool ReadRequest(SOCKET client, HttpRequest& request) {
    std::string raw;
    char buffer[4096];
    size_t headerEnd = std::string::npos;

    while ((headerEnd = raw.find("\r\n\r\n")) == std::string::npos) {
        if (raw.size() > MAX_HEADERS)
            return false;
        int received = recv(client, buffer, sizeof(buffer), 0);
        if (received <= 0)
            return false;
        raw.append(buffer, received);
    }
    if (headerEnd + 4 > MAX_HEADERS)
        return false;

    std::string headers = raw.substr(0, headerEnd + 4);
    request.clientIp = GetHeader(headers,"X-PSO-Client-IP");
    request.accountSession = GetHeader(headers,"X-PSO-Account-Session");
    request.device = GetHeader(headers,"X-PSO-Device");
    request.hardware = GetHeader(headers,"X-PSO-Hardware");
    if(request.clientIp.rfind("::ffff:",0)==0)request.clientIp=request.clientIp.substr(7);
    size_t lineEnd = headers.find("\r\n");
    if (lineEnd == std::string::npos)
        return false;

    std::string firstLine = headers.substr(0, lineEnd);
    size_t space1 = firstLine.find(' ');
    if (space1 == std::string::npos)
        return false;
    size_t space2 = firstLine.find(' ', space1 + 1);
    if (space2 == std::string::npos)
        return false;

    request.method = firstLine.substr(0, space1);
    request.path = firstLine.substr(space1 + 1, space2 - space1 - 1);
    request.currentBuild = PsoBuild::ValidTarget(request.path);
    request.launcherVersion = PsoBuild::ValidTarget(request.path,PsoBuild::LauncherVersion);
    size_t query = request.path.find('?');
    if (query != std::string::npos)
        request.path.resize(query);

    if (!GetHeader(headers, "Transfer-Encoding").empty())
        return false;
    std::string lengthText = GetHeader(headers, "Content-Length");
    size_t bodyLength = 0;

    for (char c : lengthText) {
        if (!std::isdigit(static_cast<unsigned char>(c)))
            return false;
        size_t digit = static_cast<size_t>(c - '0');
        if (bodyLength > (MAX_BODY - digit) / 10)
            return false;
        bodyLength = bodyLength * 10 + digit;
        if (bodyLength > MAX_BODY)
            return false;
    }

    size_t bodyStart = headerEnd + 4;
    if (raw.size() > bodyStart)
        request.body = raw.substr(bodyStart, bodyLength);

    while (request.body.size() < bodyLength) {
        size_t remaining = bodyLength - request.body.size();
        int toRead = static_cast<int>(
            remaining < sizeof(buffer) ? remaining : sizeof(buffer));
        int received = recv(client, buffer, toRead, 0);
        if (received <= 0)
            return false;
        request.body.append(buffer, received);
    }
    return true;
}

std::string MakeResponse(int code, const std::string& body) {
    std::string status = "OK";
    if (code == 400) status = "Bad Request";
    if (code == 404) status = "Not Found";
    if (code == 405) status = "Method Not Allowed";
    if (code == 403) status = "Forbidden";
    if (code == 409) status = "Conflict";
    if (code == 429) status = "Too Many Requests";
    if (code == 503) status = "Service Unavailable";

    return "HTTP/1.1 " + std::to_string(code) + " " + status +
        "\r\nContent-Type: application/json; charset=utf-8"
        "\r\nCache-Control: no-store"
        "\r\nConnection: close"
        "\r\nContent-Length: " + std::to_string(body.size()) +
        "\r\n\r\n" + body;
}

bool CompatibleLauncherRequest(const HttpRequest& request) {
    return request.launcherVersion && request.method == "GET" && request.path == "/api/lobbies";
}

std::string HandleRequest(const HttpRequest& req) {

    if (PsoBuild::Protected(req.path) && !req.currentBuild && !CompatibleLauncherRequest(req)) {
        return MakeResponse(403,
            R"({"error":"client_update_required","requiredDllBuild":")" + std::string(PsoBuild::Required) + R"(","message":"DLL guncellemesi gerekli.","SK":"0","GSI_SK":"","CurrentVersion":"Beta1.6.4"})");
    }

    if (req.path == "/internal/vds-login" && !req.clientIp.empty())
        return MakeResponse(403, R"({"error":"internal_route"})");

    const auto sign = [](const std::string& message) { return security->Digest(message); };
    if (req.path == "/PSO-Login1-6" && req.method == "POST" && req.body.size() <= 256) {
        PsoSecurity::Fields fields;
        if (LoginJsonReader(req.body).Read(fields) && fields.contains("guestkey")) {
            if (fields.size() != 1 || !PsoSecurity::Ip(req.clientIp) ||
                !PsoAccount::Hex64(fields["guestkey"]))
                return MakeResponse(400, R"({"error":"invalid_guest_login"})");
            const auto token = PsoAccount::GuestSession(fields["guestkey"], std::time(nullptr), sign);
            if (token.empty()) return MakeResponse(503, R"({"error":"guest_login_unavailable"})");
            const auto id = token.substr(0,17);
            std::lock_guard<std::mutex> lock(registryMutex);
            if (!security->Observe(id, req.clientIp, req.device, req.hardware))
                return MakeResponse(200, PsoSecurity::Store::LoginBanBody(id,security->Reason(id)));
            return MakeResponse(200, PsoSecurity::Json({{"SK",id},
                {"GSI_SK",PsoRewardCatalog::DisplayId(id)},{"CurrentVersion","Beta1.6.4"},
                {"SteamName","Guest " + id.substr(11)},{"BanReason",""},{"session",token}}));
        }
    }

    if (PsoAccount::RequiresSession(req.path)) {
        PsoSecurity::Fields account;
        if (req.method != "POST" || !LoginJsonReader(req.body).Read(account) ||
            !PsoAccount::Matches(req.accountSession, account["steamid"], std::time(nullptr),sign)) {
            return MakeResponse(403, R"({"error":"verified_steam_session_required","SK":"0","GSI_SK":"","CurrentVersion":"Beta1.6.4"})");
        }
    }

    if (req.path == "/api/security/anticheat") {
        PsoSecurity::Fields report;
        if (!LoginJsonReader(req.body).Read(report)) return MakeResponse(400, "{}");
        const auto& kind = report["kind"];
        const auto& value = report["value"];
        float sample = 0;
        const auto number = std::from_chars(value.data(), value.data()+value.size(), sample);
        if (kind == "unexpected_module") {
            if (value.empty() || value.size() > 408 ||
                value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-, ") != std::string::npos)
                return MakeResponse(400, "{}");
            std::lock_guard<std::mutex> lock(registryMutex);
            security->AntiCheatAlert(report["steamid"], kind, value);
            return MakeResponse(200, "{}");
        }
        if ((kind != "global_dilation" && kind != "custom_dilation" && kind != "clock_ratio" &&
             kind != "fov_limit" && kind != "stamina_frozen" && kind != "ue4ss_module") ||
            value.size() > 20 || number.ec != std::errc{} || number.ptr != value.data()+value.size() ||
            !(sample >= 0 && sample <= 1000) ||
            (kind == "ue4ss_module" && sample != 1 && sample != 2 && sample != 3)) return MakeResponse(400, "{}");
        std::lock_guard<std::mutex> lock(registryMutex);
        security->AntiCheatAlert(report["steamid"], kind, value);
        return MakeResponse(200, "{}");
    }

    if (req.path == "/api/cosmetics/catalog") {
        if(req.method!="POST")return MakeResponse(405,"{}");
        std::string body;
        return PsoRewardCatalog::Page(req.body,body)?MakeResponse(200,body):MakeResponse(503,R"({"error":"cosmetics_unavailable"})");
    }

    if (req.path == "/api/ranked/search" || req.path == "/api/ranked/cancel") {
        PsoDynamic::Fields fields;
        if (!LoginJsonReader(req.body).Read(fields) || !PsoSecurity::Ip(req.clientIp))
            return MakeResponse(403, "{}");
        std::lock_guard<std::mutex> lock(registryMutex);
        if (!rankedLedger || !rankedLedger->Available()) return MakeResponse(503, "{}");
        const bool statusOnly = fields.contains("mode") && fields.at("mode") == "status" &&
            req.path == "/api/ranked/search";
        if (statusOnly ? security->Banned(fields["steamid"]) :
            !security->Observe(fields["steamid"],req.clientIp,req.device,req.hardware))
            return MakeResponse(403, "{}");
        const auto now = PsoLobby::Registry::Now();
        if (req.path == "/api/ranked/search" && !lobbyRegistry->Registered(fields["apikey"], now))
            return MakeResponse(403, R"({"error":"client_not_registered"})");
        const auto reply = rankedQueue->Poll(fields,now,req.path == "/api/ranked/cancel");
        return MakeResponse(reply.code,reply.body);
    }

    if (req.path == "/api/ranked/leaderboards") {
        if (req.method != "GET" && req.method != "POST") return MakeResponse(405,"{}");
        std::lock_guard<std::mutex> lock(registryMutex);
        if (!rankedLedger || !rankedLedger->Available())
            return MakeResponse(503,R"({"error":"ranked_ledger_unavailable"})");
        const auto standings = rankedLedger->Standings();
        if (req.method == "POST") {
            PsoDynamic::Fields fields;
            if (!LoginJsonReader(req.body).Read(fields)) return MakeResponse(400,"{}");
            const auto self = PsoRanked::ReadSteamId(fields["steamid"]);
            const auto pages = std::max<std::size_t>(1,(standings.size()+9)/10);
            const auto page = std::min<std::size_t>(pages-1, PsoDynamic::Integer(fields["page"],0,99999));
            const auto encode = [](const auto& row) {
                return std::to_string(row.player) + " " + std::to_string(row.rank) + " " + std::to_string(row.score);
            };
            std::string rows, personal;
            for (std::size_t index = page*10; index < standings.size() && index < page*10+10; ++index)
                rows += encode(standings[index]) + " ";
            for (const auto& row : standings)
                if (row.player == self) { personal = encode(row); break; }
            return MakeResponse(200,PsoDynamic::Json({{"rows",rows},{"personal",personal},
                {"page",std::to_string(page)},{"pages",std::to_string(pages)}}));
        }
        std::string body = "{\"season\":\"current\",\"players\":[";
        for (const auto& row : standings) {
            if (body.back() != '[') body += ',';
            body += "{\"steamid\":\"" + std::to_string(row.player) + "\",\"rank\":" +
                std::to_string(row.rank) + ",\"score\":" + std::to_string(row.score) + "}";
        }
        return MakeResponse(200,body + "]}");
    }

    if (req.path == "/PSO-CreateGameSession") {
        if(req.method!="POST")return MakeResponse(405,"{}");
        std::unique_lock<std::mutex> lock(registryMutex);
        PsoSecurity::Fields user;
        if(!LoginJsonReader(req.body).Read(user)||!PsoSecurity::Ip(req.clientIp))return MakeResponse(403,R"({"error":"trusted_proxy_IP_header_missing"})");
        if(!security->Observe(user["steamid"],req.clientIp,req.device,req.hardware))return MakeResponse(403,PsoSecurity::Json({{"error","banned"},{"reason",security->Reason(user["steamid"])}}));
        auto result=managedRooms->Create(req.body,PsoLobby::Registry::Now());
        if(result.code!=202)return MakeResponse(result.code,result.body);
        const auto token=result.token;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(185);
        while(result.code==202){
            if(roomChanged.wait_until(lock,deadline)==std::cv_status::timeout)return MakeResponse(503,R"({"error":"room_still_starting_retry_same_create"})");
            result=managedRooms->Result(token);
        }
        return MakeResponse(result.code,result.body);
    }
    std::unique_lock<std::mutex> registryLock(registryMutex);
    if(req.path=="/PSO-JoinGameSession"){
        PsoSecurity::Fields f;if(!LoginJsonReader(req.body).Read(f)||!PsoSecurity::Ip(req.clientIp))return MakeResponse(403,R"({"error":"trusted_proxy_IP_header_missing"})");
        if (rankedQueue && !rankedQueue->MayJoin(f["gamesessionid"],f["steamid"]))
            return MakeResponse(403,R"({"error":"ranked_roster_required"})");
        if(!security->Observe(f["steamid"],req.clientIp,req.device,req.hardware))return MakeResponse(403,PsoSecurity::Json({{"error","banned"},{"reason",security->Reason(f["steamid"])}}));
    }
    if(req.path=="/PSO-Login1-6" || req.path=="/PSO-LoginMP1-6-4"){
        PsoSecurity::Fields f;
        if(req.method=="POST"&&LoginJsonReader(req.body).Read(f)&&ValidClaimedSteamId(f["steamid"])){

            if(req.path=="/PSO-Login1-6"&&PsoSecurity::Ip(req.clientIp))security->Observe(f["steamid"],req.clientIp,req.device,req.hardware);
            const auto reason=security->Reason(f["steamid"]);
            if(!reason.empty()){
                if(req.path=="/PSO-Login1-6")
                    return MakeResponse(200,PsoSecurity::Store::LoginBanBody(f["steamid"],reason));

                return MakeResponse(403,PsoSecurity::Json({{"SK","0"},{"GSI_SK",""},{"BanReason",reason},{"CurrentVersion","Beta1.6.4"}}));
            }
        }
    }
    if(req.path=="/api/dynamic/config"){
        if(req.method!="POST")return MakeResponse(405,"{}");
        const auto reply=managedRooms->Config(req.body);return MakeResponse(reply.code,reply.body);
    }
    if (req.path == "/PSO-LoginMP1-6-4" && (!lobbyRegistry || req.method != "POST"))
        return MakeResponse(403, R"({"error":"room_admission_required"})");
    if (lobbyRegistry) {
        const auto reply = req.path=="/api/host/bootstrap" && req.method=="POST" ?
            managedRooms->Bootstrap(req.body,PsoLobby::Registry::Now()) :
            lobbyRegistry->Handle(req.path, req.method, req.body);
        if (reply) {
            if (req.path == "/api/host/heartbeat" && reply->code == 200 && rankedLedger && rankedQueue) {
                PsoDynamic::Fields fields;
                if (LoginJsonReader(req.body).Read(fields) && fields["active"] == "1") {
                    const auto now = PsoLobby::Registry::Now();
                    for (const auto* key : {"key","roomid","roster"}) fields.try_emplace(key);
                    if (!fields["roster"].empty()) rankedQueue->ObserveHeartbeat(fields,now);
                    if (fields["matchended"] == "1") {
                        for (const auto* key : {"redteam","blueteam","redgoals","bluegoals"}) fields.try_emplace(key);
                        const auto result = rankedQueue->Record(fields,*rankedLedger,now);
                        auto body = reply->body;
                        body.pop_back();
                        body += ",\"rankedresult\":" + JsonQuote(result) + "}";
                        return MakeResponse(200,body);
                    }
                }
            }
            if (req.path == "/api/host/register" && reply->code == 200) {
                std::unordered_map<std::string, std::string> fields;
                if (!LoginJsonReader(req.body).Read(fields)) return MakeResponse(400, R"({"error":"invalid_registration"})");
                auto body = reply->body; body.pop_back();
                body += ",\"relayProtocol\":\"direct-v1\",\"directAddress\":" + JsonQuote(directGameAddress) + "}";
                return MakeResponse(200, body);
            }
            return MakeResponse(reply->code, reply->body);
        }
        if (req.path == "/PSO-LoginMP1-6-4") {
            PsoDynamic::Fields fields;
            if (rankedQueue && LoginJsonReader(req.body).Read(fields))
                rankedQueue->ObserveAdmission(fields["apikey"],fields["steamid"],PsoLobby::Registry::Now());
        }
    }

    if (req.path == "/health") {
        if (req.method != "GET")
            return MakeResponse(405, R"({"error":"method_not_allowed"})");
        return MakeResponse(200,
            R"({"status":"ok","service":"PSO C++ Backend","port":1338,"lobbyProtocol":"admin-control-v6","relayProtocol":"direct-v1","transport":"direct-udp","relayWorker":false,"relayRevision":"dynamic-rooms-v1","requiredDllBuild":")" + std::string(PsoBuild::Required) + R"(","roomSlots":)" +
            std::to_string(PsoLobby::DirectRoomSlots) + R"(,"gamePorts":")" +
            std::to_string(PsoLobby::FirstDirectGamePort) + "-" + std::to_string(PsoLobby::LastDirectGamePort) +
            R"(","vdsHostProtocol":"vds-listen-v1"})");
    }

    if (req.path == "/PSO-Login1-6" || req.path == "/PSO-LoginMP1-6-4" || req.path == "/internal/vds-login") {
        if (req.method != "POST")
            return MakeResponse(405, R"({"error":"method_not_allowed"})");

        std::unordered_map<std::string, std::string> fields;
        LoginJsonReader reader(req.body);
        if (!reader.Read(fields))
            return MakeResponse(400, R"({"error":"expected_flat_string_json"})");
        const auto idField = fields.find("steamid");
        if (idField == fields.end() || !ValidClaimedSteamId(idField->second))
            return MakeResponse(400, R"({"error":"invalid_steamid"})");
        const std::string& id = idField->second;

        static std::unordered_map<std::string, std::string> names;
        auto name = fields.find("steamname");
        if (req.path == "/PSO-Login1-6" && name != fields.end() &&
            !name->second.empty() && name->second.size() <= 256)
            names[id] = name->second;
        const auto savedName = names.find(id);
        const std::string displayName = savedName != names.end() ? savedName->second :
            PsoAccount::GuestId(id) ? "Guest " + id.substr(11) : "Local Player " + id.substr(13);

        const std::string body =
            "{\"CurrentVersion\":\"Beta1.6.4\",\"SK\":" + JsonQuote(id) +
            ",\"GSI_SK\":" + JsonQuote(PsoRewardCatalog::DisplayId(id)) +
            ",\"BanReason\":\"\",\"MuteReason\":\"\",\"CustomName\":\"\",\"SteamName\":" +
            JsonQuote(displayName) + ",\"room_identity\":" +
            JsonQuote(req.path == "/PSO-LoginMP1-6-4" ? id : "") + "}";
        return MakeResponse(200, body);
    }

    if (req.path == "/PSO-GetNewsArticles") {
        if (req.method != "POST")
            return MakeResponse(405, R"({"error":"method_not_allowed"})");
        return MakeResponse(200, R"({"articles":[]})");
    }

    if (req.path == "/api/lobbies") {
        if (req.method != "GET")
            return MakeResponse(405, R"({"error":"method_not_allowed"})");
        return MakeResponse(200, R"({"lobbies":[]})");
    }

    return MakeResponse(404, R"({"error":"endpoint_not_found"})");
}

bool SendAll(SOCKET client, const std::string& data) {
    size_t offset = 0;
    while (offset < data.size()) {
        size_t remaining = data.size() - offset;
        int amount = static_cast<int>(remaining < INT_MAX ? remaining : INT_MAX);
        int sent = send(client, data.data() + offset, amount, 0);
        if (sent <= 0)
            return false;
        offset += sent;
    }
    return true;
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2 && std::wstring(argv[1]) == L"--relay-selftest") {
            PsoRelay::SelfTest(); return 0;
        }
    }
    catch (const std::exception& e) { return 1; }
    if (argc != 7 || std::wstring(argv[1]) != L"--direct-ip" || std::wstring(argv[3]) != L"--game" || std::wstring(argv[5]) != L"--vds-dll") {
        return 1;
    }
    const std::wstring ipArgument=argv[2];
    directGameAddress.assign(ipArgument.begin(),ipArgument.end());
    if(!PsoLobby::ValidDirectAddress(directGameAddress))return 1;
    try { processManager=std::make_unique<PsoProcesses::Manager>(argv[4],argv[6]); }
    catch(const std::exception& e){return 1;}

    if (!PsoLobby::ValidKey(RandomKey())) {
        return 1;
    }
    if (PasswordDigest("pso-self-test-salt", "Test123!") != "aba11036efadf432b71d103704ce4e49e378a01fcdc984512892455021056368") {
        return 1;
    }
    security=std::make_unique<PsoSecurity::Store>();
    static PsoAdmin::Store adminStore("C:/PSO-Relay-Test/admin-private");
    lobbyRegistry = std::make_unique<PsoLobby::Registry>(RandomKey, PasswordDigest);
    if (!lobbyRegistry->SetDirectAddress(directGameAddress)) return 1;
    managedRooms=std::make_unique<PsoDynamic::Rooms>(*lobbyRegistry,RandomKey);
    rankedLedger=std::make_unique<PsoRanked::Ledger>("C:/PSO-Relay-Test/admin-private/ranked-current.tsv");
    rankedQueue=std::make_unique<PsoRanked::Queue>(*managedRooms,RandomKey,
        [](PsoRanked::SteamId id) { return security->RankedBan(std::to_string(id)); },
        [](const std::string& room,PsoRanked::SteamId id,const std::string& name,long long when) {
            return security->RankedDeparture(room,std::to_string(id),name,when);
        });
    lobbyRegistry->SetAdminPoll([](const std::string& room, const std::string& ack,
        const std::string& result, const std::string& snapshot) {
            security->Snapshot(room,snapshot,managedRooms->PasswordForRoom(room));
            const auto banned=security->BannedInRoster(snapshot);
            if(!banned.empty())adminStore.Queue(room,PsoSecurity::Json({{"room",room},{"id",RandomKey()},{"action","kick"},{"target",banned},{"expires",std::to_string(std::time(nullptr)+30)}}));
            return adminStore.Poll(room, ack, result, snapshot);
        });
    SetConsoleTitleA("PSO Direct UDP Test - HTTP 1338 - no relay");

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return 1;
    }

    SOCKET server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == INVALID_SOCKET) {
        WSACleanup();
        return 1;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(PORT);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(server, reinterpret_cast<sockaddr*>(&address),
        sizeof(address)) == SOCKET_ERROR) {
        closesocket(server);
        WSACleanup();
        return 1;
    }
    if (listen(server, SOMAXCONN) == SOCKET_ERROR) {
        closesocket(server);
        WSACleanup();
        return 1;
    }

    std::thread(Coordinator).detach();
    while (true) {
        SOCKET client = accept(server, nullptr, nullptr);
        if (client == INVALID_SOCKET)
            continue;

        if(httpWorkers.fetch_add(1)>=64){
            --httpWorkers;const auto busy=MakeResponse(503,R"({"error":"http_workers_busy"})");
            SendAll(client,busy);closesocket(client);continue;
        }
        try {
            std::thread([client]{
                struct Count { ~Count(){--httpWorkers;} } count;
                DWORD timeout=5000;
                setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));
                setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof(timeout));
                try {
                    HttpRequest request;
                    const auto response=ReadRequest(client,request)?HandleRequest(request):MakeResponse(400,R"({"error":"invalid_request"})");
                    SendAll(client,response);
                }catch(const std::exception&){SendAll(client,MakeResponse(503,R"({"error":"request_failed"})"));}
                shutdown(client,SD_BOTH);closesocket(client);
            }).detach();
        } catch(const std::exception&) { --httpWorkers;closesocket(client); }

    }

    closesocket(server);
    WSACleanup();
    return 0;
}

