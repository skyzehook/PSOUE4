#pragma once
#include "reward_policy.hpp"
#include <filesystem>
#include <fstream>
#include <map>
#include <system_error>
namespace PsoRewardStore {
using Records=std::map<std::string,PsoRewardPolicy::Record>;

template<class Reader> bool Read(const std::filesystem::path& directory,Records& out,Reader parse) {
    std::error_code ec;
    const bool exists=std::filesystem::exists(directory,ec);
    if(ec)return false;
    Records next;
    if(exists){
        std::filesystem::directory_iterator it(directory,ec),end;
        if(ec)return false;
        for(;it!=end;it.increment(ec)) {
            if(ec)return false;
            const auto file=it->path().filename().string();
            if(file.size()!=22||file.substr(17)!=".json"||!PsoRewardPolicy::SteamId(file.substr(0,17)))continue;
            std::ifstream in(it->path(),std::ios::binary);
            if(!in)return false;
            std::string text(4097,'\0');in.read(text.data(),static_cast<std::streamsize>(text.size()));text.resize(static_cast<std::size_t>(in.gcount()));
            PsoRewardPolicy::Fields f;PsoRewardPolicy::Record r;

            const auto id=file.substr(0,17);
            if(text.size()>4096||!parse(text,f)||!PsoRewardPolicy::Decode(id,f,r))r={};
            next[id]=r;if(next.size()>PsoRewardPolicy::MaxRecords)return false;
        }
        if(ec)return false;
    }
    out.swap(next);return true;
}
template<class Quote> std::string Encode(const std::string& id,const PsoRewardPolicy::Record& r,Quote q) {
    return "{\"steamid\":"+q(id)+",\"hair\":"+q(r.hair?"1":"0")+",\"dogHat\":"+q(r.dogHat?"1":"0")+",\"santaHat\":"+q(r.santaHat?"1":"0")+",\"urbanGlasses\":"+q(r.urbanGlasses?"1":"0")+",\"title\":"+q(r.title)+
        ",\"titleMode\":"+q(r.titleMode)+",\"titleColor\":"+q(r.titleColor)+",\"joinMode\":"+q(r.joinMode)+",\"joinColor\":"+q(r.joinColor)+"}";
}
inline PsoRewardPolicy::Record Lookup(const Records& records,const std::string& id){auto it=records.find(id);return it==records.end()?PsoRewardPolicy::Default(id):it->second;}
}
