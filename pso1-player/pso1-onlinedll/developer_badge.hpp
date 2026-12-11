#pragma once
#include <Windows.h>
#include "SDK/Engine_classes.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/MP_ScoreBoardCard_classes.hpp"
#include "reward_client.hpp"
#include "reward_chat_policy.hpp"
#include "developer_chat_policy.hpp"
#include "developer_rgb_policy.hpp"
#include "SDK/SpectatorListItem_classes.hpp"
#include "SDK/HostMenuPlayerItem_classes.hpp"
#include "SDK/TeamListItem_classes.hpp"
#include "SDK/PlayerStatsItem_classes.hpp"
#include "SDK/CPTMenuPlayerItem_classes.hpp"
#include "SDK/MP_ChatMessage_classes.hpp"
#include "SDK/ChatMessage_classes.hpp"
#include "SDK/ChatMessageMiddlePanel_classes.hpp"
#include <unordered_map>
#include <unordered_set>
#include <type_traits>
#include <algorithm>

namespace PsoDeveloperBadge {
inline bool Invoke(SDK::UObject* object,const char* cls,const char* name,void* parameters) {
    auto* fn=object&&object->Class?object->Class->GetFunction(cls,name):nullptr;
    if(!fn||!(fn->FunctionFlags&0x400))return false;
    object->ProcessEvent(fn,parameters);return true;
}
inline std::wstring Wide(const std::string& text) {
    if(text.empty())return {};
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    if(n<=0||n>2048)return L"Player";
    std::wstring result(static_cast<std::size_t>(n),L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),result.data(),n);return result;
}
inline std::string Text(SDK::UTextBlock* b){return b&&b->Text.TextData?b->Text.ToString():std::string{};}
inline std::string Text(SDK::URichTextBlock* b){return b&&b->Text.TextData?b->Text.ToString():std::string{};}
inline void SetText(SDK::UObject* block,const char* cls,const std::string& text) {
    const auto wide=Wide(text);
    struct Params { SDK::FText text; } p{SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(wide.c_str()))};
    Invoke(block,cls,"SetText",&p);
}
inline bool Live(SDK::UObject* object,int index){return object&&index>=0&&index<SDK::UObject::GObjects->Num()&&SDK::UObject::GObjects->GetByIndex(index)==object;}
inline SDK::FSlateColor Color(const std::string& id,bool join) {
    const auto r=PsoRewards::Get(id);const auto mode=join?r.joinMode:r.titleMode;
    PsoRewardPolicy::Color value{};
    if(mode=="rgb"){const auto c=PsoDeveloperRGB::At(GetTickCount64());value={c.r,c.g,c.b};}
    else value=PsoRewardPolicy::Fixed(join?r.joinColor:r.titleColor);
    SDK::FSlateColor color{};color.ColorUseRule=SDK::ESlateColorStylingMode::UseColor_Specified;
    color.SpecifiedColor.R=value.r;color.SpecifiedColor.G=value.g;color.SpecifiedColor.B=value.b;color.SpecifiedColor.A=1;return color;
}
struct Painted {SDK::UObject* object;SDK::FSlateColor color;bool rich,hadOverride;std::string id;bool join;};
inline std::unordered_map<int,Painted> painted;
inline std::unordered_set<int> active;
inline void Apply(const Painted& entry) {
    auto color=Color(entry.id,entry.join);
    Invoke(entry.object,entry.rich?"RichTextBlock":"TextBlock",entry.rich?"SetDefaultColorAndOpacity":"SetColorAndOpacity",&color);
}
inline void Paint(SDK::UTextBlock* block,const std::string& id,bool join) {
    if(!block)return;const auto index=block->Index;
    auto it=painted.find(index);
    if(it==painted.end()||it->second.object!=block)painted[index]={block,block->ColorAndOpacity,false,false,id,join};
    auto& entry=painted.at(index);entry.id=id;entry.join=join;active.insert(index);Apply(entry);
}
inline void Paint(SDK::URichTextBlock* block,const std::string& id,bool join) {
    if(!block)return;const auto index=block->Index;
    auto it=painted.find(index);
    if(it==painted.end()||it->second.object!=block)painted[index]={block,block->bOverrideDefaultStyle?block->DefaultTextStyleOverride.ColorAndOpacity:block->DefaultTextStyle.ColorAndOpacity,true,block->bOverrideDefaultStyle,id,join};
    auto& entry=painted.at(index);entry.id=id;entry.join=join;active.insert(index);Apply(entry);
}
inline void RestoreInactive() {
    for(auto it=painted.begin();it!=painted.end();) {
        if(active.count(it->first)){++it;continue;}
        auto& e=it->second;
        if(Live(e.object,it->first)){
            if(e.rich&&!e.hadOverride)Invoke(e.object,"RichTextBlock","ClearAllDefaultStyleOverrides",nullptr);
            else Invoke(e.object,e.rich?"RichTextBlock":"TextBlock",e.rich?"SetDefaultColorAndOpacity":"SetColorAndOpacity",&e.color);
        }
        it=painted.erase(it);
    }
}
inline void Animate() {
    for(auto it=painted.begin();it!=painted.end();) {
        if(!Live(it->second.object,it->first)){it=painted.erase(it);continue;}

        if(!PsoRewards::Get(it->second.id).title.empty())Apply(it->second);
        ++it;
    }
}
inline void Row(const std::string& id,SDK::UTextBlock* block) {
    if(!block||!PsoRewardPolicy::SteamId(id))return;
    const auto r=PsoRewards::Get(id);const auto label=PsoRewardPolicy::DisplayId(id,r);
    if(Text(block)!=label)SetText(block,"TextBlock",label);
    if(!r.title.empty())Paint(block,id,false);
}
inline std::vector<PsoRewardChat::Person> roster;
inline void Remember(const std::string& id,const std::string& name,const std::string& userId) {
    auto it=std::find_if(roster.begin(),roster.end(),[&](const auto& p){return p.id==id;});
    if(it==roster.end()){if(roster.size()>=256)roster.erase(roster.begin());roster.push_back({id,name,{}});it=roster.end()-1;}
    it->name=name;
    for(const auto& token:{userId,PsoRewards::Get(id).title})if(!token.empty()&&std::find(it->identifiers.begin(),it->identifiers.end(),token)==it->identifiers.end()){
        if(it->identifiers.size()>=16)it->identifiers.erase(it->identifiers.begin());it->identifiers.push_back(token);
    }
}
struct ChatBinding {SDK::UObject* object;PsoRewardChat::Match match;std::string last;};
inline std::unordered_map<int,ChatBinding> chats;
template<class Block> void Chat(Block* block,bool nameOnly=false) {
    if(!block)return;
    const auto text=Text(block);auto it=chats.find(block->Index);
    PsoRewardChat::Match match;
    if(it!=chats.end()&&it->second.object==block&&it->second.last==text)match=it->second.match;
    else match=nameOnly?PsoRewardChat::Name(text,roster):PsoRewardChat::Join(text,roster);
    if(match.id.empty())return;
    const auto record=PsoRewards::Get(match.id);

    const bool owned=it!=chats.end()&&it->second.object==block&&it->second.last==text;
    if(record.title.empty()&&!owned)return;
    const std::string display=nameOnly?match.name:PsoRewardChat::Line(match,record);
    constexpr bool rich=std::is_same_v<Block,SDK::URichTextBlock>;
    if(text!=display)SetText(block,rich?"RichTextBlock":"TextBlock",display);
    chats[block->Index]={block,match,display};
    if(!record.title.empty())Paint(block,match.id,true);
}
inline void Tick() {
    static ULONGLONG next=0;if(GetTickCount64()<next)return;next=GetTickCount64()+250;
    active.clear();
    auto* world=SDK::UWorld::GetWorld();
    if(!world||!world->GameState){RestoreInactive();return;}
    static SDK::AGameStateBase* lastState=nullptr;static int lastIndex=-1;
    if(lastState!=world->GameState||lastIndex!=world->GameState->Index){lastState=world->GameState;lastIndex=lastState->Index;roster.clear();chats.clear();}
    if(world->GameState->PlayerArray.Num()>=0&&world->GameState->PlayerArray.Num()<=128)for(auto* base:world->GameState->PlayerArray){
        if(!base||!base->IsA(SDK::AMP_PlayerState_C::StaticClass()))continue;
        auto* p=static_cast<SDK::AMP_PlayerState_C*>(base);const auto id=p->SteamID.ToString();
        if(PsoRewardPolicy::SteamId(id))Remember(id,PsoRewardChat::Plain(p->PlayerName.ToString()),p->UserId.ToString());
    }
    auto* game=world->OwningGameInstance;
    if(game&&game->IsA(SDK::UPSO_GameInstance_C::StaticClass())){
        const auto* instance=static_cast<SDK::UPSO_GameInstance_C*>(game);
        const auto id=instance->SteamID.ToString();
        const auto name=PsoRewardChat::Plain(instance->PlayerName.ToString());
        if(id==PsoRewardPolicy::Owner&&!name.empty()&&
            std::none_of(roster.begin(),roster.end(),[&](const auto& entry){return entry.id==id;}))
            Remember(id,name,{});
    }
    const int count=SDK::UObject::GObjects->Num();
    for(int i=0;i<count;++i){
        auto* object=SDK::UObject::GObjects->GetByIndex(i);if(!object||(static_cast<unsigned>(object->Flags)&(0x10u|0x20u)))continue;
        if(object->IsA(SDK::UHostMenuPlayerItem_C::StaticClass())){auto* r=static_cast<SDK::UHostMenuPlayerItem_C*>(object);Row(r->Steam_ID.ToString(),r->UserId);}
        else if(object->IsA(SDK::USpectatorListItem_C::StaticClass())){auto* r=static_cast<SDK::USpectatorListItem_C*>(object);Row(r->Steam_ID.ToString(),r->UserId);}
        else if(object->IsA(SDK::UTeamListItem_C::StaticClass())){auto* r=static_cast<SDK::UTeamListItem_C*>(object);Row(r->Steam_ID.ToString(),r->UserId);}
        else if(object->IsA(SDK::UPlayerStatsItem_C::StaticClass())){auto* r=static_cast<SDK::UPlayerStatsItem_C*>(object);Row(r->Steam_ID.ToString(),r->UserId);}
        else if(object->IsA(SDK::UCPTMenuPlayerItem_C::StaticClass())){auto* r=static_cast<SDK::UCPTMenuPlayerItem_C*>(object);Row(r->Steam_ID.ToString(),r->UserId);}
        else if(object->IsA(SDK::UMP_ScoreBoardCard_C::StaticClass())){
            auto* r=static_cast<SDK::UMP_ScoreBoardCard_C*>(object);if(r->MP_GameState!=world->GameState)continue;
            const auto id=r->PlayersSteamID.ToString();if(!PsoRewardPolicy::SteamId(id))continue;
            const auto record=PsoRewards::Get(id);
            const auto owns=[](SDK::UObject* block){if(!block)return false;auto it=painted.find(block->Index);return it!=painted.end()&&it->second.object==block;};
            if(record.title.empty()&&!owns(r->PlayerNameRich)&&!owns(r->PlayerNameText))continue;
            auto name=r->PlayersName.ToString();if(name.empty())name=r->PlayersNameBasis.ToString();
            name=PsoRewardChat::Plain(name);

            if(id==PsoRewardPolicy::Owner&&name.rfind("[Developer] ",0)==0)name.erase(0,12);
            const auto label=record.title.empty()?name:"["+record.title+"] "+name;
            if(r->PlayerNameRich&&Text(r->PlayerNameRich)!=label)SetText(r->PlayerNameRich,"RichTextBlock",label);
            if(r->PlayerNameText&&Text(r->PlayerNameText)!=label)SetText(r->PlayerNameText,"TextBlock",label);
            if(!record.title.empty()){Paint(r->PlayerNameRich,id,false);Paint(r->PlayerNameText,id,false);}
        }else if(object->IsA(SDK::UMP_ChatMessage_C::StaticClass())){
            auto* m=static_cast<SDK::UMP_ChatMessage_C*>(object);Chat(m->SystemMessageText);Chat(m->TeamChangeName,true);Chat(m->RichText);
        }else if(object->IsA(SDK::UChatMessage_C::StaticClass()))Chat(static_cast<SDK::UChatMessage_C*>(object)->RichText);
        else if(object->IsA(SDK::UChatMessageMiddlePanel_C::StaticClass()))Chat(static_cast<SDK::UChatMessageMiddlePanel_C*>(object)->RichText);
    }
    for(auto it=chats.begin();it!=chats.end();)if(!Live(it->second.object,it->first))it=chats.erase(it);else ++it;
    RestoreInactive();PsoRelay::Diagnostic("RewardColoredTextBlocks",std::to_string(active.size()));
}
}
