#pragma once
#include <algorithm>
#include <string>
#include <vector>
namespace PsoLeadership {
class Order {
    std::vector<std::string> joined;
    std::string leader;
    bool selected=false;
    double firstPresent=-1;
public:
    std::string Update(const std::vector<std::string>& online,const std::string& creator,double now) {
        joined.erase(std::remove_if(joined.begin(),joined.end(),[&](const auto& id){return std::find(online.begin(),online.end(),id)==online.end();}),joined.end());
        for(const auto& id:online)if(std::find(joined.begin(),joined.end(),id)==joined.end())joined.push_back(id);
        if(!leader.empty()&&std::find(online.begin(),online.end(),leader)!=online.end())return leader;
        leader.clear();
        if(joined.empty()){firstPresent=-1;return {};}
        if(firstPresent<0)firstPresent=now;
        if(!selected){
            if(std::find(online.begin(),online.end(),creator)!=online.end())leader=creator;
            else if(now-firstPresent<30)return {};
        }
        if(leader.empty())leader=joined.front();
        selected=true;return leader;
    }
};
}
