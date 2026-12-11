#pragma once
#include "reward_policy.hpp"
#include <vector>
#include <algorithm>
namespace PsoRewardChat {
inline std::string Plain(const std::string& text){std::string out;bool tag=false;for(char c:text){if(c=='<'){tag=true;continue;}if(c=='>'){tag=false;continue;}if(!tag)out+=c;}return out;}
inline std::string Trim(std::string s){const auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos)return {};return s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
struct Person {std::string id,name;std::vector<std::string> identifiers;};
struct Match {std::string id,name;bool joined=false;};
inline Match Join(const std::string& raw,const std::vector<Person>& roster) {
    const auto text=Trim(Plain(raw));const std::string suffix="has joined the match";
    if(text.size()<suffix.size()||text.compare(text.size()-suffix.size(),suffix.size(),suffix)!=0)return {};
    const auto prefix=Trim(text.substr(0,text.size()-suffix.size()));
    if(prefix.empty()||prefix.back()!=')')return {};
    const auto open=prefix.rfind('(');if(open==std::string::npos)return {};
    const auto name=Trim(prefix.substr(0,open));const auto token=Trim(prefix.substr(open+1,prefix.size()-open-2));
    Match match;std::size_t count=0;
    for(const auto& p:roster){
        if(p.name!=name)continue;
        if(token!=p.id&&token!="local-user-"+p.id&&std::find(p.identifiers.begin(),p.identifiers.end(),token)==p.identifiers.end())continue;
        match={p.id,p.name,true};++count;
    }
    return count==1?match:Match{};
}
inline Match Name(const std::string& text,const std::vector<Person>& roster) {
    const auto name=Trim(Plain(text));Match match;std::size_t count=0;
    for(const auto& p:roster)if(name==p.name){match={p.id,p.name,false};++count;}
    return count==1?match:Match{};
}
inline std::string Line(const Match& match,const PsoRewardPolicy::Record& record){return match.name+" ( "+PsoRewardPolicy::DisplayId(match.id,record)+" ) has joined the match";}
}
