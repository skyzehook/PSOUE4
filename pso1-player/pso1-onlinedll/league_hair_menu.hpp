#pragma once
#include "SDK/UMG_classes.hpp"
#include "SDK/UMG_parameters.hpp"
#include "SDK/PlayerCustomization_classes.hpp"
#include "SDK/MM_Character_parameters.hpp"
#include "SDK/MM_HUD_New_classes.hpp"
#include "SDK/MainMenu_classes.hpp"
#include "league_hair_policy.hpp"
#include <array>

namespace PsoLeagueHairMenu {
using namespace PsoLeagueHair;
using namespace PsoLeagueHairPolicy;
struct Card {
    int style;
    const wchar_t* label;
    SDK::UCheckBox* choice = nullptr; int choiceIndex = -1;
    SDK::USizeBox* box = nullptr; int boxIndex = -1;
};
struct View {
    SDK::UPlayerCustomization_C* widget = nullptr; int widgetIndex = -1;
    SDK::UWidget* templateCard = nullptr; int templateIndex = -1;
    std::array<Card, CustomCount - 1> cards{{{Hair01, L"Half Blonde"}, {Hair02, L"Half Dark Long Hair"},
        {FirstTintedStyle + 0, L"Short Messy Spikes"}, {FirstTintedStyle + 1, L"Texture Crown Cut"}, {FirstTintedStyle + 3, L"Side-Swept Fringe"}, {FirstTintedStyle + 4, L"Voluminous Shag"}, {FirstTintedStyle + 5, L"Classic Layered Crop"}, {FirstTintedStyle + 6, L"Flowing Curtain Cut"},
        {CustomStyle, L"League Dreads"}}};
    int lastStyle = 0;
    int previousNative = 0;
};
inline View view;
inline void Status(const char* value) { PsoRelay::Diagnostic("LeagueHairMenu", value); }
inline SDK::UPanelWidget* Parent(SDK::UWidget* widget) {
    SDK::Params::Widget_GetParent p{};
    return Invoke(widget, "Widget", "GetParent", &p) ? p.ReturnValue : nullptr;
}
inline bool WidgetVisible(SDK::UWidget* widget) {
    SDK::Params::Widget_IsVisible p{};
    return Invoke(widget,"Widget","IsVisible",&p)&&p.ReturnValue;
}
inline bool PathVisible(SDK::UWidget* widget) {
    for (int depth = 0; widget && depth < 24; ++depth) {
        if (!WidgetVisible(widget) || widget->RenderOpacity <= 0.001f) return false;
        auto* parent = Parent(widget);
        if (parent && parent->IsA(SDK::UWidgetSwitcher::StaticClass())) {
            SDK::Params::WidgetSwitcher_GetActiveWidget active{};
            if (!Invoke(parent,"WidgetSwitcher","GetActiveWidget",&active) || active.ReturnValue != widget) return false;
        }
        widget = parent;
    }
    return true;
}
inline bool Active() {
    return Live(view.widget, view.widgetIndex) && view.widget->Canvas &&
        PathVisible(view.widget) && PathVisible(view.widget->Canvas);
}
inline SDK::UWidget* Child(SDK::UPanelWidget* panel, int index) {
    SDK::Params::PanelWidget_GetChildAt p{}; p.Index_0 = index;
    return Invoke(panel,"PanelWidget","GetChildAt",&p) ? p.ReturnValue : nullptr;
}
inline int Count(SDK::UPanelWidget* panel) {
    SDK::Params::PanelWidget_GetChildrenCount p{};
    return Invoke(panel,"PanelWidget","GetChildrenCount",&p) ? p.ReturnValue : -1;
}
inline bool Contains(SDK::UWidget* root, SDK::UWidget* target, int depth = 0) {
    if (root == target) return true;
    if (!root || depth > 8 || !root->IsA(SDK::UPanelWidget::StaticClass())) return false;
    auto* panel = static_cast<SDK::UPanelWidget*>(root); const int count = Count(panel);
    if (count < 0 || count > 128) return false;
    for (int i=0;i<count;++i) if (Contains(Child(panel,i),target,depth+1)) return true;
    return false;
}
inline SDK::UObject* Spawn(SDK::UClass* type, SDK::UObject* outer) {
    SDK::Params::GameplayStatics_SpawnObject p{}; p.ObjectClass = type; p.Outer_0 = outer;
    if (!type || !Invoke(SDK::UGameplayStatics::GetDefaultObj(),"GameplayStatics","SpawnObject",&p)) return nullptr;
    return p.ReturnValue;
}
inline SDK::UPanelSlot* Add(SDK::UPanelWidget* parent, SDK::UWidget* widget) {
    SDK::Params::PanelWidget_AddChild p{}; p.Content=widget;
    return Invoke(parent,"PanelWidget","AddChild",&p) ? p.ReturnValue : nullptr;
}
inline void RemoveCard() {
    for (const auto& card : view.cards) {
        if (Live(card.box, card.boxIndex)) Invoke(card.box, "Widget", "RemoveFromParent", nullptr);
    }
    view={};
}
inline bool Checked(SDK::UCheckBox* checkbox) {
    SDK::Params::CheckBox_IsChecked p{};
    return Invoke(checkbox,"CheckBox","IsChecked",&p) && p.ReturnValue;
}
inline void Check(SDK::UCheckBox* checkbox,bool checked) {
    SDK::Params::CheckBox_SetIsChecked p{};p.InIsChecked=checked;
    Invoke(checkbox,"CheckBox","SetIsChecked",&p);
}

inline bool DraftChanged(int desiredStyle) {
    auto* widget=view.widget;
    if(!Live(widget,view.widgetIndex))return false;
    const int previousStyle=Style(widget->SP_PlayerAppearance);
    const auto hairColor=widget->SP_PlayerAppearance.HairColor_123_0D81A3E14415E797E47550A171D62F35;

    const char* event=previousStyle==6
        ?"BndEvt__PlayerCustomization_HairStyle_5_K2Node_ComponentBoundEvent_41_OnButtonClickedEvent__DelegateSignature"
        :"BndEvt__PlayerCustomization_HairStyle_6_K2Node_ComponentBoundEvent_42_OnButtonClickedEvent__DelegateSignature";
    auto* function=widget->Class?widget->Class->GetFunction("PlayerCustomization_C",event):nullptr;
    const bool notified=function&&!(function->FunctionFlags&0x40);
    if(notified)widget->ProcessEvent(function,nullptr);
    Style(widget->SP_PlayerAppearance,desiredStyle);
    widget->SP_PlayerAppearance.HairColor_123_0D81A3E14415E797E47550A171D62F35=hairColor;
    if(widget->MM_Character){
        Style(widget->MM_Character->SP_PlayerAppearance,desiredStyle);
        widget->MM_Character->SP_PlayerAppearance.HairColor_123_0D81A3E14415E797E47550A171D62F35=hairColor;
    }
    SDK::Params::Widget_SetIsEnabled enable{};enable.bInIsEnabled=true;
    const bool saveEnabled=widget->Save&&Invoke(widget->Save,"Widget","SetIsEnabled",&enable);
    if(widget->Cancel)Invoke(widget->Cancel,"Widget","SetIsEnabled",&enable);
    SDK::Params::Widget_GetIsEnabled current{};
    const bool ready=saveEnabled&&Invoke(widget->Save,"Widget","GetIsEnabled",&current)&&current.ReturnValue;
    Status(ready?(notified?"V4_NATIVE_CHANGE_SAVE_ENABLED":"V4_SAVE_ENABLED_NATIVE_NOTIFY_MISSING"):"V4_SAVE_BUTTON_NOT_ENABLED");
    return true;
}
inline bool Allowed(SDK::UWorld* world) {
    auto* base=world?world->OwningGameInstance:nullptr;
    if(!base||!base->IsA(SDK::UPSO_GameInstance_C::StaticClass()))return false;
    return PsoRewards::Hair(static_cast<SDK::UPSO_GameInstance_C*>(base)->SteamID.ToString());
}
inline void Sync(int style) {
    view.lastStyle = style;
    if (!Selected(style)) view.previousNative = style;
    for (const auto& card : view.cards) {
        if (Live(card.choice, card.choiceIndex)) Check(card.choice, card.style == style);
    }
}
inline void Poll() {
    if (!Active()) return;
    const int current = Style(view.widget->SP_PlayerAppearance);
    if (current != view.lastStyle) { Sync(current); return; }

    int next = current == RemovedStyle ? 1 : current;
    for (const auto& card : view.cards) {
        if (!Live(card.choice, card.choiceIndex) || (card.style == CustomStyle && !Allowed(SDK::UWorld::GetWorld()))) continue;
        if (Checked(card.choice) == (card.style == current)) continue;
        next = card.style == current ? view.previousNative : card.style;
        if (next == card.style) break;
    }
    if (next == current || !DraftChanged(next)) return;
    Sync(next);
    if (!Selected(next) && view.widget->MM_Character) {
        SDK::Params::MM_Character_C_UpdateHairAppearance p{};
        p.HairStyle=next;p.HairColor=view.widget->SP_PlayerAppearance.HairColor_123_0D81A3E14415E797E47550A171D62F35;
        auto* actor=view.widget->MM_Character;
        if(auto* fn=actor->Class->GetFunction("MM_Character_C","UpdateHairAppearance"))actor->ProcessEvent(fn,&p);
    }
}
inline SDK::UTexture2D* Portrait(SDK::UWorld* world) {
    const auto file=PsoRelay::ExeDirectory()/L"PSOCosmetics"/L"LeagueDreads.png";
    std::error_code error;
    if(!std::filesystem::is_regular_file(file,error)||error)return nullptr;
    SDK::Params::KismetRenderingLibrary_ImportFileAsTexture2D p{};
    p.WorldContextObject=world;const auto path=file.wstring();p.Filename=SDK::FString(path.c_str());
    if(!Invoke(SDK::UKismetRenderingLibrary::GetDefaultObj(),"KismetRenderingLibrary","ImportFileAsTexture2D",&p))return nullptr;
    return p.ReturnValue;
}
inline SDK::FSlateBrush Brush(SDK::FSlateBrush source,SDK::UTexture2D* texture,float width,float height,bool selected) {
    source.ResourceObject=texture;source.ImageSize.X=width;source.ImageSize.Y=height;
    source.DrawAs=texture?SDK::ESlateBrushDrawType::Image:SDK::ESlateBrushDrawType::Box;
    source.TintColor.ColorUseRule=SDK::ESlateColorStylingMode::UseColor_Specified;
    source.TintColor.SpecifiedColor.R=selected?0.70f:1.0f;
    source.TintColor.SpecifiedColor.G=selected?0.85f:1.0f;
    source.TintColor.SpecifiedColor.B=1.0f;source.TintColor.SpecifiedColor.A=1.0f;
    return source;
}
inline bool Place(SDK::UPanelSlot* slot,SDK::UPanelSlot* previous,float width,float height) {
    if(!slot||!previous)return false;
    if(slot->IsA(SDK::UHorizontalBoxSlot::StaticClass())&&previous->IsA(SDK::UHorizontalBoxSlot::StaticClass())){
        auto* old=static_cast<SDK::UHorizontalBoxSlot*>(previous);
        SDK::Params::HorizontalBoxSlot_SetPadding padding{};padding.InPadding=old->Padding;
        SDK::Params::HorizontalBoxSlot_SetSize size{};size.InSize=old->Size;
        Invoke(slot,"HorizontalBoxSlot","SetPadding",&padding);Invoke(slot,"HorizontalBoxSlot","SetSize",&size);return true;
    }
    if(slot->IsA(SDK::UUniformGridSlot::StaticClass())&&previous->IsA(SDK::UUniformGridSlot::StaticClass())){
        auto* old=static_cast<SDK::UUniformGridSlot*>(previous);
        SDK::Params::UniformGridSlot_SetRow row{};row.InRow=old->Row;
        SDK::Params::UniformGridSlot_SetColumn column{};column.InColumn=old->Column+1;
        Invoke(slot,"UniformGridSlot","SetRow",&row);Invoke(slot,"UniformGridSlot","SetColumn",&column);return true;
    }
    if(slot->IsA(SDK::UGridSlot::StaticClass())&&previous->IsA(SDK::UGridSlot::StaticClass())){
        auto* old=static_cast<SDK::UGridSlot*>(previous);
        SDK::Params::GridSlot_SetRow row{};row.InRow=old->Row;
        SDK::Params::GridSlot_SetColumn column{};column.InColumn=old->Column+old->ColumnSpan;
        Invoke(slot,"GridSlot","SetRow",&row);Invoke(slot,"GridSlot","SetColumn",&column);return true;
    }
    if(slot->IsA(SDK::UCanvasPanelSlot::StaticClass())&&previous->IsA(SDK::UCanvasPanelSlot::StaticClass())){
        auto* old=static_cast<SDK::UCanvasPanelSlot*>(previous);
        SDK::Params::CanvasPanelSlot_SetLayout layout{};layout.InLayoutData=old->LayoutData;
        layout.InLayoutData.Offsets.Left += width+8.0f;
        layout.InLayoutData.Offsets.Right=width;layout.InLayoutData.Offsets.Bottom=height;
        return Invoke(slot,"CanvasPanelSlot","SetLayout",&layout);
    }
    return slot->IsA(SDK::UWrapBoxSlot::StaticClass())||slot->IsA(SDK::UScrollBoxSlot::StaticClass());
}
inline bool InstallCard(SDK::UWorld* world, SDK::UPlayerCustomization_C* widget,
    SDK::UPanelWidget* row, SDK::UWidget* previous, float width, float height, Card& card) {
    auto* object=Spawn(SDK::UCheckBox::StaticClass(),widget->WidgetTree);
    if(!object||!object->IsA(SDK::UCheckBox::StaticClass())){Status("CHECKBOX_CREATE_FAILED");return false;}
    auto* checkbox=static_cast<SDK::UCheckBox*>(object);
    auto* texture=card.style == CustomStyle ? Portrait(world) : nullptr;
    const auto& old=widget->HairStyle_6->WidgetStyle;
    auto& style=checkbox->WidgetStyle;style.CheckBoxType=SDK::ESlateCheckBoxType::ToggleButton;
    style.UncheckedImage=Brush(old.Normal,texture,width,height,false);
    style.UncheckedHoveredImage=Brush(old.Hovered,texture,width,height,false);
    style.UncheckedPressedImage=Brush(old.Pressed,texture,width,height,true);
    style.CheckedImage=Brush(old.Normal,texture,width,height,true);
    style.CheckedHoveredImage=Brush(old.Hovered,texture,width,height,true);
    style.CheckedPressedImage=Brush(old.Pressed,texture,width,height,true);
    style.Padding={};
    SDK::Params::Widget_SetToolTipText tooltip{};
    tooltip.InToolTipText=SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(card.label));
    Invoke(checkbox,"Widget","SetToolTipText",&tooltip);
    if(!texture){
        auto* labelObject=Spawn(SDK::UTextBlock::StaticClass(),widget->WidgetTree);
        if(labelObject&&labelObject->IsA(SDK::UTextBlock::StaticClass())){
            auto* label=static_cast<SDK::UTextBlock*>(labelObject);
            label->WrapTextAt = width - 12.0f;
            SDK::Params::TextBlock_SetText text{};text.InText=SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(card.label));
            Invoke(label,"TextBlock","SetText",&text);Add(checkbox,label);
        }
    }
    auto* boxObject=Spawn(SDK::USizeBox::StaticClass(),widget->WidgetTree);
    if(!boxObject||!boxObject->IsA(SDK::USizeBox::StaticClass())){Status("CARD_CREATE_FAILED");return false;}
    auto* box=static_cast<SDK::USizeBox*>(boxObject);
    SDK::Params::SizeBox_SetWidthOverride w{};w.InWidthOverride=width;
    SDK::Params::SizeBox_SetHeightOverride h{};h.InHeightOverride=height;
    Invoke(box,"SizeBox","SetWidthOverride",&w);Invoke(box,"SizeBox","SetHeightOverride",&h);
    if(!Add(box,checkbox)){Status("CARD_CONTENT_FAILED");return false;}
    auto* slot=Add(row,box);
    if(!Place(slot,previous->Slot,width,height)){Invoke(box,"Widget","RemoveFromParent",nullptr);Status("HAIR_ROW_LAYOUT_UNSUPPORTED");return false;}
    card.choice = checkbox; card.choiceIndex = checkbox->Index;
    card.box = box; card.boxIndex = box->Index;
    return true;
}
inline bool Install(SDK::UWorld* world,SDK::UPlayerCustomization_C* widget) {
    if(!widget->WidgetTree||!widget->HairStyle_6||!widget->HairStyle_5)return false;
    SDK::UWidget* last=widget->HairStyle_6;SDK::UPanelWidget* row=nullptr;
    for(int depth=0;last&&depth<8;++depth){
        auto* parent=Parent(last);if(!parent)break;
        if(Count(parent)>=2&&Contains(parent,widget->HairStyle_5)){row=parent;break;}
        last=parent;
    }
    if(!row||!last||!last->Slot){Status("HAIR_ROW_NOT_FOUND");return false;}
    SDK::Params::Widget_GetDesiredSize desired{};Invoke(last,"Widget","GetDesiredSize",&desired);
    const auto size=[](float v){return std::isfinite(v)&&v>=80&&v<=512?v:180.0f;};
    const float width=size(desired.ReturnValue.X),height=size(desired.ReturnValue.Y);
    auto* previous = last;
    for (auto& card : view.cards) {
        if (!InstallCard(world, widget, row, previous, width, height, card)) return false;
        previous = card.box;
    }
    view.widget = widget; view.widgetIndex = widget->Index;
    view.templateCard = last; view.templateIndex = last->Index;
    Sync(Style(widget->SP_PlayerAppearance));
    return true;
}
inline SDK::UPSO_GameInstance_C* Instance(SDK::UWorld* world) {
    auto* instance=world?world->OwningGameInstance:nullptr;
    return instance&&instance->IsA(SDK::UPSO_GameInstance_C::StaticClass())?static_cast<SDK::UPSO_GameInstance_C*>(instance):nullptr;
}
inline void Discover(SDK::UWorld* world) {
    auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);
    auto* hud=pc?pc->MyHUD:nullptr;
    SDK::UPlayerCustomization_C* widget=nullptr;
    if(hud&&hud->IsA(SDK::AMM_HUD_New_C::StaticClass())){
        auto* menu=static_cast<SDK::AMM_HUD_New_C*>(hud)->MainMenu;
        widget=menu?menu->PlayerCustomization:nullptr;
    }
    if(!widget||!widget->IsA(SDK::UPlayerCustomization_C::StaticClass())){
        RemoveCard();Status("WAITING_MAIN_MENU_CUSTOMIZATION");return;
    }
    const bool cardsLive = std::all_of(view.cards.begin(), view.cards.end(), [](const Card& card) {
        return Live(card.choice, card.choiceIndex) && Live(card.box, card.boxIndex);
    });
    if(!Live(view.widget,view.widgetIndex)||view.widget!=widget||!cardsLive){
        static ULONGLONG nextAttempt=0;
        const auto now=GetTickCount64();
        if(now<nextAttempt)return;
        nextAttempt=now+5000;
        RemoveCard();
        if (!Install(world, widget)) { RemoveCard(); return; }
    }
    if (Live(view.templateCard, view.templateIndex)) {
        const bool dreadsAllowed = Allowed(world);
        for (const auto& card : view.cards) {
            SDK::Params::Widget_SetVisibility p{};
            p.InVisibility = card.style == CustomStyle && !dreadsAllowed
                ? SDK::ESlateVisibility::Collapsed : view.templateCard->Visibility;
            Invoke(card.box, "Widget", "SetVisibility", &p);
        }
    }
    auto* instance=Instance(world);
    PsoRelay::Diagnostic("LeagueHairSavedStyle",instance?std::to_string(Style(instance->SP_PlayerAppearance)):"NO_GAME_INSTANCE");
    PsoRelay::Diagnostic("LeagueHairDraftStyle",std::to_string(Style(widget->SP_PlayerAppearance)));
}
inline int PreviewStyle(SDK::AMM_Character_C* preview,SDK::UWorld* world) {
    if(Active()&&view.widget->MM_Character==preview)return Style(view.widget->SP_PlayerAppearance);
    auto* instance=Instance(world);
    return instance?Style(instance->SP_PlayerAppearance):Style(preview->SP_PlayerAppearance);
}
}
