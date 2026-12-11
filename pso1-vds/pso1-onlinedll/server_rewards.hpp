#pragma once
#include "reward_store.hpp"
#include "mask_appearance.hpp"
#include "host_network.hpp"
#include "SDK/Engine_classes.hpp"
#include "SDK/Engine_parameters.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/MP_GameState_parameters.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/MP_PlayerState_parameters.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include "SDK/SP_Controller_parameters.hpp"
#include "SDK/SP_Character_classes.hpp"
#include "SDK/SP_Character_parameters.hpp"
#include <mutex>
#include <Windows.h>
namespace PsoServerRewards {
inline std::mutex mutex;
inline PsoRewardStore::Records records;
inline bool ready=false;
inline void Refresh() {
    PsoRewardStore::Records next;
    const bool ok=PsoRewardStore::Read("C:/PSO-Security/cosmetics",next,[](const auto& text,auto& f){return PsoNet::LoginJsonReader(text).Read(f);});
    {std::lock_guard<std::mutex> lock(mutex);ready=ok;records.swap(next);}
    PsoRelay::Diagnostic("RewardsStore",ok?"READY":"UNAVAILABLE_HAIR_DENIED");
}
inline PsoRewardPolicy::Record Get(const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex);
    if(!ready){auto r=PsoRewardPolicy::Default(id);r.hair=false;return r;}
    return PsoRewardStore::Lookup(records,id);
}
template<class Appearance> bool Sanitize(const std::string& id,Appearance& a) {
    auto& hair=a.HairStyle_120_DFD8C66348535591316B808F57A8F7FD;
    int mask = PsoMaskAppearance::Mask(hair);
    int style = PsoMaskAppearance::Hair(hair);
    const auto reward = Get(id);
    if (mask == PsoMaskAppearance::DogHat && id != PsoRewardPolicy::Owner && !reward.dogHat) mask = PsoMaskAppearance::None;
    if (style == PsoRewardPolicy::HairStyle && !reward.hair) style = 0;
    int head = PsoMaskAppearance::Head(hair);
    if (id != PsoRewardPolicy::Owner) {
        if (!reward.santaHat) head &= ~PsoMaskAppearance::SantaHat;
        if (!reward.urbanGlasses) head &= ~PsoMaskAppearance::UrbanGlasses;
    }
    const int sanitized = PsoMaskAppearance::Encode(style, mask, PsoMaskAppearance::Chain(hair), head);
    if (hair == sanitized) return false;
    hair = sanitized;
    return true;
}
inline std::string Id(const SDK::APlayerState* state) {
    return state&&state->IsA(SDK::AMP_PlayerState_C::StaticClass())?static_cast<const SDK::AMP_PlayerState_C*>(state)->SteamID.ToString():std::string{};
}
struct Functions { SDK::UFunction *gameInit=nullptr,*controllerInit=nullptr,*setAppearance=nullptr,*playerInit=nullptr,*receive=nullptr,*combined=nullptr; };
inline Functions functions;

inline void Filter(const SDK::UObject* object,SDK::UFunction* fn,void* parameters) {
    if(!parameters||!fn)return;
    if(fn==functions.gameInit&&object->IsA(SDK::AMP_GameState_C::StaticClass())){
        auto* p=static_cast<SDK::Params::MP_GameState_C_InitializePlayerServer*>(parameters);Sanitize(p->SteamID.ToString(),p->SP_PlayerAppearance);
    }else if(fn==functions.controllerInit&&object->IsA(SDK::ASP_Controller_C::StaticClass())){
        auto* p=static_cast<SDK::Params::SP_Controller_C_InitializePlayerServer*>(parameters);Sanitize(p->SteamID.ToString(),p->SP_PlayerAppearance);
    }else if(fn==functions.playerInit&&object->IsA(SDK::AMP_PlayerState_C::StaticClass())){
        auto* p=static_cast<SDK::Params::MP_PlayerState_C_InitializePlayer*>(parameters);Sanitize(p->SteamID_0.ToString(),p->SP_PlayerAppearance_0);
    }else if(fn==functions.setAppearance&&object->IsA(SDK::ASP_Controller_C::StaticClass())){
        auto* p=static_cast<SDK::Params::SP_Controller_C_Set_PlayerAppearance*>(parameters);
        Sanitize(Id(static_cast<const SDK::ASP_Controller_C*>(object)->PlayerState),p->SP_Appearance);
    }else if(fn==functions.receive&&object->IsA(SDK::ASP_Character_C::StaticClass())){
        auto* p=static_cast<SDK::Params::SP_Character_C_RecieveSP_PlayerAppearance*>(parameters);
        Sanitize(Id(static_cast<const SDK::ASP_Character_C*>(object)->PlayerState),p->SP_PlayerAppearance_0);
    }else if(fn==functions.combined&&object->IsA(SDK::ASP_Character_C::StaticClass())){
        auto* p=static_cast<SDK::Params::SP_Character_C_RecieveSP_AppearanceCombined*>(parameters);
        Sanitize(Id(static_cast<const SDK::ASP_Character_C*>(object)->PlayerState),p->SP_PlayerAppearance_0);
    }
}
inline void Net(SDK::UObject* actor){if(auto* f=actor->Class->GetFunction("Actor","ForceNetUpdate"))actor->ProcessEvent(f,nullptr);}
inline void UserId(SDK::AMP_PlayerState_C* player,const std::string& text) {
    if(player->UserId.ToString()==text)return;
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);if(n<=0)return;
    std::wstring wide(static_cast<std::size_t>(n),L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),wide.data(),n);

    auto* lib=SDK::UKismetSystemLibrary::GetDefaultObj();
    auto* names=SDK::UKismetStringLibrary::GetDefaultObj();
    auto* nf=names->Class->GetFunction("KismetStringLibrary","Conv_StringToName");
    auto* sf=lib->Class->GetFunction("KismetSystemLibrary","SetStringPropertyByName");if(!nf||!sf)return;
    SDK::Params::KismetStringLibrary_Conv_StringToName np{};np.inString=SDK::FString(L"UserId");names->ProcessEvent(nf,&np);
    SDK::Params::KismetSystemLibrary_SetStringPropertyByName p{};p.Object=player;p.PropertyName=np.ReturnValue;p.Value=SDK::FString(wide.c_str());lib->ProcessEvent(sf,&p);Net(player);
}
template<class Install> void Tick(Install install) {
    auto* world=SDK::UWorld::GetWorld();
    if(!world||!world->NetDriver||world->NetDriver->ServerConnection||!world->GameState||!world->GameState->IsA(SDK::AMP_GameState_C::StaticClass()))return;
    auto* game=static_cast<SDK::AMP_GameState_C*>(world->GameState);
    const auto function=[](SDK::UClass* c,const char* owner,const char* name){return c?c->GetFunction(owner,name):nullptr;};
    static const SDK::UWorld* cachedWorld = nullptr;
    static int cachedWorldIndex = -1;
    static const SDK::UClass* cachedGameClass = nullptr;
    if (cachedWorld != world || cachedWorldIndex != world->Index || cachedGameClass != game->Class) {
        functions = {};
        cachedWorld = world;
        cachedWorldIndex = world->Index;
        cachedGameClass = game->Class;
    }
    if (!functions.gameInit) functions.gameInit=function(game->Class,"MP_GameState_C","InitializePlayerServer");
    if (!functions.controllerInit) functions.controllerInit=function(SDK::ASP_Controller_C::StaticClass(),"SP_Controller_C","InitializePlayerServer");
    if (!functions.setAppearance) functions.setAppearance=function(SDK::ASP_Controller_C::StaticClass(),"SP_Controller_C","Set_PlayerAppearance");
    if (!functions.playerInit) functions.playerInit=function(SDK::AMP_PlayerState_C::StaticClass(),"MP_PlayerState_C","InitializePlayer");
    if (!functions.receive) functions.receive=function(SDK::ASP_Character_C::StaticClass(),"SP_Character_C","RecieveSP_PlayerAppearance");
    if (!functions.combined) functions.combined=function(SDK::ASP_Character_C::StaticClass(),"SP_Character_C","RecieveSP_AppearanceCombined");
    bool guarded=install(game);int denied=0;
    if(game->PlayerArray.Num()<0||game->PlayerArray.Num()>128)return;
    for(auto* base:game->PlayerArray){
        if(!base||!base->IsA(SDK::AMP_PlayerState_C::StaticClass()))continue;
        auto* player=static_cast<SDK::AMP_PlayerState_C*>(base);const auto id=player->SteamID.ToString();
        guarded=install(player)&&guarded;
        if(player->SP_Controller)guarded=install(player->SP_Controller)&&guarded;
        if(Sanitize(id,player->SP_PlayerAppearance)){Net(player);++denied;}
        UserId(player,PsoRewardPolicy::DisplayId(id,Get(id)));
    }
    SDK::TArray<SDK::AActor*> actors;SDK::UGameplayStatics::GetAllActorsOfClass(world,SDK::ASP_Character_C::StaticClass(),&actors);
    if(actors.Num()>=0&&actors.Num()<=128)for(auto* actor:actors){
        if(!actor||!actor->IsA(SDK::ASP_Character_C::StaticClass()))continue;
        auto* character=static_cast<SDK::ASP_Character_C*>(actor);guarded=install(character)&&guarded;
        if(Sanitize(Id(character->PlayerState),character->SP_PlayerAppearance)){

            if(functions.receive){SDK::Params::SP_Character_C_RecieveSP_PlayerAppearance p{};p.SP_PlayerAppearance_0=character->SP_PlayerAppearance;character->ProcessEvent(functions.receive,&p);}
            Net(character);++denied;
        }
    }
    PsoRelay::Diagnostic("RewardsServerGuard",guarded?"READY":"HOOK_NOT_READY");
    PsoRelay::Diagnostic("RewardsDeniedThisTick",std::to_string(denied));
}
}
