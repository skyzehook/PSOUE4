#pragma once
#include "lobby_registry.hpp"
#include <map>
#include <set>

namespace PsoDynamic {
using Fields = std::unordered_map<std::string, std::string>;
inline std::string Json(const Fields& f) {
    std::string out="{"; for(const auto& [k,v]:f) { if(out.size()>1) out+=','; out+=PsoLobby::JsonQuote(k)+":"+PsoLobby::JsonQuote(v); } return out+"}";
}
inline int Integer(const std::string& text, int lo, int hi) {
    if(text.empty()||text.size()>5) return 0;
    int v=0; for(char c:text) { if(c<'0'||c>'9') return 0; v=v*10+c-'0'; }
    return v>=lo&&v<=hi?v:0;
}
inline int TeamSize(const std::string& level) {
    if(level=="3") return 8;
    if(level=="4") return 11;
    if(level=="5") return 3;
    if(level=="6") return 5;
    if(level=="7") return 7;
    return 6;
}
struct CreateResult { int code=0; std::string body, token; };
struct Launch { std::string token; int port=0; };
class Rooms {
    struct Job {
        std::string token,client,creator,name,password,level,room,error;
        std::string rankedRed, rankedBlue;
        int port=0, maximum=0;
        double created=0, readyAt=0, emptyAt=0, finishedAt=0, rankedCloseAt=0;
        bool started=false, ready=false, seenRemote=false, stopping=false, stopped=false, christmas=false, ranked=false;
    };
    PsoLobby::Registry& registry;
    std::function<std::string()> random;
    std::map<std::string,Job> jobs;
    static CreateResult Error(int code,const char* s) { return {code,"{\"error\":"+PsoLobby::JsonQuote(s)+"}",{}}; }
    bool PortReserved(int port) const { for(const auto& [k,j]:jobs) if(!j.stopped && j.port==port) return true; return false; }
public:
    Rooms(PsoLobby::Registry& r,std::function<std::string()> generator):registry(r),random(std::move(generator)){}
    CreateResult Create(const std::string& body,double now,bool ranked = false) {
        Fields f; if(!PsoLobby::LoginJsonReader(body).Read(f)) return Error(400,"invalid_create_json");
        if(!registry.Registered(f["apikey"],now)) return Error(403,"client_not_registered");
        if(!PsoLobby::ValidClaimedSteamId(f["steamid"])) return Error(400,"invalid_steamid");
        if(f["region"]!="2") return Error(400,"select_EU_Milan");
        const bool christmas = f["christmas"] == "1";
        if ((!f["christmas"].empty() && f["christmas"] != "0" && !christmas) ||
            (christmas && f["level"] != "0")) return Error(400,"christmas_requires_bedford_6v6");
        if(!PsoLobby::FindMap(f["level"])) return Error(400,"unsupported_map");
        const int maximum=Integer(f["maxplayers"],2,44);
        if(!maximum) return Error(400,"maxplayers_must_be_2_to_44");
        if(!PsoLobby::ValidName(f["name"])||f["name"].size()>96) return Error(400,"invalid_room_name");
        if(f["password"].size()>64 || !PsoLobby::ValidName("x"+f["password"]+"x")) return Error(400,"invalid_password");
        for(auto& [token,j]:jobs) {
            if(j.stopped || j.stopping || (j.client!=f["apikey"] && j.creator!=f["steamid"])) continue;

            if(j.ready && j.seenRemote) continue;
            if(j.name==f["name"]&&j.level==f["level"]&&j.maximum==maximum+1 && j.password==f["password"] && j.christmas==christmas && !ranked && !j.ranked) {

                return {202,"",token};
            }
            return Error(409,"you_already_have_a_starting_or_unjoined_room");
        }
        int port = PsoLobby::FirstDirectGamePort;
        while (port <= PsoLobby::LastDirectGamePort && PortReserved(port)) ++port;
        if (port > PsoLobby::LastDirectGamePort)
            return Error(429, ("all_" + std::to_string(PsoLobby::DirectRoomSlots) + "_VDS_room_slots_are_busy").c_str());
        const auto token=random(); if(!PsoLobby::ValidKey(token)||jobs.count(token)) return Error(503,"random_job_key_failed");
        Job j; j.token=token;j.client=f["apikey"];j.creator=f["steamid"];j.name=f["name"];j.password=f["password"];
        j.level=f["level"];j.christmas=christmas;j.ranked=ranked;j.port=port;j.maximum=maximum+1;j.created=now;
        jobs.emplace(token,std::move(j)); return {202,"",token};
    }
    std::string PasswordForRoom(const std::string& room) const {for(const auto& [k,j]:jobs)if(j.room==room&&!j.stopped)return j.password;return {};}
    CreateResult Result(const std::string& token) const {
        const auto it=jobs.find(token); if(it==jobs.end()) return Error(503,"room_job_expired");
        const auto& j=it->second;
        if(!j.error.empty()||j.stopping||j.stopped) return {503,"{\"error\":"+PsoLobby::JsonQuote(j.error.empty()?"room_closed":j.error)+"}",{}};
        if(j.ready) return {200,PsoLobby::JsonQuote("Success: "+j.room),{}};
        return {202,"",token};
    }
    void SetRankedTeams(const std::string& token, std::string red, std::string blue) {
        const auto job = jobs.find(token);
        if (job == jobs.end() || !job->second.ranked || job->second.started) return;
        job->second.rankedRed = std::move(red);
        job->second.rankedBlue = std::move(blue);
    }
    std::string ReadyRoom(const std::string& token) const {
        const auto it = jobs.find(token);
        if (it == jobs.end() || !it->second.ranked || !it->second.ready ||
            it->second.stopping || it->second.stopped) return {};
        return it->second.room;
    }
    void CloseRankedAfterResult(const std::string& token, double now) {
        const auto it = jobs.find(token);
        if (it != jobs.end() && it->second.ranked && !it->second.rankedCloseAt)
            it->second.rankedCloseAt = now + 8;
    }
    std::vector<Launch> TakeLaunches() {
        std::vector<Launch> out;
        for(auto& [token,j]:jobs) if(!j.started&&!j.stopping&&!j.stopped){j.started=true;out.push_back({token,j.port});}
        return out;
    }
    PsoLobby::Reply Config(const std::string& body) const {
        Fields f; if(!PsoLobby::LoginJsonReader(body).Read(f)) return {400,"{}"};
        const auto it=jobs.find(f["key"]); if(it==jobs.end()||it->second.stopping||it->second.stopped) return {403,"{}"};
        const auto& j=it->second; const auto* map=PsoLobby::FindMap(j.level);
        return {200,Json({{"protocol","dynamic-rooms-v1"},{"name",j.name},{"creator",j.creator},{"level",j.level},
            {"mapname",map->name},{"mappath",map->travel},{"teamsize",std::to_string(TeamSize(j.level))},
            {"maximum",std::to_string(j.maximum)},{"port",std::to_string(j.port)},{"christmas",j.christmas?"1":"0"},
            {"rankedRed",j.rankedRed},{"rankedBlue",j.rankedBlue}})};
    }
    std::optional<PsoLobby::Reply> Bootstrap(const std::string& body,double now) {
        Fields f;if(!PsoLobby::LoginJsonReader(body).Read(f)) return PsoLobby::Reply{400,"{}"};
        auto it=jobs.find(f["apikey"]);
        if(it==jobs.end()||it->second.stopping||it->second.stopped) return PsoLobby::Reply{403,"{\"error\":\"unknown_managed_worker\"}"};
        auto& j=it->second;
        if(!j.room.empty()) {

        }
        f["name"]=j.name;f["level"]=j.level;f["region"]="2";f["password"]=j.password;
        f["maxplayers"]=std::to_string(j.maximum);f["gameport"]=std::to_string(j.port);
        auto reply=registry.Handle("/api/host/bootstrap","POST",Json(f),now);
        if(reply&&reply->code==200){Fields response;if(PsoLobby::LoginJsonReader(reply->body).Read(response))j.room=response["roomid"];}
        return reply;
    }
    void Fail(const std::string& token,const std::string& message) {
        auto it=jobs.find(token);if(it==jobs.end())return;
        auto& job = it->second;
        job.error = job.rankedCloseAt ? "ranked_result_saved" : message;
        job.stopping = true;
    }
    void Tick(double now) {
        std::vector<std::string> erase;
        for(auto& [token,j]:jobs) {
            if(j.stopped){if(now-j.finishedAt>180)erase.push_back(token);continue;}
            if(j.stopping)continue;
            if (j.rankedCloseAt && now >= j.rankedCloseAt) {
                j.error = "ranked_result_saved";
                j.stopping = true;
                continue;
            }
            if(!j.room.empty()) {
                const auto state=registry.Inspect(j.room,now);
                if(state.active){
                    if(!j.ready){j.ready=true;j.readyAt=now;}
                    if(state.players>1){j.seenRemote=true;j.emptyAt=0;}
                    else {
                        if(!j.emptyAt)j.emptyAt=now;
                        if((j.seenRemote&&now-j.emptyAt>=(j.ranked?30:10))||(!j.seenRemote&&now-j.readyAt>=120)){
                            j.error="room_empty_timeout";j.stopping=true;
                        }
                    }
                }else if(j.ready || !state.exists){j.error="room_heartbeat_expired_or_closed";j.stopping=true;}
            }
            if(!j.ready&&now-j.created>=180){j.error="VDS_room_startup_timeout";j.stopping=true;}
        }
        for(const auto& k:erase)jobs.erase(k);
    }
    std::vector<std::string> Stops() const {
        std::vector<std::string> out;for(const auto& [token,j]:jobs)if(j.stopping&&!j.stopped)out.push_back(token);return out;
    }
    void Stopped(const std::string& token,double now) {
        auto it=jobs.find(token);if(it==jobs.end())return;auto& j=it->second;
        if(!j.room.empty())registry.DropManagedRoom(j.room);
        j.password.assign(j.password.size(),'\0');j.password.clear();j.stopped=true;j.finishedAt=now;
    }
};
}
