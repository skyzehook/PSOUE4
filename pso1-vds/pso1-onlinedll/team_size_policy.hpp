#pragma once
#include <cstdint>
namespace PsoTeamSize {
struct Values {
    int players=0;
    int internal=-1;
    int menuIndex=-1;
    explicit constexpr operator bool() const { return players>=3&&players<=11; }
};

constexpr Values ForPlayers(int players) {
    return players>=3&&players<=11 ? Values{players,players-1,players-3} : Values{};
}
class Initializer {
    int world=-1;
    unsigned attempts=0;
    std::uint64_t lastCall=0;
    bool awaiting=false, finished=false;
public:
    enum class Step { Wait, CallNative, Confirmed, Exhausted };
    Step Next(int generation,bool ready,int actual,Values desired,std::uint64_t now) {
        if(world!=generation){world=generation;attempts=0;lastCall=0;awaiting=false;finished=false;}
        if(finished)return Step::Confirmed;
        if(!ready||!desired)return Step::Wait;
        if(awaiting&&actual==desired.internal&&now>=lastCall&&now-lastCall>=1000){finished=true;return Step::Confirmed;}
        if(awaiting&&(now<lastCall||now-lastCall<2000))return Step::Wait;
        if(attempts>=5)return Step::Exhausted;
        return Step::CallNative;
    }
    void Dispatched(std::uint64_t now){++attempts;lastCall=now;awaiting=true;}
    unsigned Attempts() const{return attempts;}
};
}
