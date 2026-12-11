#pragma once
#include "reward_store.hpp"
#include "lobby_registry.hpp"
#include <mutex>
#include <chrono>
#include <algorithm>
namespace PsoRewardCatalog {
inline std::mutex mutex;
inline PsoRewardStore::Records records;
inline std::chrono::steady_clock::time_point nextRefresh{};
inline bool ready=false;
inline void RefreshLocked() {
    const auto now=std::chrono::steady_clock::now();if(now<nextRefresh)return;nextRefresh=now+std::chrono::seconds(2);
    ready=PsoRewardStore::Read("C:/PSO-Security/cosmetics",records,[](const auto& text,auto& fields){return PsoLobby::LoginJsonReader(text).Read(fields);});
}
inline PsoRewardPolicy::Record Get(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex);RefreshLocked();return ready?PsoRewardStore::Lookup(records,id):PsoRewardPolicy::Default(id);
}
inline std::string DisplayId(const std::string& id){return PsoRewardPolicy::DisplayId(id,Get(id));}
inline bool Page(const std::string& body,std::string& output) {
    PsoRewardPolicy::Fields fields;
    if(!PsoLobby::LoginJsonReader(body).Read(fields))return false;
    const auto pageText=PsoRewardPolicy::Field(fields,"page");
    if(pageText.empty()||pageText.size()>2)return false;
    std::size_t page=0;for(char c:pageText){if(c<'0'||c>'9')return false;page=page*10+static_cast<unsigned>(c-'0');}
    std::lock_guard<std::mutex> lock(mutex);RefreshLocked();if(!ready)return false;
    auto snapshot=records;
    if(!snapshot.count(PsoRewardPolicy::Owner))snapshot.emplace(PsoRewardPolicy::Owner,PsoRewardPolicy::Default(PsoRewardPolicy::Owner));
    std::string all,part="{";std::size_t index=0,n=0;
    for(const auto& entry:snapshot){
        const auto encoded=PsoRewardStore::Encode(entry.first,entry.second,PsoLobby::JsonQuote);
        all+=entry.first+encoded;
        if(index/PsoRewardPolicy::PageSize==page){if(n++)part+=',';part+=PsoLobby::JsonQuote(entry.first)+":"+PsoLobby::JsonQuote(encoded);}++index;
    }
    part+='}';const auto pages=(std::max)(std::size_t(1),(snapshot.size()+PsoRewardPolicy::PageSize-1)/PsoRewardPolicy::PageSize);
    if(page>=pages)return false;
    std::uint64_t hash=14695981039346656037ull;for(unsigned char c:all){hash^=c;hash*=1099511628211ull;}
    output="{\"status\":\"ok\",\"page\":"+PsoLobby::JsonQuote(std::to_string(page))+",\"pages\":"+PsoLobby::JsonQuote(std::to_string(pages))+
        ",\"revision\":"+PsoLobby::JsonQuote(std::to_string(hash))+",\"records\":"+PsoLobby::JsonQuote(part)+"}";
    return true;
}
}
