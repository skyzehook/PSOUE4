#pragma once
#include <Windows.h>
#include <Shellapi.h>
#include "SDK/Engine_classes.hpp"
#include "SDK/UMG_classes.hpp"
#include "SDK/Discords_classes.hpp"
#include "SDK/MainMenu_classes.hpp"
#include "community_discord_policy.hpp"
#include <vector>
#include <cstring>
#pragma comment(lib,"Shell32.lib")

namespace PsoCommunityDiscords {
inline bool Invoke(SDK::UObject* object,const char* cls,const char* name,void* params) {
    auto* fn=object && object->Class ? object->Class->GetFunction(cls,name) : nullptr;
    if(!fn)return false;
    const auto flags=fn->FunctionFlags;
    fn->FunctionFlags|=0x400;
    object->ProcessEvent(fn,params);
    fn->FunctionFlags=flags;
    return true;
}
inline void Show(SDK::UWidget* widget,bool show) {
    if(!widget)return;
    SDK::ESlateVisibility visibility=show ? SDK::ESlateVisibility::Visible : SDK::ESlateVisibility::Collapsed;
    Invoke(widget,"Widget","SetVisibility",&visibility);
    Invoke(widget,"Widget","SetIsEnabled",&show);
}
inline void HideReserved(SDK::UWidget* widget) {
    if(!widget)return;

    SDK::ESlateVisibility visibility=SDK::ESlateVisibility::Hidden;
    bool enabled=false;
    Invoke(widget,"Widget","SetVisibility",&visibility);
    Invoke(widget,"Widget","SetIsEnabled",&enabled);
}
inline bool Live(SDK::UObject* object) {
    return object && !(static_cast<unsigned>(object->Flags)&(0x10u|0x20u));
}
inline SDK::UObject* ReadObject(SDK::UObject* owner,int offset) {
    __try {return *reinterpret_cast<SDK::UObject**>(reinterpret_cast<unsigned char*>(owner)+offset);}
    __except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
inline SDK::UObject* ObjectField(SDK::UObject* owner,const char* name,SDK::UClass* expected) {
    if(!owner || !expected)return nullptr;
    for(auto* cls=static_cast<SDK::UStruct*>(owner->Class);cls;cls=cls->SuperStruct) {
        unsigned count=0;
        for(auto* field=cls->ChildProperties;field && count++<4096;field=field->Next) {
            if(field->Name.ToString()!=name)continue;
            auto* property=static_cast<SDK::FProperty*>(field);
            if(property->ArrayDim!=1 || property->ElementSize!=sizeof(void*) ||
                property->Offset<static_cast<int>(sizeof(SDK::UObject)) || property->Offset>1024*1024)return nullptr;
            auto* object=ReadObject(owner,property->Offset);
            return Live(object) && object->IsA(expected) ? object : nullptr;
        }
    }
    return nullptr;
}
inline void Open(const wchar_t* url,ULONGLONG& last) {
    const auto now=GetTickCount64();
    if(last && now-last<750)return;
    last=now;
    const auto result=reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",url,nullptr,nullptr,SW_SHOWNORMAL));
    PsoRelay::Diagnostic("CommunityDiscordLaunch",result>32 ? "OPENED" : "WINDOWS_BROWSER_LAUNCH_FAILED");
}
inline void Official(void*,void*,void*) {
    static ULONGLONG last=0;Open(PsoCommunityPolicy::OfficialUrl,last);
}
inline void League(void*,void*,void*) {
    static ULONGLONG last=0;Open(PsoCommunityPolicy::LeagueUrl,last);
}
inline bool BindList(SDK::UDiscords_C* widget,const SDK::TArray<SDK::FScriptDelegate>& list,
    SDK::UFunction::FNativeFuncPtr callback,int& matched) {
    if(list.Num()<0 || list.Num()>8)return false;
    for(const auto& delegate:list) {
        const int index=delegate.Object.ObjectIndex;
        if(index<0 || index>=SDK::UObject::GObjects->Num() ||
            delegate.Object.Get()!=widget)return false;
        const auto name=delegate.FunctionName.ToString();
        if(!PsoCommunityPolicy::ClickEvent(name))return false;
        auto* fn=widget->Class->GetFunction("Discords_C",name.c_str());
        if(!fn || fn->Outer!=widget->Class || (fn->FunctionFlags&0x40u))return false;
        if((fn->FunctionFlags&0x400u) && fn->ExecFunction!=callback)return false;

        fn->ExecFunction=callback;
        fn->FunctionFlags|=0x400u;
        ++matched;
    }
    return true;
}
inline bool Bind(SDK::UDiscords_C* widget,SDK::UButton* button,SDK::UFunction::FNativeFuncPtr callback) {
    if(!button)return false;
    int matched=0;
    return BindList(widget,button->OnPressed.InvocationList,callback,matched) &&
        BindList(widget,button->OnClicked.InvocationList,callback,matched) && matched>0;
}
inline bool Label(SDK::UWidget* root,const wchar_t* label,unsigned depth=0) {
    if(!root || depth>12)return false;
    const bool text=root->IsA(SDK::UTextBlock::StaticClass());
    const bool rich=root->IsA(SDK::URichTextBlock::StaticClass());
    if(text || rich) {
        struct Params { SDK::FText text; } p{SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(label))};
        return Invoke(root,text ? "TextBlock" : "RichTextBlock","SetText",&p);
    }
    if(!root->IsA(SDK::UPanelWidget::StaticClass()))return false;
    auto* panel=static_cast<SDK::UPanelWidget*>(root);
    if(panel->Slots.Num()>128)return false;
    bool changed=false;
    for(auto* slot:panel->Slots)if(slot)changed=Label(slot->Content,label,depth+1)||changed;
    return changed;
}
struct HiddenItem { SDK::UWidget* widget;bool reserve; };
inline void CollectHidden(SDK::UWidget* root,SDK::UDiscords_C* widget,
    std::vector<HiddenItem>& hidden,unsigned depth=0) {
    if(!root || depth>20)return;
    if(root->IsA(SDK::UButton::StaticClass()) && root!=widget->Back &&
        root!=widget->Discord && root!=widget->NAPSOEVO)hidden.push_back({root,true});
    std::string text;
    if(root->IsA(SDK::UTextBlock::StaticClass())) {
        auto* block=static_cast<SDK::UTextBlock*>(root);
        if(block->Text.TextData)text=block->Text.ToString();
    } else if(root->IsA(SDK::URichTextBlock::StaticClass())) {
        auto* block=static_cast<SDK::URichTextBlock*>(root);
        if(block->Text.TextData)text=block->Text.ToString();
    }
    if(PsoCommunityPolicy::Disclaimer(text)) {
        auto* parent=root->Slot ? root->Slot->Parent : nullptr;
        if(parent && parent->IsA(SDK::UContentWidget::StaticClass()) && parent->Slots.Num()==1)
            hidden.push_back({parent,false});
        else hidden.push_back({root,false});
    }
    if(!root->IsA(SDK::UPanelWidget::StaticClass()))return;
    auto* panel=static_cast<SDK::UPanelWidget*>(root);
    if(panel->Slots.Num()>128)return;
    for(auto* slot:panel->Slots)if(slot)CollectHidden(slot->Content,widget,hidden,depth+1);
}
inline void AlignTop(SDK::UButton* official,SDK::UButton* league) {
    if(!official || !league || !official->Slot || !league->Slot)return;
    auto* type=SDK::UCanvasPanelSlot::StaticClass();
    if(!type || !official->Slot->IsA(type) || !league->Slot->IsA(type))return;
    const auto& left=static_cast<SDK::UCanvasPanelSlot*>(official->Slot)->LayoutData;
    auto right=static_cast<SDK::UCanvasPanelSlot*>(league->Slot)->LayoutData;

    static_assert(sizeof(SDK::FAnchors)==sizeof(PsoCommunityPolicy::Anchors));
    PsoCommunityPolicy::Anchors leftAnchors{},rightAnchors{};
    std::memcpy(&leftAnchors,&left.Anchors,sizeof(leftAnchors));
    std::memcpy(&rightAnchors,&right.Anchors,sizeof(rightAnchors));
    rightAnchors=PsoCommunityPolicy::AlignVertical(leftAnchors,rightAnchors);
    std::memcpy(&right.Anchors,&rightAnchors,sizeof(rightAnchors));
    right.Offsets.Top=left.Offsets.Top;
    right.Offsets.Bottom=left.Offsets.Bottom;
    Invoke(league->Slot,"CanvasPanelSlot","SetLayout",&right);
}
inline void Tick() {

    static ULONGLONG next=0;
    if(GetTickCount64()<next)return;
    next=GetTickCount64()+1000;

    auto* world=SDK::UWorld::GetWorld();
    if(!world || !world->OwningGameInstance)return;
    SDK::UMainMenu_C* menu=nullptr;
    for(auto* player:world->OwningGameInstance->LocalPlayers) {
        auto* controller=player ? player->PlayerController : nullptr;
        auto* hud=controller ? controller->MyHUD : nullptr;
        menu=static_cast<SDK::UMainMenu_C*>(ObjectField(hud,"MainMenu",SDK::UMainMenu_C::StaticClass()));
        if(menu)break;
    }
    if(!Live(menu)) {PsoRelay::Diagnostic("CommunityDiscords","WAITING_LIVE_MAIN_MENU");return;}
    SDK::UDiscords_C* widget=static_cast<SDK::UDiscords_C*>(
        ObjectField(menu,"Discords",SDK::UDiscords_C::StaticClass()));
    if(!Live(widget)) {PsoRelay::Diagnostic("CommunityDiscords","WAITING_MAIN_MENU_DISCORDS");return;}
    SDK::UWidget* root=widget->WidgetTree ? widget->WidgetTree->RootWidget : widget->Canvas;
    std::vector<HiddenItem> hidden;
    if(root)CollectHidden(root,widget,hidden);

    SDK::UButton* obsolete[]={widget->Discord_1,widget->Discord_2,widget->Discord_3,
        widget->Discord_4,widget->Discord_5,widget->EU_VETERANSLEAGUE,widget->EUPSAF,
        widget->KOREA,widget->OCE,widget->SAURAGUAY,widget->SOUTHEASTASIA,widget->TURKIYE};
    for(auto* button:obsolete)HideReserved(button);

    for(const auto& item:hidden) {
        if(item.reserve)HideReserved(item.widget);
        else Show(item.widget,false);
    }
    const bool official=Bind(widget,widget->Discord,&Official);
    const bool league=Bind(widget,widget->NAPSOEVO,&League);
    const bool officialLabel=Label(widget->Discord,PsoCommunityPolicy::OfficialLabel);
    const bool leagueLabel=Label(widget->NAPSOEVO,PsoCommunityPolicy::LeagueLabel);
    AlignTop(widget->Discord,widget->NAPSOEVO);
    Show(widget->Discord,official && officialLabel);
    Show(widget->NAPSOEVO,league && leagueLabel);
    PsoRelay::Diagnostic("CommunityDiscords",official && officialLabel && league && leagueLabel ?
        "V4_NATIVE_ROWS_AND_BLANK_SPACE_READY" : "V4_BINDING_OR_LABEL_MISMATCH");
    PsoRelay::Diagnostic("CommunityDiscordOfficialBinding",official ? "READY" : "MISMATCH");
    PsoRelay::Diagnostic("CommunityDiscordLeagueBinding",league ? "READY" : "MISMATCH");
}
}
