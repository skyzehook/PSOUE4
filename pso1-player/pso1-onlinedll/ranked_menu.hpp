#pragma once

#include "face_mask.hpp"
#include "ranked_invite.hpp"
#include <future>
#include <charconv>
#include <ctime>
#include "SDK/SteamCore_classes.hpp"
#include "SDK/SteamCore_parameters.hpp"
#include "SDK/MP_TeamSheet_classes.hpp"
#include "SDK/MainMenuStartScreen_classes.hpp"
#include "SDK/CustomLobbies_classes.hpp"

namespace PsoRankedMenu {
using namespace PsoLeagueHairMenu;
using PsoMask::WidgetRef;

inline constexpr wchar_t inviteHint[] = L"Invite your friends through the Steam Overlay.";
inline WidgetRef navigation, panel, closeControl, inviteControl, inviteStatus, searchControl;
inline SDK::UMainMenuStartScreen_C* installedScreen = nullptr;
inline int installedIndex = -1;
inline bool panelOpen = false;
inline std::array<WidgetRef,3> names, roles, emptySlots;
inline int soloRole = 0;
inline PsoRankedInvite::Party lastRoster;
inline constexpr const wchar_t* roleNames[] = {L"LM",L"RM",L"GK"};

template<class T>
T* Make(SDK::UWidgetTree* tree) {
    return static_cast<T*>(Spawn(T::StaticClass(), tree));
}

inline bool Region(SDK::UCanvasPanel* canvas, SDK::UWidget* widget, float l, float t, float r, float b, int z = 0) {
    auto* slot = Add(canvas, widget);
    if (!slot || !slot->IsA(SDK::UCanvasPanelSlot::StaticClass())) return false;
    SDK::Params::CanvasPanelSlot_SetLayout layout{};
    layout.InLayoutData.Anchors = {{l, t}, {r, b}};

    return Invoke(slot, "CanvasPanelSlot", "SetLayout", &layout) &&
           Invoke(slot, "CanvasPanelSlot", "SetZOrder", &z);
}

inline void Text(SDK::UWidget* widget, const SDK::FString& value) {
    SDK::Params::TextBlock_SetText text{SDK::UKismetTextLibrary::Conv_StringToText(value)};
    Invoke(widget, "TextBlock", "SetText", &text);
}

inline SDK::UTextBlock* Label(SDK::UWidgetTree* tree, SDK::UTextBlock* sample, const wchar_t* value,
                             int size, SDK::FLinearColor color) {
    auto* label = Make<SDK::UTextBlock>(tree);
    if (!label) return nullptr;
    if (sample) label->Font = sample->Font;
    label->Font.Size = size;
    label->ColorAndOpacity.SpecifiedColor = color;
    label->ColorAndOpacity.ColorUseRule = SDK::ESlateColorStylingMode::UseColor_Specified;
    label->Justification = SDK::ETextJustify::Center;
    Text(label, SDK::FString(value));
    return label;
}

inline bool Block(SDK::UWidgetTree* tree, SDK::UCanvasPanel* canvas, SDK::FSlateBrush brush,
                  SDK::FLinearColor color, float l, float t, float r, float b) {
    auto* image = Make<SDK::UImage>(tree);
    if (!image) return false;
    brush.ResourceObject = nullptr;
    brush.DrawAs = SDK::ESlateBrushDrawType::Box;
    SDK::Params::Image_SetBrush style{brush};
    SDK::Params::Image_SetColorAndOpacity tint{color};
    return Invoke(image, "Image", "SetBrush", &style) &&
           Invoke(image, "Image", "SetColorAndOpacity", &tint) && Region(canvas, image, l, t, r, b);
}

inline SDK::UComboBoxString* Dropdown(SDK::UWidgetTree* tree, std::initializer_list<const wchar_t*> values) {
    auto* combo = Make<SDK::UComboBoxString>(tree);
    if (!combo) return nullptr;
    for (const auto* value : values) {
        SDK::Params::ComboBoxString_AddOption option{SDK::FString(value)};
        Invoke(combo, "ComboBoxString", "AddOption", &option);
    }
    SDK::Params::ComboBoxString_SetSelectedOption selected{SDK::FString(*values.begin())};
    Invoke(combo, "ComboBoxString", "SetSelectedOption", &selected);
    return combo;
}

inline bool BuildPanel(SDK::UMainMenuStartScreen_C* screen, SDK::UPlayerCustomization_C* style) {
    auto* tree = screen->WidgetTree;
    if (!tree->RootWidget || !tree->RootWidget->IsA(SDK::UCanvasPanel::StaticClass())) return false;
    auto* canvas = Make<SDK::UCanvasPanel>(tree);
    if (!canvas) return false;
    const SDK::FLinearColor navy{.015f, .045f, .12f, 1.f};
    const SDK::FLinearColor ink{.02f, .08f, .23f, 1.f};
    const SDK::FLinearColor white{.93f, .96f, 1.f, 1.f};
    auto brush = screen->CustomLobbies->WidgetStyle.Normal;
    brush.TintColor.ColorUseRule = SDK::ESlateColorStylingMode::UseColor_Specified;
    brush.TintColor.SpecifiedColor = {1.f, 1.f, 1.f, 1.f};
    auto box = [&](SDK::FLinearColor c, float l, float t, float r, float b) {
        return Block(tree, canvas, brush, c, l, t, r, b);
    };
    auto title = [&](const wchar_t* value, int size, SDK::FLinearColor c, float l, float t, float r, float b) {
        return Region(canvas, Label(tree, style->BallTabButtonText, value, size, c), l,t,r,b);
    };
    if (!box(white,0,0,1,1) || !box(navy,0,0,1,.15f) ||
        !title(L"Ranked Matchmaking",30,white,.03f,.035f,.60f,.12f)) return false;
    auto centered = [&](SDK::UTextBlock* label, float left, float top, float right, float bottom) {
        auto* center = Make<SDK::USizeBox>(tree);
        if (!center || !label) return false;
        SDK::Params::SizeBoxSlot_SetVerticalAlignment vertical{};
        vertical.InVerticalAlignment = SDK::EVerticalAlignment::VAlign_Center;
        return Invoke(Add(center,label),"SizeBoxSlot","SetVerticalAlignment",&vertical) &&
               Region(canvas,center,left,top,right,bottom);
    };
    for (int i = 0; i < 3; ++i) {
        const float top = .20f + i * .135f;
        auto* name = Label(tree,style->BallTabButtonText,L"Player",19,ink);
        auto* empty = Label(tree,style->BallTabButtonText,L"Open party slot",16,ink);
        auto* role = Dropdown(tree,{L"LM",L"RM",L"GK"});
        if (!box({.78f,.85f,.95f,1.f},.035f,top,.49f,top+.112f) ||
            !centered(name,.055f,top,.32f,top+.112f) ||
            !centered(empty,.035f,top,.49f,top+.112f) ||
            !Region(canvas,role,.34f,top+.018f,.47f,top+.094f)) return false;
        names[i].Set(name);
        emptySlots[i].Set(empty);
        roles[i].Set(role);
    }
    auto* status = Label(tree,style->BallTabButtonText,inviteHint,14,ink);
    bool wrapStatus = true;
    if (!Invoke(status,"TextBlock","SetAutoWrapText",&wrapStatus) ||
        !Region(canvas,status,.035f,.607f,.49f,.715f) ||
        !Region(canvas,Dropdown(tree,{L"TR (Istanbul)"}),.035f,.72f,.25f,.80f) ||
        !Region(canvas,Dropdown(tree,{L"3v3"}),.27f,.72f,.49f,.80f)) return false;
    auto* search = PsoMask::Toggle(style,L"Start Matchmaking",36.f);
    auto* invite = PsoMask::Toggle(style,L"Invite friends",36.f);
    if (!Region(canvas,search,.035f,.84f,.25f,.94f) || !Region(canvas,invite,.27f,.84f,.49f,.94f)) return false;
    searchControl.Set(search);

    auto* preview = Make<SDK::UImage>(tree);
    auto* arena = PsoLeagueHair::LoadAsset(
        L"/Game/Assets/UI/MainMenu/MapPictures/MapPicture_ProspectArena.MapPicture_ProspectArena");
    if (!box(navy,.53f,.20f,.965f,.94f) ||
        !title(L"3v3",28,white,.55f,.23f,.945f,.33f)) return false;
    if (preview && arena && arena->IsA(SDK::UTexture2D::StaticClass())) {
        SDK::Params::Image_SetBrushFromTexture picture{};
        picture.Texture = static_cast<SDK::UTexture2D*>(arena);
        if (!Invoke(preview,"Image","SetBrushFromTexture",&picture) ||
            !Region(canvas,preview,.545f,.34f,.95f,.915f)) return false;
    }
    auto* close = PsoMask::Toggle(style,L"Close",36.f);
    if (!Region(canvas,close,.83f,.038f,.96f,.115f)) return false;

    auto* modal = Make<SDK::UCanvasPanel>(tree);
    auto* backdrop = Make<SDK::UButton>(tree);
    if (!modal || !backdrop) return false;
    backdrop->IsFocusable = false;
    brush.TintColor.SpecifiedColor = {0.f,0.f,0.f,.72f};
    brush.ResourceObject = nullptr;
    brush.DrawAs = SDK::ESlateBrushDrawType::Box;
    backdrop->WidgetStyle.Normal = brush;
    backdrop->WidgetStyle.Hovered = brush;
    backdrop->WidgetStyle.Pressed = brush;
    if (!Region(modal,backdrop,0,0,1,1) || !Region(modal,canvas,.14f,.15f,.86f,.86f,1) ||
        !Region(static_cast<SDK::UCanvasPanel*>(tree->RootWidget),modal,0,0,1,1,50)) return false;
    panel.Set(modal);
    closeControl.Set(close);
    inviteControl.Set(invite);
    inviteStatus.Set(status);
    PsoCommunityDiscords::Show(modal,false);
    return true;
}

inline SDK::UTextBlock* FindText(SDK::UWidget* widget, unsigned depth = 0) {
    if (!widget || depth > 8) return nullptr;
    if (widget->IsA(SDK::UTextBlock::StaticClass())) return static_cast<SDK::UTextBlock*>(widget);
    if (!widget->IsA(SDK::UPanelWidget::StaticClass())) return nullptr;
    for (auto* slot : static_cast<SDK::UPanelWidget*>(widget)->Slots) {
        if (slot) {
            if (auto* label = FindText(slot->Content,depth+1)) return label;
        }
    }
    return nullptr;
}

namespace Leaderboards {
struct Entry {
    std::uint64_t steamId = 0;
    int rank = 0;
    std::int64_t score = 0;
};
struct Row {
    std::array<WidgetRef,3> cells;
    WidgetRef avatar, profile;
    std::uint64_t steamId = 0;
};
inline constexpr int pageSize = 10;
inline WidgetRef launcher, modal, close, previous, next, refresh, indicator, emptyMessage;
inline std::array<Row,pageSize> rows;
inline Row personal;
struct Table {
    std::vector<Entry> standings;
    Entry personal;
    int page = 0, pages = 1;
    bool loaded = false;
};
inline Table table;
inline std::future<Table> tableRequest;
inline ULONGLONG nextSteamRefresh = 0;

inline Table FetchTable(int page, std::string steamId) {
    const auto response = PsoNet::PostJson(L"/api/ranked/leaderboards","{\"page\":" +
        PsoNet::JsonQuote(std::to_string(page)) + ",\"steamid\":" + PsoNet::JsonQuote(steamId) + "}");
    Table fresh;
    std::unordered_map<std::string,std::string> fields;
    if (response.status != 200 || !PsoNet::LoginJsonReader(response.body).Read(fields)) return fresh;
    std::istringstream rows(fields["rows"]), personal(fields["personal"]);
    std::istringstream(fields["page"]) >> fresh.page;
    std::istringstream(fields["pages"]) >> fresh.pages;
    Entry entry;
    while (fresh.standings.size() < 10 && rows >> entry.steamId >> entry.rank >> entry.score)
        fresh.standings.push_back(entry);
    personal >> fresh.personal.steamId >> fresh.personal.rank >> fresh.personal.score;
    fresh.loaded = true;
    return fresh;
}

inline void RequestTable(SDK::UWorld* world, int page) {
    if (tableRequest.valid()) return;
    const auto* instance = Instance(world);
    tableRequest = std::async(std::launch::async,FetchTable,page,
        instance ? instance->SteamID.ToString() : std::string{});
}
inline int page = 0;
inline bool open = false;

inline bool Consume(WidgetRef& control) {
    if (!control.Alive()) return false;
    auto* button = static_cast<SDK::UCheckBox*>(control.widget);
    if (!Checked(button)) return false;
    Check(button,false);
    return true;
}

inline void SetRow(Row& row, const Entry* entry, const wchar_t* unrankedName = L"") {
    const std::array<std::wstring,3> values{
        entry ? PsoRankedInvite::Name(entry->steamId) : unrankedName,
        entry ? std::to_wstring(entry->rank) : L"Unranked",
        entry ? std::to_wstring(entry->score) : L"0"
    };
    row.steamId = entry ? entry->steamId : 0;
    if (row.profile.Alive()) PsoCommunityDiscords::Show(row.profile.widget,row.steamId != 0 && !PsoRankedInvite::Guest(row.steamId));
    if (row.avatar.Alive()) {
        SDK::UTexture2D* texture = nullptr;
        if (row.steamId && !PsoRankedInvite::Guest(row.steamId)) {
            SDK::FSteamID id{};
            std::memcpy(&id,&row.steamId,sizeof(row.steamId));
            SDK::Params::Friends_RequestUserInformation info{id,false};
            auto* friends = SDK::UFriends::GetDefaultObj();
            Invoke(friends,"Friends","RequestUserInformation",&info);
            SDK::Params::Friends_GetSmallFriendAvatar avatar{id};
            if (Invoke(friends,"Friends","GetSmallFriendAvatar",&avatar)) texture = avatar.ReturnValue;
        }
        PsoCommunityDiscords::Show(row.avatar.widget,texture != nullptr);
        if (texture) {
            SDK::Params::Image_SetBrushFromTexture brush{texture,false};
            Invoke(row.avatar.widget,"Image","SetBrushFromTexture",&brush);
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!row.cells[i].Alive()) continue;
        Text(row.cells[i].widget,SDK::FString(values[i].c_str()));
        PsoCommunityDiscords::Show(row.cells[i].widget,entry || *unrankedName);
    }
}

inline void Render(SDK::UWorld* world) {
    const int pages = std::max(1,table.pages);
    page = std::clamp(table.page,0,pages-1);
    for (int i = 0; i < pageSize; ++i)
        SetRow(rows[i],static_cast<std::size_t>(i) < table.standings.size() ? &table.standings[i] : nullptr);
    auto* instance = Instance(world);
    const auto playerName = instance ? instance->PlayerName.ToWString() : std::wstring{};
    SetRow(personal,table.personal.steamId ? &table.personal : nullptr,
        playerName.empty() ? L"Your ranking" : playerName.c_str());
    const auto label = L"Page " + std::to_wstring(page+1) + L" / " + std::to_wstring(pages);
    Text(indicator.widget,SDK::FString(label.c_str()));
    if (emptyMessage.Alive())
        Text(emptyMessage.widget,SDK::FString(table.loaded ? L"No ranked results this season" : L"Leaderboard unavailable"));
    PsoCommunityDiscords::Show(emptyMessage.widget,table.standings.empty());
    bool hasPrevious = page > 0, hasNext = page+1 < pages;
    Invoke(previous.widget,"Widget","SetIsEnabled",&hasPrevious);
    Invoke(next.widget,"Widget","SetIsEnabled",&hasNext);
}

inline bool Build(SDK::UMainMenuStartScreen_C* screen, SDK::UPlayerCustomization_C* style) {
    auto* tree = screen->WidgetTree;
    if (!tree || !tree->RootWidget || !tree->RootWidget->IsA(SDK::UCanvasPanel::StaticClass())) return false;
    auto* canvas = Make<SDK::UCanvasPanel>(tree);
    auto* overlay = Make<SDK::UCanvasPanel>(tree);
    auto* backdrop = Make<SDK::UButton>(tree);
    if (!canvas || !overlay || !backdrop) return false;
    constexpr SDK::FLinearColor navy{.018f,.048f,.11f,1.f}, pale{.90f,.94f,.98f,1.f};
    constexpr SDK::FLinearColor ink{.025f,.060f,.14f,1.f}, white{.97f,.98f,1.f,1.f};
    auto brush = screen->CustomLobbies->WidgetStyle.Normal;
    brush.TintColor.ColorUseRule = SDK::ESlateColorStylingMode::UseColor_Specified;
    brush.TintColor.SpecifiedColor = {1.f,1.f,1.f,1.f};
    auto box = [&](SDK::FLinearColor color,float l,float t,float r,float b) {
        return Block(tree,canvas,brush,color,l,t,r,b);
    };
    auto label = [&](const wchar_t* value,int font,SDK::FLinearColor color,float l,float t,float r,float b) {
        auto* widget = Label(tree,style->BallTabButtonText,value,font,color);
        return widget && Region(canvas,widget,l,t,r,b) ? widget : nullptr;
    };
    auto button = [&](WidgetRef& ref,const wchar_t* title,float l,float t,float r,float b) {
        auto* widget = PsoMask::Toggle(style,title,30.f);
        if (!widget || !Region(canvas,widget,l,t,r,b)) return false;
        ref.Set(widget);
        return true;
    };
    if (!box(white,0,0,1,1) || !box(navy,0,0,1,.113f) ||
        !label(L"Leaderboards",26,white,.025f,.023f,.34f,.1f) ||
        !button(close,L"Close",.845f,.023f,.973f,.09f) ||
        !Region(canvas,Dropdown(tree,{L"Current Season"}),.027f,.135f,.31f,.201f) ||
        !label(L"Ranked Score",16,ink,.355f,.145f,.70f,.201f) ||
        !button(refresh,L"Refresh",.845f,.135f,.973f,.201f) ||
        !box(navy,.027f,.224f,.973f,.282f)) return false;

    constexpr float columns[] = {.035f,.48f,.71f,.965f};
    constexpr const wchar_t* headers[] = {L"Player",L"Rank",L"Score"};
    for (int i = 0; i < 3; ++i) {
        if (!label(headers[i],15,white,columns[i],.232f,columns[i+1],.28f)) return false;
    }
    auto buildRow = [&](Row& row,float top,float height,SDK::FLinearColor background) {
        if (!box(background,.027f,top,.973f,top+height)) return false;
        for (int i = 0; i < 3; ++i) {
            auto* cell = Label(tree,style->BallTabButtonText,L"",15,ink);
            auto* center = Make<SDK::USizeBox>(tree);
            if (!cell || !center) return false;
            SDK::Params::SizeBoxSlot_SetVerticalAlignment alignment{SDK::EVerticalAlignment::VAlign_Center};
            if (!Invoke(Add(center,cell),"SizeBoxSlot","SetVerticalAlignment",&alignment) ||
                !Region(canvas,center,columns[i],top,columns[i+1],top+height)) return false;
            row.cells[i].Set(cell);
        }
        auto* avatar = Make<SDK::UImage>(tree);
        if (!avatar || !Region(canvas,avatar,.040f,top+.004f,.065f,top+height-.004f,2)) return false;
        row.avatar.Set(avatar);
        auto* hit = Make<SDK::UCheckBox>(tree);
        if (!hit) return false;
        SDK::FSlateBrush transparent{};
        transparent.DrawAs = SDK::ESlateBrushDrawType::NoDrawType;
        hit->WidgetStyle.UncheckedImage = hit->WidgetStyle.UncheckedHoveredImage =
            hit->WidgetStyle.UncheckedPressedImage = hit->WidgetStyle.CheckedImage =
            hit->WidgetStyle.CheckedHoveredImage = hit->WidgetStyle.CheckedPressedImage = transparent;
        if (!Region(canvas,hit,columns[0],top,columns[1],top+height,3)) return false;
        row.profile.Set(hit);
        return true;
    };
    for (int i = 0; i < pageSize; ++i) {
        if (!buildRow(rows[i],.286f+i*.048f,.045f,i%2 ? white : pale)) return false;
    }
    auto* empty = label(L"No ranked results this season",18,ink,.16f,.48f,.84f,.55f);
    auto* pageLabel = label(L"Page 1 / 1",15,ink,.435f,.922f,.565f,.977f);
    if (!empty || !pageLabel || !buildRow(personal,.791f,.070f,{.81f,.88f,.96f,1.f}) ||
        !button(previous,L"Previous Page",.027f,.909f,.32f,.976f) ||
        !button(next,L"Next Page",.68f,.909f,.973f,.976f)) return false;
    emptyMessage.Set(empty);
    indicator.Set(pageLabel);

    brush.ResourceObject = nullptr;
    brush.DrawAs = SDK::ESlateBrushDrawType::Box;
    brush.TintColor.SpecifiedColor = {0.f,0.f,0.f,.7f};
    backdrop->IsFocusable = false;
    backdrop->WidgetStyle.Normal = backdrop->WidgetStyle.Hovered = backdrop->WidgetStyle.Pressed = brush;
    if (!Region(overlay,backdrop,0,0,1,1) || !Region(overlay,canvas,.14f,.10f,.86f,.90f,1) ||
        !Region(static_cast<SDK::UCanvasPanel*>(tree->RootWidget),overlay,0,0,1,1,51)) return false;
    modal.Set(overlay);
    PsoCommunityDiscords::Show(overlay,false);
    return true;
}

inline bool InstallButton(SDK::UButton* original, SDK::UPlayerCustomization_C* style) {
    auto* parent = Parent(original);
    if (!parent || !original->Slot || !original->Slot->IsA(SDK::UVerticalBoxSlot::StaticClass())) return false;
    auto* replacement = PsoMask::Toggle(style,L"Leaderboards",30.f);
    if (!replacement) return false;
    if (auto* text = FindText(replacement)) {
        if (auto* sample = FindText(original)) { text->Font = sample->Font; text->ColorAndOpacity = sample->ColorAndOpacity; }
    }
    auto* nativeSlot = static_cast<SDK::UVerticalBoxSlot*>(original->Slot);
    auto padding = nativeSlot->Padding;
    auto size = nativeSlot->Size;
    auto horizontal = nativeSlot->HorizontalAlignment;
    auto vertical = nativeSlot->VerticalAlignment;
    auto* slot = Add(parent,replacement);
    if (!slot) return false;
    Invoke(slot,"VerticalBoxSlot","SetPadding",&padding);
    Invoke(slot,"VerticalBoxSlot","SetSize",&size);
    Invoke(slot,"VerticalBoxSlot","SetHorizontalAlignment",&horizontal);
    Invoke(slot,"VerticalBoxSlot","SetVerticalAlignment",&vertical);
    PsoCommunityDiscords::Show(original,false);
    launcher.Set(replacement);
    return true;
}

inline void Reset() {
    launcher.Remove();
    modal.Remove();
    open = false;
    page = 0;
}

inline void Tick(SDK::UWorld* world, SDK::UMainMenuStartScreen_C* screen, SDK::UPlayerCustomization_C* style) {
    if (!screen->Leaderboards) return;
    if (!launcher.Alive()) {
        static ULONGLONG nextAttempt = 0;
        const auto now = GetTickCount64();
        if (now < nextAttempt) return;
        nextAttempt = now + 2000;
        if (!modal.Alive() && !Build(screen,style)) return;
        if (!InstallButton(screen->Leaderboards,style)) return;
    }
    if (Consume(launcher)) {
        open = true;
        RequestTable(world,0);
        Render(world);
        PsoCommunityDiscords::Show(modal.widget,true);
    }
    if (tableRequest.valid() && tableRequest.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        table = tableRequest.get();
        if (open) Render(world);
    }
    if (!open) return;
    for (auto& row : rows) {
        if (!Consume(row.profile) || !row.steamId || PsoRankedInvite::Guest(row.steamId)) continue;
        SDK::Params::Friends_ActivateGameOverlayToUser profile{};
        profile.Dialog = SDK::FString(L"steamid");
        std::memcpy(&profile.SteamID,&row.steamId,sizeof(row.steamId));
        Invoke(SDK::UFriends::GetDefaultObj(),"Friends","ActivateGameOverlayToUser",&profile);
    }
    if (GetTickCount64() >= nextSteamRefresh) {
        nextSteamRefresh = GetTickCount64()+2000;
        Render(world);
    }
    if (Consume(close)) {
        open = false;
        PsoCommunityDiscords::Show(modal.widget,false);
        return;
    }
    const bool back = Consume(previous), forward = Consume(next), reload = Consume(refresh);
    if (back || forward || reload) {
        RequestTable(world,page + static_cast<int>(forward) - static_cast<int>(back));
    }
}
}

inline bool InsertNavigation(SDK::UButton* reference, SDK::UCheckBox* toggle) {
    SDK::UWidget* anchor = reference;
    auto* row = Parent(anchor);
    while (row && !row->IsA(SDK::UHorizontalBox::StaticClass())) {
        anchor = row;
        row = Parent(anchor);
    }
    if (!row || !anchor->Slot || !row->IsA(SDK::UHorizontalBox::StaticClass()) ||
        row->Slots.Num() > 24 || !anchor->Slot->IsA(SDK::UHorizontalBoxSlot::StaticClass())) return false;
    struct Entry { SDK::UWidget* widget; SDK::FMargin padding; SDK::FSlateChildSize size;
                   SDK::EHorizontalAlignment horizontal; SDK::EVerticalAlignment vertical; };
    std::vector<Entry> suffix;
    for (auto* slot : row->Slots) {
        if (!slot || !slot->Content || !slot->IsA(SDK::UHorizontalBoxSlot::StaticClass())) return false;
        if (slot->Content != anchor && suffix.empty()) continue;
        auto* old = static_cast<SDK::UHorizontalBoxSlot*>(slot);
        suffix.push_back({slot->Content,old->Padding,old->Size,old->HorizontalAlignment,old->VerticalAlignment});
    }
    if (suffix.empty()) return false;
    auto place = [&](SDK::UWidget* widget, Entry entry) {
        auto* slot = Add(row,widget);
        return Invoke(slot,"HorizontalBoxSlot","SetPadding",&entry.padding) &&
               Invoke(slot,"HorizontalBoxSlot","SetSize",&entry.size) &&
               Invoke(slot,"HorizontalBoxSlot","SetHorizontalAlignment",&entry.horizontal) &&
               Invoke(slot,"HorizontalBoxSlot","SetVerticalAlignment",&entry.vertical);
    };
    for (const auto& entry : suffix) Invoke(entry.widget,"Widget","RemoveFromParent",nullptr);
    auto rankedSlot = suffix.front();
    rankedSlot.size.Value *= 1.10f;
    const bool added = place(toggle,rankedSlot);
    suffix.front().size.Value *= 1.28f;
    for (const auto& entry : suffix) place(entry.widget,entry);
    if (added) navigation.Set(toggle);
    else Invoke(toggle,"Widget","RemoveFromParent",nullptr);
    return added;
}

inline void UpdateRoster(SDK::UWorld* world) {
    auto roster = PsoRankedInvite::Roster();
    if (!roster.players[0] && roles[0].Alive()) {
        SDK::Params::ComboBoxString_GetSelectedIndex current{};
        if (Invoke(roles[0].widget,"ComboBoxString","GetSelectedIndex",&current) &&
            current.ReturnValue >= 0 && current.ReturnValue < 3) soloRole = current.ReturnValue;
    } else if (roster.owner && !lastRoster.players[0] && roster.roles[0] != soloRole) {
        PsoRankedInvite::Assign(roster,0,soloRole);
    }
    if (roster.owner && roster.players == lastRoster.players && roster.roles == lastRoster.roles) {
        for (int i = 0; i < 3; ++i) {
            if (!roster.players[i] || !roles[i].Alive()) continue;
            SDK::Params::ComboBoxString_GetSelectedIndex selected{};
            if (Invoke(roles[i].widget,"ComboBoxString","GetSelectedIndex",&selected) &&
                selected.ReturnValue >= 0 && selected.ReturnValue != roster.roles[i]) {
                PsoRankedInvite::Assign(roster,i,selected.ReturnValue);
                break;
            }
        }
    }
    auto* instance = Instance(world);
    for (int i = 0; i < 3; ++i) {
        if (!names[i].Alive() || !roles[i].Alive()) continue;
        if (roster.players[i]) {
            const auto name = PsoRankedInvite::Name(roster.players[i]);
            Text(names[i].widget,SDK::FString(name.c_str()));
            SDK::Params::ComboBoxString_SetSelectedOption choice{SDK::FString(roleNames[roster.roles[i]])};
            SDK::Params::ComboBoxString_GetSelectedIndex current{};
            if (Invoke(roles[i].widget,"ComboBoxString","GetSelectedIndex",&current) &&
                current.ReturnValue != roster.roles[i])
                Invoke(roles[i].widget,"ComboBoxString","SetSelectedOption",&choice);
        } else if (i == 0 && instance) {
            Text(names[i].widget,instance->PlayerName);
        }
        const bool occupied = i == 0 || roster.players[i];
        PsoCommunityDiscords::Show(names[i].widget,occupied);
        if (emptySlots[i].Alive()) PsoCommunityDiscords::Show(emptySlots[i].widget,!occupied);
        PsoCommunityDiscords::Show(roles[i].widget,occupied);
        bool writable = occupied && (roster.owner || !roster.players[0]);
        Invoke(roles[i].widget,"Widget","SetIsEnabled",&writable);
    }
    lastRoster = roster;
}

struct SearchResult {
    std::string state, count, team, position, ticket, endpoint;
    std::string banReason, banExpires;
};
enum class SearchMode { Start, Follow, Cancel, Status };
inline std::future<SearchResult> searchRequest;
inline SearchMode requestMode = SearchMode::Cancel;
inline PsoRankedInvite::Handle searchLobby = 0, searchLeader = 0;
inline PsoRankedInvite::Handle requestLobby = 0, requestLeader = 0;
inline bool searching = false;
inline bool cancelPending = false;
inline ULONGLONG nextSearchPoll = 0;
inline std::wstring searchStatus;
inline std::wstring rankedBanText;
inline std::time_t rankedBanUntil = 0;
inline std::string assignedTeam, assignedRole;
inline ULONGLONG assignmentExpires = 0, nextAssignmentAttempt = 0;
inline ULONGLONG keepPartyUntil = 0;

inline SearchResult RequestMatch(SearchMode mode, std::string id, std::string hostKey,
                                 std::string party, std::string position, std::string partyRoles,
                                 PsoRankedInvite::Handle lobby, PsoRankedInvite::Handle leader,
                                 std::wstring headers) {
    const bool cancel = mode == SearchMode::Cancel;
    const char* intent = mode == SearchMode::Follow ? "follow" : mode == SearchMode::Status ? "status" : "start";
    const auto body = "{\"steamid\":" + PsoNet::JsonQuote(id) + ",\"apikey\":" +
        PsoNet::JsonQuote(hostKey) + ",\"party\":" + PsoNet::JsonQuote(party) +
        ",\"position\":" + PsoNet::JsonQuote(position) +
        ",\"mode\":" + PsoNet::JsonQuote(intent) +
        ",\"lobby\":" + PsoNet::JsonQuote(lobby ? std::to_string(lobby) : "") +
        ",\"leader\":" + PsoNet::JsonQuote(leader ? std::to_string(leader) : id) +
        ",\"partyroles\":" + PsoNet::JsonQuote(partyRoles) + "}";
    const auto reply = PsoNet::PostJson(cancel ? L"/api/ranked/cancel" : L"/api/ranked/search",body,headers);
    std::unordered_map<std::string,std::string> fields;
    if (reply.status != 200 || !PsoNet::LoginJsonReader(reply.body).Read(fields))
        return {"unavailable"};
    SearchResult result{fields["state"],fields["searching"],fields["team"],fields["position"]};
    result.banReason = fields["reason"];
    result.banExpires = fields["expires"];
    if (result.state != "ready" || cancel || mode == SearchMode::Status) return result;

    const auto join = "{\"steamid\":" + PsoNet::JsonQuote(id) + ",\"apikey\":" +
        PsoNet::JsonQuote(hostKey) + ",\"region\":\"2\",\"gamesessionid\":" +
        PsoNet::JsonQuote(fields["roomid"]) + ",\"password\":" + PsoNet::JsonQuote(fields["password"]) + "}";
    const auto admission = PsoNet::PostJson(L"/PSO-JoinGameSession",join,headers);
    constexpr std::string_view prefix = "{\"JsonKey\":[\"";
    if (admission.status != 200 || !admission.body.starts_with(prefix) || !admission.body.ends_with("\"]}"))
        return {"joining"};
    const auto separator = admission.body.find("\",\"",prefix.size());
    if (separator == std::string::npos) return {"joining"};
    result.ticket = admission.body.substr(prefix.size(),separator-prefix.size());
    result.endpoint = admission.body.substr(separator+3,admission.body.size()-separator-6);
    if (!PsoNet::ValidKey(result.ticket) || result.endpoint.empty() || result.endpoint.size() > 64 ||
        result.endpoint.find_first_not_of("0123456789.:") != std::string::npos ||
        std::count(result.endpoint.begin(),result.endpoint.end(),':') != 1) return {"joining"};
    return result;
}

inline void ApplyAssignedPosition(SDK::UWorld* world, SDK::APlayerController* pc) {
    if (assignedRole.empty()) return;
    const auto now = GetTickCount64();
    if (now >= assignmentExpires) {
        assignedRole.clear();
        return;
    }
    if (!world || !pc || !world->NetDriver || !world->NetDriver->ServerConnection ||
        now < nextAssignmentAttempt || !pc->PlayerState ||
        !pc->PlayerState->IsA(SDK::AMP_PlayerState_C::StaticClass())) return;
    auto* player = static_cast<SDK::AMP_PlayerState_C*>(pc->PlayerState);
    if (!player->PlayerInitialized || SDK::UGameplayStatics::GetCurrentLevelName(world,true).ToString() != "MP_3v3_ProspectArena_Day") return;
    auto* game = world->GameState && world->GameState->IsA(SDK::AMP_GameState_C::StaticClass())
        ? static_cast<SDK::AMP_GameState_C*>(world->GameState) : nullptr;
    if (!game || game->MatchEnded) return;
    const bool red = assignedTeam == "red";
    const auto& formation = red ? game->T1Formation : game->T2Formation;
    const auto& name = formation.FormationName_18_41A59DEA4FA2BBAAA351839680F53A3F;
    if (!name.TextData || name.ToString() != "1-2") return;
    const auto& team = red ? game->Team1Characters : game->Team2Characters;
    const auto& labels = formation.UI_PositionNames_26_F22AE301476F899ED429668260EAD5C0;
    const auto position = player->Position;
    for (auto* character : team) {
        if (character && character == pc->Pawn && position >= 0 && position < labels.Num() &&
            labels[position].TextData && labels[position].ToString() == assignedRole) {
            assignedRole.clear();
            return;
        }
    }
    nextAssignmentAttempt = now + 3000;
    SDK::Params::WidgetBlueprintLibrary_GetAllWidgetsOfClass find{};
    find.WorldContextObject = world;
    find.WidgetClass = SDK::UMP_TeamSheet_C::StaticClass();
    if (!Invoke(SDK::UWidgetBlueprintLibrary::GetDefaultObj(),"WidgetBlueprintLibrary","GetAllWidgetsOfClass",&find)) return;
    const char* event = nullptr;
    if (assignedRole == "LM") event = red
        ? "BndEvt__T1_LM_K2Node_ComponentBoundEvent_2_OnButtonClickedEvent__DelegateSignature"
        : "BndEvt__T2_LM_K2Node_ComponentBoundEvent_5_OnButtonClickedEvent__DelegateSignature";
    else if (assignedRole == "RM") event = red
        ? "BndEvt__T1_RM_K2Node_ComponentBoundEvent_3_OnButtonClickedEvent__DelegateSignature"
        : "BndEvt__T2_RM_K2Node_ComponentBoundEvent_6_OnButtonClickedEvent__DelegateSignature";
    else if (assignedRole == "GK") event = red
        ? "BndEvt__T1_GK_K2Node_ComponentBoundEvent_1_OnButtonClickedEvent__DelegateSignature"
        : "BndEvt__T2_GK_K2Node_ComponentBoundEvent_4_OnButtonClickedEvent__DelegateSignature";
    if (!event) return;
    for (auto* widget : find.FoundWidgets) {
        if (!widget || !widget->IsA(find.WidgetClass)) continue;
        auto* sheet = static_cast<SDK::UMP_TeamSheet_C*>(widget);
        if (sheet->SP_Controller != pc || sheet->MP_GameState != game || sheet->MP_PlayerState != player) continue;
        if (auto* select = widget->Class->GetFunction("MP_TeamSheet_C",event)) {
            widget->ProcessEvent(select,nullptr);
            return;
        }
    }
}

inline void DisplayRankedBan(const SearchResult& result) {
    const auto& expires = result.banExpires;
    std::time_t until = 0;
    const auto parsed = std::from_chars(expires.data(),expires.data()+expires.size(),until);
    std::tm local{};
    wchar_t date[64]{};
    if (parsed.ec != std::errc{} || parsed.ptr != expires.data()+expires.size() || until <= 0 ||
        localtime_s(&local,&until) != 0 ||
        !std::wcsftime(date,std::size(date),L"%d.%m.%Y %H:%M",&local)) return;
    const auto& utf8 = result.banReason;
    const int length = MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),nullptr,0);
    std::wstring reason(length,L'\0');
    if (length > 0)
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),reason.data(),length);
    rankedBanUntil = until;
    rankedBanText = std::wstring(L"Ranked ban ends ") + date + L" (local time)\nReason: " + reason;
    searching = false;
    searchStatus.clear();
}

inline void UpdateSearch(SDK::UWorld* world, SDK::APlayerController* pc, const std::string& hostKey, bool panelVisible) {
    if (panelVisible && !panelOpen) nextSearchPoll = 0;
    if (rankedBanUntil && std::time(nullptr) >= rankedBanUntil) {
        rankedBanUntil = 0;
        rankedBanText.clear();
        if (inviteStatus.Alive()) Text(inviteStatus.widget,SDK::FString(inviteHint));
    }
    auto party = PsoRankedInvite::Roster();
    const auto lobby = PsoRankedInvite::lobby;
    const auto leader = party.players[0];
    const bool following = lobby && leader && !party.owner;
    const bool canControl = lobby ? party.owner : !PsoRankedInvite::pending;
    if ((searchLobby && (lobby != searchLobby || (leader && searchLeader && leader != searchLeader))) ||
        (searching && !canControl && (!lobby || leader))) {
        searching = false;
        cancelPending = true;
        nextSearchPoll = 0;
        searchStatus.clear();
    }
    if (searchLobby != lobby || (leader && searchLeader != leader)) nextSearchPoll = 0;
    searchLobby = lobby;
    if (!lobby || leader) searchLeader = leader;
    if (panelVisible && searchControl.Alive()) {
        auto* toggle = static_cast<SDK::UCheckBox*>(searchControl.widget);
        const bool clicked = Checked(toggle);
        if (clicked) Check(toggle,false);
        bool enabled = canControl && rankedBanText.empty();
        Invoke(toggle,"Widget","SetIsEnabled",&enabled);
        if (clicked && enabled) {
            if (!searching) {
                UpdateRoster(world);
                party = PsoRankedInvite::Roster();
            }
            searching = !searching;
            cancelPending = !searching;
            nextSearchPoll = 0;
            searchStatus = searching ? L"Connecting to ranked queue..." : L"";
            if (!searching && inviteStatus.Alive())
                Text(inviteStatus.widget,SDK::FString(inviteHint));
        }
        if (auto* text = FindText(toggle))
            Text(text,SDK::FString(searching ? L"Cancel Search" : L"Start Matchmaking"));
    }
    auto* instance = Instance(world);
    if (searchRequest.valid() && searchRequest.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const auto result = searchRequest.get();
        const bool sameParty = requestLobby == lobby && requestLeader == leader;
        if (sameParty && result.state == "banned") {
            DisplayRankedBan(result);
        } else if (sameParty && requestMode != SearchMode::Cancel && result.state != "unavailable") {
            if (!rankedBanText.empty() && inviteStatus.Alive()) Text(inviteStatus.widget,SDK::FString(inviteHint));
            rankedBanUntil = 0;
            rankedBanText.clear();
        }
        const bool current = sameParty && result.state != "banned" &&
            ((requestMode == SearchMode::Start && searching && canControl) ||
             (requestMode == SearchMode::Follow && following));
        if (current) {
            if (result.state == "ready" && !result.ticket.empty() && pc && instance) {
                const std::wstring ticket(result.ticket.begin(),result.ticket.end());
                const std::wstring endpoint(result.endpoint.begin(),result.endpoint.end());
                SDK::UKismetSystemLibrary::SetStringPropertyByName(instance,
                    SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(L"PlayerSessionID")),
                    SDK::FString(ticket.c_str()));
                if (instance->PlayerSessionId.ToString() != result.ticket) {
                    searching = false;
                    searchStatus = L"Ranked room admission failed";
                    return;
                }
                searching = false;
                searchStatus = L"Joining ranked match...";
                assignedTeam = result.team;
                assignedRole = result.position;
                assignmentExpires = GetTickCount64()+60000;
                if (lobby) keepPartyUntil = GetTickCount64()+30000;
                pc->ClientTravel(SDK::FString(endpoint.c_str()),SDK::ETravelType::TRAVEL_Absolute,false,{});
                return;
            }
            if (result.state == "searching")
                searchStatus = std::wstring(result.count.begin(),result.count.end()) +
                    (result.count == "1" ? L" player searching" : L" players searching");
            else if (result.state == "party_idle" && following)
                searchStatus = L"Only the party leader can start matchmaking";
            else if (result.state == "party_waiting")
                searchStatus = L"Waiting for party members...";
            else if (result.state == "party_banned") {
                searching = false;
                searchStatus = L"A party member is banned from ranked";
            }
            else if (result.state == "starting" || result.state == "joining")
                searchStatus = L"Match found. Preparing the room...";
            else {
                searching = false;
                searchStatus = L"Ranked queue unavailable";
            }
        }
    }
    if (!instance || searchRequest.valid() || (!(searching && canControl) && !cancelPending && !following && !panelVisible) ||
        GetTickCount64() < nextSearchPoll) return;
    const auto id = instance->SteamID.ToString();
    if (!PsoNet::ValidClaimedSteamId(id) || !PsoNet::ValidKey(hostKey)) return;
    wchar_t session[171]{};
    const auto size = GetEnvironmentVariableW(L"PSO_STEAM_ACCOUNT_SESSION",session,171);
    if (!size || size >= 171 || std::wstring_view(session,size).find_first_not_of(L"0123456789abcdef.") != std::wstring_view::npos) {
        SecureZeroMemory(session,sizeof(session));
        searching = false;
        searchStatus = L"Waiting for game sign-in";
        return;
    }
    std::wstring headers = L"X-PSO-Account-Session: " + std::wstring(session,size) + L"\r\n";
    SecureZeroMemory(session,sizeof(session));
    const auto& device = PsoAntiCheat::Device();
    const auto& hardware = PsoAntiCheat::Hardware();
    if (!device.empty()) headers += L"X-PSO-Device: " + std::wstring(device.begin(),device.end()) + L"\r\n";
    if (!hardware.empty()) headers += L"X-PSO-Hardware: " + std::wstring(hardware.begin(),hardware.end()) + L"\r\n";
    PsoRankedInvite::PublishPlayer(id);
    auto matchLeader = leader;
    std::array<std::pair<PsoRankedInvite::Handle,int>,3> members{};
    if (lobby && !cancelPending && (following || searching)) {
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (!party.players[i]) continue;
            const auto member = PsoRankedInvite::MatchPlayer(party.players[i]);
            if (!member) {
                if (searching || following) searchStatus = L"Waiting for party members...";
                nextSearchPoll = GetTickCount64() + 1000;
                return;
            }
            if (i == 0) matchLeader = member;
            members[i] = {member,party.roles[i]};
        }
    }
    std::sort(members.begin(),members.end());
    std::string roster, partyRoles;
    for (const auto& [player,role] : members) {
        if (!player) continue;
        if (!roster.empty()) roster += ',';
        roster += std::to_string(player);
        partyRoles += static_cast<char>('0'+role);
    }
    const std::string position = soloRole == 0 ? "LM" : soloRole == 1 ? "RM" : "GK";
    requestMode = cancelPending ? SearchMode::Cancel : following ? SearchMode::Follow :
        searching && canControl ? SearchMode::Start : SearchMode::Status;
    nextSearchPoll = GetTickCount64()+(requestMode == SearchMode::Status ? 5000 : 2000);
    requestLobby = lobby;
    requestLeader = leader;
    searchRequest = std::async(std::launch::async,RequestMatch,requestMode,id,hostKey,roster,position,partyRoles,
                               lobby,matchLeader,std::move(headers));
    cancelPending = false;
}

inline void FillSubmenu(SDK::UWidget* widget) {
    if (!widget || !widget->IsA(SDK::UPanelWidget::StaticClass())) return;
    auto* box = static_cast<SDK::UPanelWidget*>(widget);
    constexpr auto fill = SDK::EHorizontalAlignment::HAlign_Fill;
    for (auto* slot : box->Slots) {
        if (!slot) continue;
        if (slot->IsA(SDK::UWidgetSwitcherSlot::StaticClass())) {
            auto* child = static_cast<SDK::UWidgetSwitcherSlot*>(slot);
            if (child->HorizontalAlignment != fill) {
                auto align = fill;
                Invoke(child,"WidgetSwitcherSlot","SetHorizontalAlignment",&align);
            }
            FillSubmenu(slot->Content);
        } else if (slot->IsA(SDK::UVerticalBoxSlot::StaticClass())) {
            auto* child = static_cast<SDK::UVerticalBoxSlot*>(slot);
            if (child->HorizontalAlignment != fill) {
                auto align = fill;
                Invoke(child,"VerticalBoxSlot","SetHorizontalAlignment",&align);
            }
            if (child->Padding.Left || child->Padding.Right) {
                auto padding = child->Padding;
                padding.Left = padding.Right = 0;
                Invoke(child,"VerticalBoxSlot","SetPadding",&padding);
            }
        }
    }
}

inline void AlignSubmenu(SDK::UWidget* button, SDK::UWidget* submenu) {
    if (!button || !submenu) return;
    auto* parent = Parent(submenu);
    if (!parent || !submenu->Slot ||
        !submenu->Slot->IsA(SDK::UCanvasPanelSlot::StaticClass())) return;
    FillSubmenu(submenu);
    auto* slate = SDK::USlateBlueprintLibrary::GetDefaultObj();
    SDK::Params::Widget_GetCachedGeometry buttonGeo{}, parentGeo{};
    if (!Invoke(button,"Widget","GetCachedGeometry",&buttonGeo) ||
        !Invoke(parent,"Widget","GetCachedGeometry",&parentGeo)) return;
    SDK::Params::SlateBlueprintLibrary_GetLocalSize size{buttonGeo.ReturnValue};
    if (!Invoke(slate,"SlateBlueprintLibrary","GetLocalSize",&size) ||
        size.ReturnValue.X <= 1 || size.ReturnValue.Y <= 1) return;
    auto convert = [&](SDK::FVector2D point) {
        SDK::Params::SlateBlueprintLibrary_LocalToAbsolute absolute{buttonGeo.ReturnValue,point};
        Invoke(slate,"SlateBlueprintLibrary","LocalToAbsolute",&absolute);
        SDK::Params::SlateBlueprintLibrary_AbsoluteToLocal local{parentGeo.ReturnValue,absolute.ReturnValue};
        Invoke(slate,"SlateBlueprintLibrary","AbsoluteToLocal",&local);
        return local.ReturnValue;
    };
    const auto left = convert({0,size.ReturnValue.Y});
    const auto right = convert(size.ReturnValue);
    auto* slot = static_cast<SDK::UCanvasPanelSlot*>(submenu->Slot);
    SDK::Params::Widget_GetDesiredSize desired{};
    if (right.X <= left.X) return;
    Invoke(submenu,"Widget","GetDesiredSize",&desired);
    const float height = desired.ReturnValue.Y > 1 ? desired.ReturnValue.Y : slot->LayoutData.Offsets.Bottom;
    SDK::Params::CanvasPanelSlot_SetLayout layout{};
    layout.InLayoutData.Offsets = {left.X,left.Y,right.X-left.X,height};
    bool autosize = false;
    if (slot->bAutoSize) Invoke(slot,"CanvasPanelSlot","SetAutoSize",&autosize);
    const auto& before = slot->LayoutData.Offsets;
    const auto& after = layout.InLayoutData.Offsets;
    if (std::fabs(before.Left-after.Left) > .1f || std::fabs(before.Top-after.Top) > .1f ||
        std::fabs(before.Right-after.Right) > .1f || std::fabs(before.Bottom-after.Bottom) > .1f)
        Invoke(slot,"CanvasPanelSlot","SetLayout",&layout);
}

inline constexpr wchar_t istanbulRegion[] = L"TR (Istanbul)";

inline int IstanbulIndex(SDK::UComboBoxString* combo) {
    SDK::Params::ComboBoxString_FindOptionIndex index{SDK::FString(istanbulRegion)};
    return Invoke(combo,"ComboBoxString","FindOptionIndex",&index) ? index.ReturnValue : -1;
}

inline void SetIstanbulRegions(SDK::UCustomLobbies_C* lobby) {
    if (!lobby || !lobby->CreateSessionRegion) return;
    static ULONGLONG nextCheck = 0;
    const auto now = GetTickCount64();
    if (now < nextCheck) return;
    nextCheck = now + 250;

    auto& regions = lobby->ServerRegions;
    SDK::FString* label = nullptr;
    for (int i = 0; i < regions.NumAllocated(); ++i) {
        if (regions.IsValidIndex(i) && regions[i].Key() == 2) {
            label = &regions[i].Value();
            break;
        }
    }
    if (!label) return;

    auto* create = lobby->CreateSessionRegion;
    const SDK::Params::ComboBoxString_AddOption add{SDK::FString(istanbulRegion)};
    if (label->ToWString() != istanbulRegion) {
        auto option = add;
        if (IstanbulIndex(create) < 0 && !Invoke(create,"ComboBoxString","AddOption",&option)) return;
        SDK::Params::ComboBoxString_GetOptionAtIndex replacement{};
        replacement.Index_0 = IstanbulIndex(create);
        if (replacement.Index_0 < 0) return;

        replacement.ReturnValue = *label;
        if (!Invoke(create,"ComboBoxString","GetOptionAtIndex",&replacement)) return;
        *label = replacement.ReturnValue;
        if (label->ToWString() != istanbulRegion) return;
    }

    for (auto* combo : {create,lobby->Region,lobby->RegionPopup}) {
        if (!combo) continue;
        SDK::Params::ComboBoxString_GetOptionCount count{};
        if (!Invoke(combo,"ComboBoxString","GetOptionCount",&count)) continue;
        if (count.ReturnValue == 1 && IstanbulIndex(combo) == 0) continue;
        auto option = add;
        SDK::Params::ComboBoxString_SetSelectedOption selected{SDK::FString(istanbulRegion)};
        Invoke(combo,"ComboBoxString","ClearOptions",nullptr);
        if (Invoke(combo,"ComboBoxString","AddOption",&option))
            Invoke(combo,"ComboBoxString","SetSelectedOption",&selected);
    }
}

inline SDK::UCustomLobbies_C* rulesetLobby = nullptr;
inline int rulesetLobbyIndex = -1;
inline SDK::FSlateBrush normalMapBrush{};
inline std::wstring normalFieldSize, normalMapTitle;
inline SDK::UTextBlock* normalMapTitleWidget = nullptr;
inline std::array<bool, 4> normalArrowStates{};
inline auto MapArrows(SDK::UCustomLobbies_C* lobby) {
    return std::array{lobby->FieldSize_, lobby->FieldSize__0, lobby->MapPrevious, lobby->MapNext};
}

inline std::wstring LabelText(SDK::UTextBlock* label) {
    SDK::Params::TextBlock_GetText text{};
    if (!Invoke(label,"TextBlock","GetText",&text) || !text.ReturnValue.TextData) return {};
    return text.ReturnValue.GetStringRef().ToWString();
}

inline SDK::UTextBlock* FindMapTitle(SDK::UCustomLobbies_C* lobby) {
    const std::array candidates{lobby->CreateLobby_MapName, lobby->CreateLobby_MapName_1,
        lobby->CreateLobby_MapName_2, lobby->CreateLobby_MapName_3, lobby->CreateLobby_MapName_4,
        lobby->CreateLobby_MapName_5, lobby->CreateLobby_MapName_6, lobby->CreateLobby_MapName_7,
        lobby->CreateLobby_MapName_8, lobby->CreateLobby_MapName_9};
    for (auto* label : candidates) {
        const auto text = LabelText(label);
        if (text == L"Bedford Park" || text == L"Prospect Park" || text == L"Training Academy" ||
            text == L"Skywall Stadium" || text == L"Prospect Arena" || text.find(L"Template") != std::wstring::npos)
            return label;
    }
    return nullptr;
}
inline bool SetChristmasRuleset(SDK::UCustomLobbies_C* lobby, bool selected) {
    if (!lobby->RulesetText || !lobby->MapPicture || !lobby->FieldSizeText) return false;
    auto arrows = MapArrows(lobby);
    if (selected) {
        auto* texture = LoadAsset(L"/Game/Assets/UI/MainMenu/MapPictures/MapPicture_BedfordPark_Christmas.MapPicture_BedfordPark_Christmas");
        if (!texture || !texture->IsA(SDK::UTexture2D::StaticClass())) return false;
        normalMapBrush = lobby->MapPicture->Brush;
        normalFieldSize = LabelText(lobby->FieldSizeText);
        normalMapTitleWidget = FindMapTitle(lobby);
        normalMapTitle = LabelText(normalMapTitleWidget);
        for (size_t i = 0; i < arrows.size(); ++i) {
            SDK::Params::Widget_GetIsEnabled query{};
            normalArrowStates[i] = Invoke(arrows[i],"Widget","GetIsEnabled",&query) && query.ReturnValue;
        }
        SDK::Params::Image_SetBrushFromTexture preview{static_cast<SDK::UTexture2D*>(texture), false};
        if (!Invoke(lobby->MapPicture,"Image","SetBrushFromTexture",&preview)) return false;
    } else {
        SDK::Params::Image_SetBrush preview{normalMapBrush};
        Invoke(lobby->MapPicture,"Image","SetBrush",&preview);
    }
    PsoLocalMenuReturn::christmasLobbySelected = selected;
    Text(lobby->RulesetText, SDK::FString(selected ? L"Christmas" : L"Regulation"));
    Text(lobby->FieldSizeText, SDK::FString(selected ? L"6v6" : normalFieldSize.c_str()));
    if (normalMapTitleWidget && normalMapTitle != L"Bedford Park")
        Text(normalMapTitleWidget, SDK::FString(selected ? L"Bedford Park" : normalMapTitle.c_str()));
    for (size_t i = 0; i < arrows.size(); ++i) {
        SDK::Params::Widget_SetIsEnabled enabled{!selected && normalArrowStates[i]};
        Invoke(arrows[i],"Widget","SetIsEnabled",&enabled);
    }
    return true;
}

inline bool HandleLobbyRuleset(PsoLocalMenuReturn::Event original, const SDK::UObject* object,
                              SDK::UFunction* function, void* params) {
    if (!function || object != rulesetLobby || !Live(rulesetLobby, rulesetLobbyIndex)) return false;
    auto* lobby = rulesetLobby;
    const auto name = function->GetName();
    if (name == "BndEvt__MM_CustomLobbiesNew_CreateSession_K2Node_ComponentBoundEvent_13_OnButtonClickedEvent__DelegateSignature" &&
        lobby->SessionNameTextBox) {
        SDK::Params::EditableTextBox_GetText lobbyName{};
        if (Invoke(lobby->SessionNameTextBox,"EditableTextBox","GetText",&lobbyName)) {
            const auto value = lobbyName.ReturnValue.TextData ? lobbyName.ReturnValue.GetStringRef().ToWString() : L"";
            if (value.find_first_not_of(L" \t\r\n") == std::wstring::npos) {
                Text(lobby->CreatorStatusText, SDK::FString(L"Enter a lobby name."));
                return true;
            }
        }
    }
    const bool next = name == "BndEvt__MM_CustomLobbiesNew_Ruleset__0_K2Node_ComponentBoundEvent_6_OnButtonClickedEvent__DelegateSignature" ||
        (name.find("MM_CustomLobbiesNew_Ruleset") != std::string::npos && name.find("BoundEvent_6_") != std::string::npos);
    const bool previous = name.find("MM_CustomLobbiesNew_Ruleset") != std::string::npos &&
        name.find("BoundEvent_5_") != std::string::npos;
    if (PsoLocalMenuReturn::christmasLobbySelected) {
        if (next || previous) {

            if (SetChristmasRuleset(lobby,false)) return previous;
            return true;
        }
        if (name.find("New_Back_") != std::string::npos || name.find("New_CreateLobby_") != std::string::npos)
            SetChristmasRuleset(lobby,false);
    } else if (next && LabelText(lobby->RulesetText) == L"Regulation") {
        return SetChristmasRuleset(lobby,true);
    } else if (previous && LabelText(lobby->RulesetText) == L"Indoor") {
        original(object,function,params);
        if (LabelText(lobby->RulesetText) == L"Regulation") SetChristmasRuleset(lobby,true);
        return true;
    }
    return false;
}

inline void InstallLobbyRuleset(SDK::UCustomLobbies_C* lobby) {
    if (rulesetLobby == lobby && lobby && Live(lobby, rulesetLobbyIndex)) return;
    PsoLocalMenuReturn::christmasLobbySelected = false;
    rulesetLobby = nullptr;
    rulesetLobbyIndex = -1;
    if (!lobby || !PsoLocalMenuReturn::Install(lobby)) return;
    rulesetLobby = lobby;
    rulesetLobbyIndex = lobby->Index;
    PsoLocalMenuReturn::lobbyRulesetOverride = &HandleLobbyRuleset;
}

inline void Tick(const std::string& hostKey) {
    auto* world = SDK::UWorld::GetWorld();
    auto* pc = world ? SDK::UGameplayStatics::GetPlayerController(world,0) : nullptr;
    ApplyAssignedPosition(world,pc);
    auto* hud = pc ? pc->MyHUD : nullptr;
    auto* menu = hud && hud->IsA(SDK::AMM_HUD_New_C::StaticClass())
        ? static_cast<SDK::AMM_HUD_New_C*>(hud)->MainMenu : nullptr;
    if (menu) SetIstanbulRegions(menu->CustomLobbies);
    InstallLobbyRuleset(menu ? menu->CustomLobbies : nullptr);
    auto* screen = menu ? menu->StartMenu : nullptr;
    if (screen != installedScreen || (screen && !Live(screen,installedIndex))) {
        Leaderboards::Reset();
        navigation.Remove();
        panel.Remove();
        lastRoster = {};
        closeControl = {};
        inviteControl = {};
        inviteStatus = {};
        searchControl = {};
        panelOpen = false;
        installedScreen = screen;
        installedIndex = screen ? screen->Index : -1;
    }

    if (!screen && GetTickCount64() >= keepPartyUntil) PsoRankedInvite::Tick(false,false);
    if (!screen || !screen->CustomLobbies || !screen->WidgetTree ||
        !menu->PlayerCustomization || !menu->PlayerCustomization->BallTabButton) return;
    Leaderboards::Tick(world,screen,menu->PlayerCustomization);
    if (!navigation.Alive()) {
        static ULONGLONG nextAttempt = 0;
        const auto now = GetTickCount64();
        if (now < nextAttempt) return;
        nextAttempt = now + 5000;
        auto* toggle = PsoMask::Toggle(menu->PlayerCustomization,L"Ranked Mode",38.f);
        if (auto* label = FindText(toggle)) {
            if (auto* native = FindText(screen->CustomLobbies)) {
                label->Font = native->Font;
                label->ColorAndOpacity = native->ColorAndOpacity;
            }
        }
        if (!toggle || !BuildPanel(screen,menu->PlayerCustomization) || !InsertNavigation(screen->CustomLobbies,toggle)) {
            panel.Remove();
                PsoRelay::Diagnostic("RankedMenu","INSTALL_FAILED");
            return;
        }
    }
    if (!panel.Alive()) return;
    AlignSubmenu(screen->MyTeam,screen->TeamOptionsSwitcher);
    AlignSubmenu(screen->MyPlayer,screen->MyPlayerOptions);
    AlignSubmenu(screen->CustomLobbies,screen->CustomLobbyOptions);
    AlignSubmenu(screen->Community,screen->CommunityOptions);
    AlignSubmenu(screen->Settings,screen->SettingsOptions);
    AlignSubmenu(screen->Extras,screen->ExtrasOptions);
    auto* toggle = static_cast<SDK::UCheckBox*>(navigation.widget);
    if (closeControl.Alive()) {
        auto* close = static_cast<SDK::UCheckBox*>(closeControl.widget);
        if (Checked(close)) {
            Check(close,false);
            Check(toggle,false);
        }
    }
    bool open = Checked(toggle);
    bool clicked = false;
    if (open && inviteControl.Alive()) {
        auto* invite = static_cast<SDK::UCheckBox*>(inviteControl.widget);
        clicked = Checked(invite);
        if (clicked) Check(invite,false);
    }
    if (const auto* status = PsoRankedInvite::Tick(clicked,open,PathVisible(toggle))) {
        if (inviteStatus.Alive()) Text(inviteStatus.widget,SDK::FString(status));
    }
    if (PsoRankedInvite::openRequested) {
        PsoRankedInvite::openRequested = false;
        Check(toggle,true);
        open = true;
    }
    if (open) {
        static ULONGLONG nextRoster = 0;
        const auto now = GetTickCount64();
        if (!panelOpen || now >= nextRoster) {
            UpdateRoster(world);
            nextRoster = now + 250;
        }
    }
    UpdateSearch(world,pc,hostKey,open);
    const auto& statusText = rankedBanText.empty() ? searchStatus : rankedBanText;
    if (open && !statusText.empty() && inviteStatus.Alive())
        Text(inviteStatus.widget,SDK::FString(statusText.c_str()));
    if (open == panelOpen) return;
    panelOpen = open;
    if (!open) lastRoster = {};
    PsoCommunityDiscords::Show(panel.widget,open);
}
}
