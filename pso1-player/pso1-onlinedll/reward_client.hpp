#pragma once
#include "host_network.hpp"
#include "reward_policy.hpp"
#include <mutex>
#include <map>
#include <Windows.h>
namespace PsoRewards {
inline std::mutex mutex;
inline std::map<std::string,PsoRewardPolicy::Record> records;
inline ULONGLONG refreshed=0;
inline bool FreshLocked(){return refreshed&&GetTickCount64()-refreshed<30000;}
inline PsoRewardPolicy::Record Get(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!PsoRewardPolicy::SteamId(id))return {};
    if(!FreshLocked()){auto r=PsoRewardPolicy::Default(id);r.hair=false;return r;}
    const auto it=records.find(id);return it==records.end()?PsoRewardPolicy::Default(id):it->second;
}
inline bool Hair(const std::string& id){return Get(id).hair;}
inline bool Number(const std::string& s,std::size_t& out) {
    if(s.empty()||s.size()>2)return false;out=0;
    for(char c:s){if(c<'0'||c>'9')return false;out=out*10+static_cast<unsigned>(c-'0');}return true;
}

inline void Service() {
    static ULONGLONG next=0;
    static std::size_t page=0,pages=0;
    static std::string revision;
    static std::map<std::string,PsoRewardPolicy::Record> pending;
    const auto now=GetTickCount64();if(now<next)return;next=now+250;
    const auto fail=[&](){page=pages=0;revision.clear();pending.clear();next=GetTickCount64()+2000;};
    const auto reply=PsoNet::PostJson(L"/api/cosmetics/catalog","{\"page\":"+PsoNet::JsonQuote(std::to_string(page))+"}");
    PsoRewardPolicy::Fields f,items;std::size_t gotPage=0,gotPages=0;
    if(reply.status!=200||!PsoNet::LoginJsonReader(reply.body).Read(f)||f["status"]!="ok"||
       !Number(f["page"],gotPage)||gotPage!=page||!Number(f["pages"],gotPages)||gotPages<1||gotPages>33||
       f["revision"].empty()||f["revision"].size()>32||!PsoNet::LoginJsonReader(f["records"]).Read(items)||items.size()>PsoRewardPolicy::PageSize){fail();return;}
    if(page==0){pending.clear();revision=f["revision"];pages=gotPages;}
    else if(revision!=f["revision"]||pages!=gotPages){fail();return;}
    for(const auto& entry:items){PsoRewardPolicy::Fields data;PsoRewardPolicy::Record record;
        if(!PsoNet::LoginJsonReader(entry.second).Read(data)||!PsoRewardPolicy::Decode(entry.first,data,record)||!pending.emplace(entry.first,record).second||pending.size()>513){fail();return;}}
    if(++page<pages)return;
    if(!pending.count(PsoRewardPolicy::Owner)){fail();return;}
    {std::lock_guard<std::mutex> lock(mutex);records.swap(pending);refreshed=GetTickCount64();}
    page=pages=0;pending.clear();next=GetTickCount64()+5000;
}
}
