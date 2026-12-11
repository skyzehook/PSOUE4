#pragma once
#include <cstdint>
#include <string>
namespace PsoLocalMenuPolicy {
struct Identity {
    std::uintptr_t instance=0;int index=-1;std::string steamId,version;
    bool operator==(const Identity& b)const{return instance==b.instance&&index==b.index&&steamId==b.steamId&&version==b.version;}
};
struct World {std::uintptr_t object=0;int index=-1;bool operator==(const World& b)const{return object==b.object&&index==b.index;}};
class Session {
    Identity identity{};bool known=false,authenticated=false,armed=false,returning=false;
    World menu{};
public:
    void Observe(const Identity& current) {
        if(!known||!(identity==current)){identity=current;known=true;authenticated=armed=returning=false;menu={};}
    }
    void AcceptedLogin(){if(identity.instance&&identity.index>=0&&!identity.steamId.empty()&&!identity.version.empty())authenticated=true;}
    void RejectedLogin(){authenticated=armed=returning=false;menu={};}
    bool Authenticated()const{return authenticated;}
    void JoinedMatch(){if(authenticated){armed=true;returning=false;menu={};}}
    bool CanReturn(const World& world)const{return authenticated&&world.object&&world.index>=0&&(armed||(returning&&menu==world));}
    bool Begin(const World& world){if(!CanReturn(world))return false;armed=false;returning=true;menu=world;return true;}
    bool Returning(const World& world)const{return authenticated&&returning&&menu==world;}
    void Fallback(){armed=returning=false;menu={};}
};
}
