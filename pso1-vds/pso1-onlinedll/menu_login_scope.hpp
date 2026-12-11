#pragma once
#include <cstdint>
namespace PsoMenuLoginScope {
struct Identity {
    std::uintptr_t world=0,instance=0;
    int worldIndex=-1,instanceIndex=-1;
    bool operator==(const Identity& other)const {
        return world==other.world&&instance==other.instance&&worldIndex==other.worldIndex&&instanceIndex==other.instanceIndex;
    }
};
class State {
    bool active=false;
    Identity identity{};
    std::uint64_t generation=0;
public:
    bool Observe(bool inMenu,const Identity& current) {
        if(!inMenu||!current.world||!current.instance||current.worldIndex<0||current.instanceIndex<0){active=false;return false;}
        if(active&&identity==current)return false;
        active=true;identity=current;++generation;return true;
    }
    std::uint64_t Generation()const{return generation;}
};
}
