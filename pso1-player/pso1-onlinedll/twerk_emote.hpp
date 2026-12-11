#pragma once

#include "face_mask.hpp"
#include "emote_wire.hpp"
#include <unordered_map>
#include "dance_audio.hpp"
#include "local_menu_return.hpp"
#include "SDK/SP_Emotes_QC_classes.hpp"
#include "SDK/SP_ABP_classes.hpp"
#include "SDK/MultiplayerMenu_classes.hpp"
#include "SDK/SP_Controller_classes.hpp"
#include "SDK/SP_Character_parameters.hpp"

#include "SDK/SP_Controller_parameters.hpp"

namespace PsoTwerk {
using namespace PsoLeagueHair;
using namespace PsoLeagueHairMenu;

inline SDK::USP_Emotes_QC_C* menu = nullptr;
inline int menuIndex = -1;
struct Emote {
    WPARAM key;
    const wchar_t* keyLabel;
    const wchar_t* label;
    const wchar_t* asset;
    float walkSeconds;
    const wchar_t* soundFile = nullptr;
    bool cancelOnMovement = false;
    bool loop = false;
    PsoMask::WidgetRef row, keyBox;
};
inline Emote emotes[] = {
    {'5', L"5", L"Twerk", L"/Game/PSOCustomEmotes/A_PSO_Twerk.A_PSO_Twerk", 0.0f},
    {'6', L"6", L"Cold", L"/Game/PSOCustomEmotes/A_PSO_Cold.A_PSO_Cold", 3.52f - 53.0f / 30.0f},
    {'7', L"7", L"Billy Bounce", L"/Game/PSOCustomEmotes/A_PSO_BillyBounce.A_PSO_BillyBounce", -1.0f, L"billybounce.wav", true, true},
    {'8', L"8", L"Orange Justice", L"/Game/PSOCustomEmotes/A_PSO_OrangeJustice.A_PSO_OrangeJustice", 0.0f, L"orangejustice.wav", true, true},
    {'9', L"9", L"Scenario", L"/Game/PSOCustomEmotes/A_PSO_Scenario.A_PSO_Scenario", 0.0f, L"scenario.wav", true, true},
    {'0', L"0", L"Breakneck", L"/Game/PSOCustomEmotes/A_PSO_Breakneck.A_PSO_Breakneck", 0.0f, L"breakneck.wav", true, true},
};
inline SDK::ASP_Character_C* inputPawn = nullptr;
inline int inputPawnIndex = -1;
inline int originalEmoteState = 0;
inline SDK::APlayerController* inputController = nullptr;
inline int inputControllerIndex = -1;
inline SDK::USkeletalMeshComponent* playing = nullptr;
inline int playingIndex = -1;
inline ULONGLONG endTime = 0;
inline const Emote* requested = nullptr;
inline const Emote* activeEmote = nullptr;
inline SDK::UAnimSequence* activeColdSequence = nullptr;
inline bool movementCancelRequested = false;
inline int publishedSignal = 0;
inline int nextSignal = 0;
inline bool publishing = false;

inline void PublishEmote(SDK::ASP_Character_C* character, int signal) {
    if (character->GetLocalRole() != SDK::ENetRole::ROLE_AutonomousProxy) return;
    SDK::Params::SP_Character_C_Set_EmoteState state{signal};
    auto* rpc = character->Class->GetFunction("SP_Character_C", "Set_EmoteState");
    if (!rpc) return;
    publishing = true;
    character->ProcessEvent(rpc, &state);
    publishing = false;
}
inline bool movementLocked = false;

inline bool Open() {
    return Live(menu, menuIndex) && menu->SlideEmote && PathVisible(menu) && PathVisible(menu->SlideEmote);
}

inline bool SuppressNativeEmoteKey(UINT message, WPARAM key) {
    if (!playing || (message != WM_KEYDOWN && message != WM_KEYUP &&
        message != WM_SYSKEYDOWN && message != WM_SYSKEYUP)) return false;
    return (key >= '1' && key <= '4') ||
        (key >= VK_NUMPAD1 && key <= VK_NUMPAD4) ||
        key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL;
}

inline void ObserveKey(WPARAM key, LPARAM flags) {
    if (activeEmote && activeEmote->cancelOnMovement &&
        (key == 'W' || key == 'A' || key == 'S' || key == 'D' ||
         key == VK_UP || key == VK_LEFT || key == VK_DOWN || key == VK_RIGHT)) {
        movementCancelRequested = true;
        return;
    }
    if (playing || (flags & (1LL << 30))) return;
    for (const auto& emote : emotes) {
        if ((key == emote.key || key == VK_NUMPAD0 + (emote.key - '0')) && Open()) {
            requested = &emote;
            return;
        }
    }
}

inline SDK::UPanelWidget* FindVerticalBox(SDK::UWidget* widget) {
    for (auto* parent = Parent(widget); parent; parent = Parent(parent)) {
        if (parent->IsA(SDK::UVerticalBox::StaticClass())) return parent;
    }
    return nullptr;
}

inline SDK::UTextBlock* FindText(SDK::UWidget* widget) {
    if (!widget) return nullptr;
    if (widget->IsA(SDK::UTextBlock::StaticClass())) return static_cast<SDK::UTextBlock*>(widget);
    if (!widget->IsA(SDK::UPanelWidget::StaticClass())) return nullptr;
    auto* panel = static_cast<SDK::UPanelWidget*>(widget);
    for (int i = 0, count = Count(panel); i < count; ++i) {
        if (auto* text = FindText(Child(panel, i))) return text;
    }
    return nullptr;
}

inline SDK::UTextBlock* MakeLabel(SDK::UPanelWidget* parent, SDK::UTextBlock* style, const wchar_t* value) {
    auto* label = static_cast<SDK::UTextBlock*>(Spawn(SDK::UTextBlock::StaticClass(), parent));
    if (!label) return nullptr;

    SDK::Params::TextBlock_SetFont font{};
    font.InFontInfo.FontObject = style->Font.FontObject;
    font.InFontInfo.FontMaterial = style->Font.FontMaterial;
    font.InFontInfo.TypefaceFontName = style->Font.TypefaceFontName;
    font.InFontInfo.Size = style->Font.Size;
    font.InFontInfo.LetterSpacing = style->Font.LetterSpacing;
    Invoke(label, "TextBlock", "SetFont", &font);

    SDK::Params::TextBlock_SetColorAndOpacity color{};
    color.InColorAndOpacity.SpecifiedColor = style->ColorAndOpacity.SpecifiedColor;
    color.InColorAndOpacity.ColorUseRule =
        style->ColorAndOpacity.ColorUseRule == SDK::ESlateColorStylingMode::UseColor_Specified_Link
        ? SDK::ESlateColorStylingMode::UseColor_Specified : style->ColorAndOpacity.ColorUseRule;
    Invoke(label, "TextBlock", "SetColorAndOpacity", &color);
    SDK::Params::TextBlock_SetText text{};
    text.InText = SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(value));
    return Invoke(label, "TextBlock", "SetText", &text) && Add(parent, label) ? label : nullptr;
}

inline SDK::UWidget* ColumnItem(SDK::UWidget* widget, SDK::UPanelWidget* column) {
    while (widget) {
        auto* parent = Parent(widget);
        if (parent == column) return widget;
        widget = parent;
    }
    return nullptr;
}

inline void CopyVerticalSlot(SDK::UPanelSlot* slot, const SDK::UVerticalBoxSlot& original) {
    if (!slot) return;
    SDK::Params::VerticalBoxSlot_SetPadding padding{original.Padding};
    SDK::Params::VerticalBoxSlot_SetSize size{original.Size};
    SDK::Params::VerticalBoxSlot_SetHorizontalAlignment horizontal{original.HorizontalAlignment};
    SDK::Params::VerticalBoxSlot_SetVerticalAlignment vertical{original.VerticalAlignment};
    Invoke(slot, "VerticalBoxSlot", "SetPadding", &padding);
    Invoke(slot, "VerticalBoxSlot", "SetSize", &size);
    Invoke(slot, "VerticalBoxSlot", "SetHorizontalAlignment", &horizontal);
    Invoke(slot, "VerticalBoxSlot", "SetVerticalAlignment", &vertical);
}

inline void PlaceBeforeSlide(SDK::UPanelWidget* column, SDK::UWidget* added, SDK::UWidget* slide) {
    if (!column || !added || !slide) return;
    auto* item = ColumnItem(slide, column);
    if (!item || !item->Slot || !item->Slot->IsA(SDK::UVerticalBoxSlot::StaticClass())) return;
    const auto& original = *static_cast<SDK::UVerticalBoxSlot*>(item->Slot);
    CopyVerticalSlot(added->Slot, original);
    Invoke(item, "Widget", "RemoveFromParent", nullptr);
    CopyVerticalSlot(Add(column, item), original);
}

inline bool MakeRow(Emote& emote) {
    auto* labelColumn = FindVerticalBox(menu->SlideEmote);
    auto* nativeKey = menu->EmotesButton_3 ? menu->EmotesButton_3 : menu->EmotesButton;
    if (!labelColumn || !nativeKey) return false;
    auto* keyColumn = FindVerticalBox(nativeKey);
    auto* nativeKeyText = FindText(nativeKey);
    if (!nativeKeyText) return false;

    auto* horizontal = keyColumn && keyColumn != labelColumn ? nullptr :
        static_cast<SDK::UHorizontalBox*>(Spawn(SDK::UHorizontalBox::StaticClass(), labelColumn));
    if (!horizontal && (!keyColumn || keyColumn == labelColumn)) return false;
    auto* keyParent = horizontal ? static_cast<SDK::UPanelWidget*>(horizontal) : keyColumn;
    auto* labelParent = horizontal ? static_cast<SDK::UPanelWidget*>(horizontal) : labelColumn;
    auto* size = static_cast<SDK::USizeBox*>(Spawn(SDK::USizeBox::StaticClass(), keyParent));
    auto* button = static_cast<SDK::UButton*>(Spawn(SDK::UButton::StaticClass(), size));
    if (!size || !button) return false;

    auto* slideKey = menu->EmotesButton_4;
    SDK::Params::SizeBox_SetWidthOverride width{24.0f};
    SDK::Params::SizeBox_SetHeightOverride height{24.0f};
    Invoke(size, "SizeBox", "SetWidthOverride", &width);
    Invoke(size, "SizeBox", "SetHeightOverride", &height);

    Invoke(button, "Button", "SetStyle", &nativeKey->WidgetStyle);
    SDK::Params::Button_SetColorAndOpacity buttonColor{nativeKey->ColorAndOpacity};
    SDK::Params::Button_SetBackgroundColor background{nativeKey->BackgroundColor};
    Invoke(button, "Button", "SetColorAndOpacity", &buttonColor);
    Invoke(button, "Button", "SetBackgroundColor", &background);
    button->IsFocusable = false;
    auto* keyLabel = MakeLabel(button, nativeKeyText, emote.keyLabel);
    if (!keyLabel || !Add(size, button)) return false;
    SDK::Params::ButtonSlot_SetHorizontalAlignment center{SDK::EHorizontalAlignment::HAlign_Center};
    SDK::Params::ButtonSlot_SetVerticalAlignment middle{SDK::EVerticalAlignment::VAlign_Center};
    Invoke(keyLabel->Slot, "ButtonSlot", "SetHorizontalAlignment", &center);
    Invoke(keyLabel->Slot, "ButtonSlot", "SetVerticalAlignment", &middle);
    auto* keySlot = Add(keyParent, size);
    if (!keySlot) return false;
    emote.keyBox.Set(size);
    if (horizontal) {
        SDK::Params::HorizontalBoxSlot_SetPadding padding{};
        padding.InPadding.Right = 8.0f;
        Invoke(keySlot, "HorizontalBoxSlot", "SetPadding", &padding);
    }
    auto* label = MakeLabel(labelParent, menu->SlideEmote, emote.label);
    if (!label || (horizontal && !Add(labelColumn, horizontal))) {
        emote.keyBox.Remove();
        return false;
    }
    emote.row.Set(horizontal ? static_cast<SDK::UWidget*>(horizontal) : label);
    PlaceBeforeSlide(labelColumn, emote.row.widget, menu->SlideEmote);
    if (!horizontal) PlaceBeforeSlide(keyColumn, emote.keyBox.widget, slideKey);
    return true;
}

struct CanvasLayout {
    PsoMask::WidgetRef widget;
    SDK::Params::CanvasPanelSlot_SetOffsets offsets;
};
struct RowLayout {
    PsoMask::WidgetRef widget;
    SDK::Params::VerticalBoxSlot_SetPadding padding;
    SDK::Params::VerticalBoxSlot_SetSize size;
    SDK::Params::VerticalBoxSlot_SetVerticalAlignment alignment;
};
inline std::vector<CanvasLayout> canvasLayout;
inline std::vector<RowLayout> rowLayout;
inline bool expandedEmoteMenu = false;

inline void RestoreMenuLayout() {
    for (auto& entry : canvasLayout) {
        if (entry.widget.Alive())
            Invoke(entry.widget.widget->Slot, "CanvasPanelSlot", "SetOffsets", &entry.offsets);
    }
    for (auto& entry : rowLayout) {
        if (!entry.widget.Alive()) continue;
        auto* slot = entry.widget.widget->Slot;
        Invoke(slot, "VerticalBoxSlot", "SetPadding", &entry.padding);
        Invoke(slot, "VerticalBoxSlot", "SetSize", &entry.size);
        Invoke(slot, "VerticalBoxSlot", "SetVerticalAlignment", &entry.alignment);
    }
    canvasLayout.clear();
    rowLayout.clear();
    expandedEmoteMenu = false;
}

inline void ExpandMenuCanvasSlot(SDK::UWidget* widget, float minimumHeight) {
    for (; widget && widget != menu; widget = Parent(widget)) {
        auto* slot = widget->Slot;
        if (!slot || !slot->IsA(SDK::UCanvasPanelSlot::StaticClass())) continue;
        SDK::Params::CanvasPanelSlot_GetOffsets offsets{};
        SDK::Params::CanvasPanelSlot_GetAnchors anchors{};
        SDK::Params::CanvasPanelSlot_GetAlignment alignment{};
        if (!Invoke(slot, "CanvasPanelSlot", "GetOffsets", &offsets) ||
            !Invoke(slot, "CanvasPanelSlot", "GetAnchors", &anchors) ||
            !Invoke(slot, "CanvasPanelSlot", "GetAlignment", &alignment)) return;

        SDK::Params::CanvasPanelSlot_SetOffsets resized{offsets.ReturnValue};
        const bool stretched = anchors.ReturnValue.MINIMUM.Y != anchors.ReturnValue.MAXIMUM.Y;
        for (const auto& entry : canvasLayout) {
            if (entry.widget.widget == widget) return;
        }
        const float growth = stretched ? std::size(emotes) * 28.0f :
            minimumHeight - offsets.ReturnValue.Bottom;
        if (growth > 0.0f) {
            CanvasLayout original{{}, {offsets.ReturnValue}};
            original.widget.Set(widget);
            canvasLayout.push_back(original);
            if (stretched) {
                resized.InOffset.Top -= growth;
            } else {
                resized.InOffset.Top -= growth * (1.0f-alignment.ReturnValue.Y);
                resized.InOffset.Bottom = minimumHeight;
            }
            Invoke(slot, "CanvasPanelSlot", "SetOffsets", &resized);
        }
        return;
    }
}

inline void SpaceEmoteColumn(SDK::UPanelWidget* column, bool keys) {
    if (!column) return;
    for (int i = 0, count = Count(column); i < count; ++i) {
        auto* item = Child(column, i);
        auto* slot = item ? item->Slot : nullptr;
        if (!slot || !slot->IsA(SDK::UVerticalBoxSlot::StaticClass())) continue;
        auto* original = static_cast<SDK::UVerticalBoxSlot*>(slot);
        RowLayout saved{{}, {original->Padding}, {original->Size}, {original->VerticalAlignment}};
        saved.widget.Set(item);
        rowLayout.push_back(saved);
        SDK::Params::VerticalBoxSlot_SetPadding padding{original->Padding};
        padding.InPadding.Top = 2.0f;
        padding.InPadding.Bottom = 2.0f;
        SDK::Params::VerticalBoxSlot_SetSize size{};
        size.InSize.Value = 1.0f;
        size.InSize.SizeRule = SDK::ESlateSizeRule::Fill;
        SDK::Params::VerticalBoxSlot_SetVerticalAlignment vertical{
            keys ? SDK::EVerticalAlignment::VAlign_Fill : SDK::EVerticalAlignment::VAlign_Center};
        Invoke(slot, "VerticalBoxSlot", "SetPadding", &padding);
        Invoke(slot, "VerticalBoxSlot", "SetSize", &size);
        Invoke(slot, "VerticalBoxSlot", "SetVerticalAlignment", &vertical);
    }
}

inline void SpaceEmoteMenu() {
    constexpr float rowsHeight = (5 + std::size(emotes)) * 28.0f;
    auto* labels = FindVerticalBox(menu->SlideEmote);
    auto* keys = menu->EmotesButton_4 ? FindVerticalBox(menu->EmotesButton_4) : nullptr;
    ExpandMenuCanvasSlot(menu->BG, rowsHeight + 12.0f);
    ExpandMenuCanvasSlot(labels, rowsHeight);
    ExpandMenuCanvasSlot(keys, rowsHeight);
    SpaceEmoteColumn(labels, false);
    if (keys != labels) SpaceEmoteColumn(keys, true);
    SDK::UButton* buttons[] = {menu->EmotesButton, menu->EmotesButton_1,
        menu->EmotesButton_2, menu->EmotesButton_3, menu->EmotesButton_4};
    for (auto* button : buttons) {
        auto* label = FindText(button);
        if (!label || !label->Slot || !label->Slot->IsA(SDK::UButtonSlot::StaticClass())) continue;
        SDK::Params::ButtonSlot_SetVerticalAlignment middle{SDK::EVerticalAlignment::VAlign_Center};
        Invoke(label->Slot, "ButtonSlot", "SetVerticalAlignment", &middle);
    }
}

inline void SetRowVisibility(const PsoMask::WidgetRef& widget, bool visible) {
    if (!widget.Alive() || WidgetVisible(widget.widget) == visible) return;
    SDK::Params::Widget_SetVisibility visibility{};
    visibility.InVisibility = visible ? SDK::ESlateVisibility::HitTestInvisible : SDK::ESlateVisibility::Collapsed;
    Invoke(widget.widget, "Widget", "SetVisibility", &visibility);
}

inline SDK::UFunction* enterEmoteMode = nullptr;
inline SDK::UFunction* enterQuickChatMode = nullptr;

inline void UpdateEmoteMenu(bool open) {
    if (!Live(menu, menuIndex)) return;
    bool rowsAdded = false;
    for (auto& emote : emotes) {
        if (!emote.row.Alive() || !emote.keyBox.Alive()) {
            if (expandedEmoteMenu) RestoreMenuLayout();
            emote.row.Remove();
            emote.keyBox.Remove();
            rowsAdded = MakeRow(emote) || rowsAdded;
        }
        SetRowVisibility(emote.row, open);
        SetRowVisibility(emote.keyBox, open);
    }
    if (open && (!expandedEmoteMenu || rowsAdded)) {
        SpaceEmoteMenu();
        expandedEmoteMenu = true;
    } else if (!open && expandedEmoteMenu) {
        RestoreMenuLayout();
    }
}

inline void UnbindEmoteMenu() {
    RestoreMenuLayout();
    for (auto& emote : emotes) {
        emote.row.Remove();
        emote.keyBox.Remove();
    }
    menu = nullptr;
    menuIndex = -1;
}

inline SDK::APlayerController* emoteMenuController = nullptr;
inline SDK::UFunction* emoteMenuPressed = nullptr;
inline SDK::UFunction* emoteMenuReleased = nullptr;

inline void BindEmoteMenu(SDK::UWorld* world, bool preferOpen = false) {
    if (!world || (Live(menu, menuIndex) && (!preferOpen || Open()))) return;
    SDK::Params::WidgetBlueprintLibrary_GetAllWidgetsOfClass find{};
    find.WorldContextObject = world;
    find.WidgetClass = SDK::USP_Emotes_QC_C::StaticClass();
    if (!Invoke(SDK::UWidgetBlueprintLibrary::GetDefaultObj(), "WidgetBlueprintLibrary", "GetAllWidgetsOfClass", &find)) return;
    SDK::USP_Emotes_QC_C* selected = nullptr;
    for (auto* widget : find.FoundWidgets) {
        if (!widget || !widget->IsA(SDK::USP_Emotes_QC_C::StaticClass())) continue;
        auto* candidate = static_cast<SDK::USP_Emotes_QC_C*>(widget);
        if (candidate->SP_Controller && candidate->SP_Controller != emoteMenuController) continue;
        if (!selected) selected = candidate;
        if (candidate->SlideEmote && PathVisible(candidate) && PathVisible(candidate->SlideEmote)) {
            selected = candidate;
            break;
        }
    }
    if (!selected || (selected == menu && Live(menu, menuIndex))) return;
    UnbindEmoteMenu();
    menu = selected;
    menuIndex = menu->Index;
    enterEmoteMode = menu->Class->GetFunction("SP_Emotes+QC_C", "EnterEmoteMode");
    enterQuickChatMode = menu->Class->GetFunction("SP_Emotes+QC_C", "EnterQuickChatMode");
    PsoLocalMenuReturn::Install(menu);
}

inline std::array<SDK::UFunction*, 20> blockedInput{};
inline SDK::UFunction* verticalMovement = nullptr;
inline SDK::UFunction* pawnFrameTick = nullptr;
inline void AdvanceEmoteWalk();
inline float ClipPosition(SDK::USkeletalMeshComponent* mesh);
inline DWORD inputThread = 0;
inline SDK::UFunction* setNativeEmote = nullptr;
inline SDK::UFunction* enterNativeSlide = nullptr;

inline SDK::UWorld* roomWorld = nullptr;
inline SDK::ULevel* roomLevel = nullptr;
inline SDK::UNetDriver* roomDriver = nullptr;
inline bool leavingRoom = false;
inline bool exitHooksReady = false;
inline bool roomHadEmote = false;
inline bool replayingExit = false;
inline SDK::UObject* pendingExitWidget = nullptr;
inline int pendingExitIndex = -1;
inline SDK::UFunction* pendingExitFunction = nullptr;
inline ULONGLONG exitAfter = 0;
inline void BeforeRoomExit();
inline void Stop(bool sendCancel = true);
inline SDK::UFunction* sprintPressed = nullptr;
inline SDK::UFunction* sprintReleased = nullptr;

inline bool FilterGameplayInput(const SDK::UObject* object, const SDK::UFunction* function) {
    if (GetCurrentThreadId() != inputThread || !function) return false;
    if (roomWorld && roomHadEmote && !replayingExit) {
        static auto* exitYes = SDK::UMultiplayerMenu_C::StaticClass()->GetFunction("MultiplayerMenu_C",
            "BndEvt__MultiplayerMenu_ExitYes_K2Node_ComponentBoundEvent_7_OnButtonClickedEvent__DelegateSignature");
        if (function == exitYes) {
            if (!leavingRoom) {
                pendingExitWidget = const_cast<SDK::UObject*>(object);
                pendingExitIndex = object->Index;
                pendingExitFunction = const_cast<SDK::UFunction*>(function);
                BeforeRoomExit();
                exitAfter = GetTickCount64() + 400;
                PsoRelay::Diagnostic("EmoteTravel", "ROOM_EXIT_DEFERRED");
            }
            return true;
        }
    }
    if (!playing) return false;
    if (object == inputPawn) {
        if (function == pawnFrameTick) AdvanceEmoteWalk();
        return (function == setNativeEmote && !publishing) || function == enterNativeSlide;
    }
    if (object != inputController) return false;
    if (function == sprintReleased) return false;
    if (activeEmote && activeEmote->cancelOnMovement) {
        if (function == sprintPressed) {
            Stop();
            return false;
        }
    }
    if (function == verticalMovement) return movementLocked;
    for (auto* blocked : blockedInput) {
        if (function == blocked) return true;
    }
    return false;
}

inline bool InstallGameplayInputFilter(SDK::APlayerController* controller, SDK::ASP_Character_C* character) {
    constexpr const char* events[] = {
        "InpActEvt_AnyKey_K2Node_InputActionEvent_0",
        "InpActEvt_Emotes_K2Node_InputActionEvent_1",
        "InpActEvt_Emotes_K2Node_InputActionEvent_2",
        "InpActEvt_GkButton_K2Node_InputActionEvent_10",
        "InpActEvt_GkButton_K2Node_InputActionEvent_11",
        "BicycleKick_K2Node_InputActionEvent_12",
        "BicycleKick_K2Node_InputActionEvent_13",
        "InpActEvt_Jump_K2Node_InputActionEvent_14",
        "InpActEvt_Jump_K2Node_InputActionEvent_15",
        "InpActEvt_Sprint_K2Node_InputActionEvent_16",
        "InpActEvt_Sprint_K2Node_InputActionEvent_17",
        "InpActEvt_Juggle_K2Node_InputActionEvent_19",
        "InpActEvt_Juggle_K2Node_InputActionEvent_20",
        "InpActEvt_Dribble_K2Node_InputActionEvent_21",
        "InpActEvt_Dribble_K2Node_InputActionEvent_22",
        "InpActEvt_Kick_K2Node_InputActionEvent_23",
        "InpActEvt_Kick_K2Node_InputActionEvent_24",
        "Juggle", "Dribble", "Kick"
    };
    static_assert(std::size(events) == std::tuple_size_v<decltype(blockedInput)>);
    for (std::size_t i = 0; i < std::size(events); ++i) {
        blockedInput[i] = controller->Class->GetFunction("SP_Controller_C", events[i]);
        if (!blockedInput[i]) return false;
    }
    sprintPressed = blockedInput[9];
    sprintReleased = blockedInput[10];
    verticalMovement = controller->Class->GetFunction("SP_Controller_C", "InpAxisEvt_VerticalMovement_K2Node_InputAxisEvent_4");
    pawnFrameTick = character->Class->GetFunction("SP_Character_C", "ReceiveTick");
    setNativeEmote = character->Class->GetFunction("SP_Character_C", "Set_EmoteState");
    enterNativeSlide = character->Class->GetFunction("SP_Character_C", "EnterSlideEmote");
    if (!verticalMovement || !setNativeEmote || !enterNativeSlide ||
        !PsoLocalMenuReturn::Install(controller) || !PsoLocalMenuReturn::Install(character)) return false;
    inputThread = GetCurrentThreadId();
    PsoLocalMenuReturn::inputFilter.store(&FilterGameplayInput);
    return true;
}

inline void ReleaseNativeSprint(SDK::ASP_Controller_C* controller) {
    SDK::Params::SP_Controller_C_InpActEvt_Sprint_K2Node_InputActionEvent_17 release{};
    controller->ProcessEvent(sprintReleased, &release);
}

inline void RestoreRunMovement(SDK::ASP_Character_C* character, SDK::ASP_Controller_C* controller) {
    auto* movement = character->CharacterMovement;
    if (movement) {
        SDK::Params::SP_Character_C_EnterRun run{movement};
        if (auto* enterRun = character->Class->GetFunction("SP_Character_C", "EnterRun")) {
            character->ProcessEvent(enterRun, &run);
        }
        SDK::Params::Pawn_ConsumeMovementInputVector pending{};
        Invoke(character, "Pawn", "ConsumeMovementInputVector", &pending);
        if (movement->MovementMode == SDK::EMovementMode::MOVE_Walking ||
            movement->MovementMode == SDK::EMovementMode::MOVE_NavWalking) {
            Invoke(movement, "MovementComponent", "StopMovementImmediately", nullptr);
        }
    }
    if (auto* enterRun = controller->Class->GetFunction("SP_Controller_C", "EnterRun_Client")) {
        controller->ProcessEvent(enterRun, nullptr);
    }
}

inline SDK::UCharacterMovementComponent* emoteMovement = nullptr;
inline int emoteMovementIndex = -1;
inline float savedWalkSpeed = 0.0f;
inline float appliedWalkSpeed = 0.0f;
inline bool priorOrientToMovement = false;

inline bool emoteFeetPlanted = false;
inline float walkEndPosition = 0.0f;
inline void ClearEmoteMovement() {
    if (Live(inputPawn, inputPawnIndex)) {
        SDK::Params::Pawn_ConsumeMovementInputVector pending{};
        Invoke(inputPawn, "Pawn", "ConsumeMovementInputVector", &pending);
    }
    if (Live(emoteMovement, emoteMovementIndex) &&
        (emoteMovement->MovementMode == SDK::EMovementMode::MOVE_Walking ||
         emoteMovement->MovementMode == SDK::EMovementMode::MOVE_NavWalking)) {
        Invoke(emoteMovement, "MovementComponent", "StopMovementImmediately", nullptr);
    }
}

inline void FinishEmoteWalk() {
    if (!emoteFeetPlanted && Live(emoteMovement, emoteMovementIndex)) {
        if (emoteMovement->MaxWalkSpeed == appliedWalkSpeed) emoteMovement->MaxWalkSpeed = savedWalkSpeed;
        emoteMovement->bOrientRotationToMovement = priorOrientToMovement;
    }
    ClearEmoteMovement();
    emoteMovement = nullptr;
    emoteFeetPlanted = false;
}

inline void AdvanceEmoteWalk() {
    if (!Live(emoteMovement, emoteMovementIndex)) return;
    const float lastStep = walkEndPosition;
    const float position = ClipPosition(playing);
    if (emoteFeetPlanted || position >= lastStep) {
        if (!emoteFeetPlanted) {
            if (emoteMovement->MaxWalkSpeed == appliedWalkSpeed) emoteMovement->MaxWalkSpeed = savedWalkSpeed;
            emoteMovement->bOrientRotationToMovement = priorOrientToMovement;
        }
        emoteFeetPlanted = true;
        ClearEmoteMovement();
        return;
    }

    const float envelope = std::min(std::clamp(position / 0.28f, 0.0f, 1.0f),
        std::clamp((lastStep-position) / 0.55f, 0.0f, 1.0f));
    if (envelope <= 0.02f) return;
    appliedWalkSpeed = std::clamp(90.0f * envelope, 10.0f, 90.0f);
    emoteMovement->MaxWalkSpeed = appliedWalkSpeed;
    if (!Live(inputController, inputControllerIndex)) return;
    SDK::Params::Controller_GetControlRotation control{};
    if (!Invoke(inputController, "Controller", "GetControlRotation", &control)) return;
    const auto yaw = control.ReturnValue.Yaw * 0.017453292519943295f;
    const SDK::FVector forward{std::cos(yaw), std::sin(yaw), 0.0f};
    SDK::Params::Pawn_AddMovementInput walk{forward, 1.0f, true};
    Invoke(inputPawn, "Pawn", "AddMovementInput", &walk);
}

inline SDK::UFunction* nativeAnimationUpdate = nullptr;
inline DWORD nativeAnimationThread = 0;

inline constexpr int NativeEmoteStateDab = 4;

struct NativeClip {
    SDK::USkeletalMeshComponent* mesh;
    SDK::UAnimSequenceBase* original;
    SDK::UAnimSequence* sequence;
    bool originalLoop;
    bool loop;
    ULONGLONG restoreAfter = 0;
};
inline std::unordered_map<const SDK::UObject*, NativeClip> nativeClips;

inline SDK::USP_ABP_C* NativeGraph(SDK::USkeletalMeshComponent* mesh) {
    auto* instance = mesh->GetAnimInstance();
    return instance && instance->IsA(SDK::USP_ABP_C::StaticClass())
        ? static_cast<SDK::USP_ABP_C*>(instance) : nullptr;
}

inline bool PlayThroughNativeGraph(SDK::USkeletalMeshComponent* mesh, SDK::UAnimSequence* sequence, bool loop) {
    if (!nativeAnimationUpdate) return false;
    auto* graph = NativeGraph(mesh);
    if (!graph) return false;
    auto& slot = graph->AnimGraphNode_SequencePlayer_9;
    auto existing = nativeClips.find(graph);
    auto* stock = existing == nativeClips.end() ? slot.Sequence : existing->second.original;
    if (!stock || stock->GetName() != "uSkel_PSO_Emotes01_S-Dab") return false;
    const bool originalLoop = existing == nativeClips.end() ? slot.bLoopAnimation : existing->second.originalLoop;
    nativeClips.insert_or_assign(graph, NativeClip{mesh, stock, sequence, originalLoop, loop});
    return true;
}

inline NativeClip* GraphClip(SDK::USkeletalMeshComponent* mesh) {
    auto* graph = NativeGraph(mesh);
    const auto clip = nativeClips.find(graph);
    return clip != nativeClips.end() && clip->second.mesh == mesh && !clip->second.restoreAfter
        ? &clip->second : nullptr;
}

inline void StartClip(SDK::USkeletalMeshComponent* mesh, SDK::UAnimSequence* sequence, const Emote& emote) {

    if (emote.key != '6' && emote.key != '9' && emote.key != '0' &&
        PlayThroughNativeGraph(mesh, sequence, emote.loop)) {
        PsoRelay::Diagnostic("EmotePlayback", "NATIVE_GRAPH");
        return;
    }
    PsoRelay::Diagnostic("EmotePlayback", "SINGLE_NODE_FALLBACK");
    mesh->PlayAnimation(sequence, emote.loop);
}

inline void EndClip(SDK::USkeletalMeshComponent* mesh) {
    if (auto* clip = GraphClip(mesh)) {
        clip->restoreAfter = GetTickCount64()+450;
    } else if (mesh->GetAnimationMode() == SDK::EAnimationMode::AnimationSingleNode) {
        mesh->SetAnimation(nullptr);
        mesh->SetAnimationMode(SDK::EAnimationMode::AnimationBlueprint);
    }
}

inline bool ClipPlaying(SDK::USkeletalMeshComponent* mesh) {
    return GraphClip(mesh) || mesh->IsPlaying();
}

inline float ClipPosition(SDK::USkeletalMeshComponent* mesh) {
    if (auto* clip = GraphClip(mesh)) {
        const auto& slot = NativeGraph(mesh)->AnimGraphNode_SequencePlayer_9;
        return slot.Sequence == clip->sequence ? slot.InternalTimeAccumulator : 0.0f;
    }
    return mesh->GetPosition();
}

inline bool HideCustomEmoteFromNativeAnimation(PsoLocalMenuReturn::Event original,
    const SDK::UObject* object, SDK::UFunction* function, void* params) {
    if (function && nativeAnimationThread == GetCurrentThreadId() &&
        object == menu && Live(menu, menuIndex) &&
        (function == enterEmoteMode || function == enterQuickChatMode)) {
        original(object, function, params);
        UpdateEmoteMenu(function == enterEmoteMode);
        return true;
    }
    if (!playing && function && nativeAnimationThread == GetCurrentThreadId() &&
        object == emoteMenuController &&
        (function == emoteMenuPressed || function == emoteMenuReleased)) {
        original(object, function, params);
        BindEmoteMenu(SDK::UWorld::GetWorld(), true);
        UpdateEmoteMenu(Open());
        return true;
    }
    if (!nativeAnimationUpdate || function != nativeAnimationUpdate ||
        GetCurrentThreadId() != nativeAnimationThread) return false;
    auto* graph = static_cast<SDK::USP_ABP_C*>(const_cast<SDK::UObject*>(object));
    auto* owner = graph->TryGetPawnOwner();
    if (!owner || !owner->IsA(SDK::ASP_Character_C::StaticClass()) ||
        owner->bActorIsBeingDestroyed) return false;
    auto* pawn = static_cast<SDK::ASP_Character_C*>(owner);
    const int signal = pawn->EmoteState;
    const bool wire = PsoEmoteWire::Kind(signal) != 0;
    auto found = nativeClips.find(object);
    if (found != nativeClips.end() && found->second.mesh != pawn->Mesh) {
        nativeClips.erase(found);
        found = nativeClips.end();
    }
    if (!wire && found == nativeClips.end()) return false;

    const auto now = GetTickCount64();
    const bool ownsCustomSlot = found != nativeClips.end() &&
        (!found->second.restoreAfter || now < found->second.restoreAfter);
    const bool maskEmote = wire || ownsCustomSlot;
    if (maskEmote) pawn->EmoteState = 0;
    original(object, function, params);
    if (maskEmote) pawn->EmoteState = signal;

    if (found != nativeClips.end()) {
        auto& clip = found->second;
        auto& slot = graph->AnimGraphNode_SequencePlayer_9;
        if (!clip.restoreAfter) {
            slot.Sequence = clip.sequence;
            slot.bLoopAnimation = clip.loop;
            graph->EmoteState = NativeEmoteStateDab;
        } else if (now >= clip.restoreAfter) {
            if (slot.Sequence == clip.sequence) {
                slot.Sequence = clip.original;
                slot.bLoopAnimation = clip.originalLoop;
            }
            nativeClips.erase(found);
        }
    }
    return true;
}

inline void InstallNativeAnimationGuard() {
    if (nativeAnimationUpdate) return;
    auto* type = SDK::USP_ABP_C::StaticClass();
    if (!type) return;
    auto* update = type->GetFunction("SP_ABP_C", "BlueprintUpdateAnimation");
    if (!update || !PsoLocalMenuReturn::Install(SDK::USP_ABP_C::GetDefaultObj())) return;
    nativeAnimationUpdate = update;
    nativeAnimationThread = GetCurrentThreadId();
    PsoLocalMenuReturn::eventOverride.store(&HideCustomEmoteFromNativeAnimation);
}

struct RemoteEmote {
    int signal = 0;
    SDK::USkeletalMeshComponent* mesh = nullptr;
    int meshIndex = -1;
    int pawnIndex = -1;
};
inline std::unordered_map<SDK::ASP_Character_C*, RemoteEmote> remoteEmotes;

inline void RestoreRemote(RemoteEmote& remote) {
    if (Live(remote.mesh, remote.meshIndex)) EndClip(remote.mesh);
    remote.mesh = nullptr;
}

inline void UpdateRemoteEmotes(SDK::UWorld* world, SDK::ACharacter* local, ULONGLONG now) {
    static ULONGLONG nextUpdate = 0;
    if (now < nextUpdate) return;
    nextUpdate = now + 80;
    std::unordered_map<SDK::ASP_Character_C*, RemoteEmote> active;
    SDK::TArray<SDK::AActor*> actors;
    if (world && world->NetDriver) {
        SDK::UGameplayStatics::GetAllActorsOfClass(world, SDK::ASP_Character_C::StaticClass(), &actors);
    }
    for (auto* actor : actors) {
        if (!actor || actor == local || !actor->IsA(SDK::ASP_Character_C::StaticClass())) continue;
        auto* pawn = static_cast<SDK::ASP_Character_C*>(actor);
        const int signal = pawn->EmoteState;
        const int kind = PsoEmoteWire::Kind(signal);
        auto old = remoteEmotes.find(pawn);
        if (old != remoteEmotes.end() && old->second.signal == signal && old->second.mesh == pawn->Mesh && old->second.pawnIndex == pawn->Index) {
            active.emplace(pawn, old->second);
            remoteEmotes.erase(old);
            continue;
        }
        if (old != remoteEmotes.end()) {
            if (old->second.pawnIndex == pawn->Index && !pawn->bActorIsBeingDestroyed) RestoreRemote(old->second);
            remoteEmotes.erase(old);
        }
        auto* mesh = pawn->Mesh;
        if (!kind) continue;
        if (pawn->GetLocalRole() != SDK::ENetRole::ROLE_SimulatedProxy ||
            pawn->bActorIsBeingDestroyed || !mesh || !mesh->SkeletalMesh ||
            mesh->GetAnimationMode() != SDK::EAnimationMode::AnimationBlueprint) continue;
        auto* asset = LoadAsset(emotes[kind-1].asset);
        if (!asset || !asset->IsA(SDK::UAnimSequence::StaticClass())) continue;
        auto* sequence = static_cast<SDK::UAnimSequence*>(asset);
        if (sequence->Skeleton != mesh->SkeletalMesh->Skeleton) continue;
        StartClip(mesh, sequence, emotes[kind-1]);
        roomHadEmote = true;
        active.emplace(pawn, RemoteEmote{signal,mesh,mesh->Index,pawn->Index});
    }

    remoteEmotes.swap(active);
}

inline void Stop(bool sendCancel) {
    auto* pawn = Live(inputPawn, inputPawnIndex) ? inputPawn : nullptr;
    auto* controller = Live(inputController, inputControllerIndex)
        ? static_cast<SDK::ASP_Controller_C*>(inputController) : nullptr;
    const int signal = publishedSignal;
    if (sendCancel && signal && pawn) PublishEmote(pawn, -signal);
    if (pawn && signal && pawn->EmoteState == signal) pawn->EmoteState = 0;
    publishedSignal = 0;
    PsoDanceAudio::Stop();
    if (emoteMovement) FinishEmoteWalk();
    if (Live(playing, playingIndex)) EndClip(playing);
    if (movementLocked && controller) {
        SDK::Params::Controller_SetIgnoreMoveInput movement{false};
        Invoke(controller, "Controller", "SetIgnoreMoveInput", &movement);
    }
    movementLocked = false;
    activeEmote = nullptr;
    activeColdSequence = nullptr;
    movementCancelRequested = false;
    playing = nullptr;
    inputPawn = nullptr;
    inputController = nullptr;

    if (sendCancel && pawn && controller && !pawn->bActorIsBeingDestroyed) {

        ReleaseNativeSprint(controller);
        RestoreRunMovement(pawn, controller);
    }
}
inline void ForgetRoomObjects() {
    PsoDanceAudio::Stop();
    emoteMovement = nullptr;
    emoteFeetPlanted = false;
    activeEmote = nullptr;
    activeColdSequence = nullptr;
    publishedSignal = 0;
    movementCancelRequested = false;
    movementLocked = false;
    playing = nullptr;
    inputPawn = nullptr;
    inputController = nullptr;
    remoteEmotes.clear();
    nativeClips.clear();
    emoteMenuController = nullptr;
    UnbindEmoteMenu();
    requested = nullptr;
}

inline void BeforeRoomExit() {
    leavingRoom = true;
    if (playing && Live(inputPawn, inputPawnIndex) && !inputPawn->bActorIsBeingDestroyed) Stop(false);
    for (auto& [pawn, remote] : remoteEmotes) {
        if (Live(pawn, remote.pawnIndex) && !pawn->bActorIsBeingDestroyed) RestoreRemote(remote);
    }
    ForgetRoomObjects();
}

inline void Tick() {
    PsoDanceAudio::Tick(SDK::UWorld::GetWorld());
    auto* world = SDK::UWorld::GetWorld();
    auto* level = world ? world->PersistentLevel : nullptr;
    auto* driver = world ? world->NetDriver : nullptr;
    if (world != roomWorld || level != roomLevel || driver != roomDriver) {
        ForgetRoomObjects();
        roomWorld = world;
        roomLevel = level;
        roomDriver = driver;
        leavingRoom = false;
        roomHadEmote = false;
        pendingExitWidget = nullptr;
        pendingExitFunction = nullptr;
    }
    if (leavingRoom) {
        if (pendingExitWidget && GetTickCount64() >= exitAfter) {
            auto* widget = pendingExitWidget;
            auto* function = pendingExitFunction;
            pendingExitWidget = nullptr;
            pendingExitFunction = nullptr;
            if (Live(widget, pendingExitIndex) && function) {
                replayingExit = true;
                widget->ProcessEvent(function, nullptr);
                replayingExit = false;
                PsoRelay::Diagnostic("EmoteTravel", "ROOM_EXIT_RESUMED");
            } else {
                leavingRoom = false;
            }
        }
        return;
    }
    if (!world || !level) return;
    auto* player = SDK::UGameplayStatics::GetPlayerCharacter(world, 0);
    const bool matchPawn = player && player->IsA(SDK::ASP_Character_C::StaticClass()) && player->Mesh && !player->bActorIsBeingDestroyed;
    const auto now = GetTickCount64();
    if (matchPawn && !exitHooksReady) {
        exitHooksReady = PsoLocalMenuReturn::Install(SDK::UMultiplayerMenu_C::GetDefaultObj());
    }
    InstallNativeAnimationGuard();
    UpdateRemoteEmotes(world, player, now);
    if (playing) {
        if (!matchPawn || player != inputPawn || !Live(inputPawn, inputPawnIndex) ||
            !Live(playing, playingIndex) || player->Mesh != playing) {
            ForgetRoomObjects();
        } else if (activeColdSequence &&
                   playing->GetAnimationMode() == SDK::EAnimationMode::AnimationSingleNode &&
                   playing->GetAnimInstance() &&
                   playing->GetAnimInstance()->IsA(SDK::UAnimSingleNodeInstance::StaticClass()) &&
                   static_cast<SDK::UAnimSingleNodeInstance*>(playing->GetAnimInstance())->GetAnimationAsset() != activeColdSequence) {
            const float position = ClipPosition(playing);
            playing->PlayAnimation(activeColdSequence, false);
            playing->SetPosition(std::clamp(position, 0.0f, activeColdSequence->SequenceLength), false);
        } else if (movementCancelRequested ||
            (inputPawn->EmoteState != originalEmoteState && inputPawn->EmoteState != publishedSignal &&
             !(inputPawn->EmoteState > 0 && inputPawn->EmoteState < PsoEmoteWire::Base && GraphClip(playing))) ||
            (activeEmote && !activeEmote->loop && now >= endTime) || !ClipPlaying(playing)) {
            Stop();
        }
    }
    if (playing && !pawnFrameTick) AdvanceEmoteWalk();
    if (!matchPawn) {
        UnbindEmoteMenu();
        requested = nullptr;
        return;
    }

    auto* menuController = SDK::UGameplayStatics::GetPlayerController(world, 0);
    if (menuController != emoteMenuController && menuController && PsoLocalMenuReturn::Install(menuController)) {
        emoteMenuController = menuController;
        emoteMenuPressed = menuController->Class->GetFunction("SP_Controller_C", "InpActEvt_Emotes_K2Node_InputActionEvent_1");
        emoteMenuReleased = menuController->Class->GetFunction("SP_Controller_C", "InpActEvt_Emotes_K2Node_InputActionEvent_2");
    }
    static ULONGLONG nextDiscovery = 0;
    if (!Live(menu, menuIndex) && now >= nextDiscovery) {
        nextDiscovery = now + 400;
        BindEmoteMenu(world);
    }

    UpdateEmoteMenu(Open());
    if (!requested) return;
    const auto* emote = requested;
    requested = nullptr;
    auto* character = static_cast<SDK::ASP_Character_C*>(player);
    if (playing || !character->InputEnabled || !player->Mesh->SkeletalMesh ||
        player->Mesh->GetAnimationMode() != SDK::EAnimationMode::AnimationBlueprint) {
        return;
    }
    auto* asset = LoadAsset(emote->asset);
    if (!asset || !asset->IsA(SDK::UAnimSequence::StaticClass())) return;
    auto* animation = static_cast<SDK::UAnimSequence*>(asset);
    if (emote->key == '6' && animation->GetName() != "A_PSO_Cold") {
        PsoRelay::Diagnostic("EmotePlayback", "COLD_ASSET_MISMATCH");
        return;
    }
    if (animation->Skeleton != player->Mesh->SkeletalMesh->Skeleton) {
        PsoRelay::Diagnostic("TwerkEmote", "SKELETON_MISMATCH");
        return;
    }
    SDK::Params::Pawn_GetController controller{};
    if (!Invoke(character, "Pawn", "GetController", &controller) || !controller.ReturnValue ||
        !controller.ReturnValue->IsA(SDK::ASP_Controller_C::StaticClass())) return;
    auto* localController = static_cast<SDK::ASP_Controller_C*>(controller.ReturnValue);
    if (!InstallGameplayInputFilter(localController, character)) {
        PsoRelay::Diagnostic("TwerkEmote", "INPUT_FILTER_UNAVAILABLE");
        return;
    }
    inputController = localController;
    inputControllerIndex = localController->Index;
    ReleaseNativeSprint(localController);
    RestoreRunMovement(character, localController);
    SDK::Params::Controller_SetIgnoreMoveInput movement{true};
    movementLocked = Invoke(inputController, "Controller", "SetIgnoreMoveInput", &movement);
    SDK::Params::Pawn_ConsumeMovementInputVector pendingMovement{};
    Invoke(character, "Pawn", "ConsumeMovementInputVector", &pendingMovement);
    auto* movementComponent = character->CharacterMovement;
    Invoke(movementComponent, "MovementComponent", "StopMovementImmediately", nullptr);
    walkEndPosition = emote->walkSeconds < 0.0f ? animation->SequenceLength : emote->walkSeconds;
    if (walkEndPosition > 0.0f && movementComponent) {
        emoteFeetPlanted = false;
        emoteMovement = movementComponent;
        emoteMovementIndex = movementComponent->Index;
        savedWalkSpeed = movementComponent->MaxWalkSpeed;
        appliedWalkSpeed = savedWalkSpeed;
        priorOrientToMovement = movementComponent->bOrientRotationToMovement;
        movementComponent->bOrientRotationToMovement = true;
    }

    PsoDanceAudio::Prepare(emote->soundFile, emote->loop);
    activeEmote = emote;
    activeColdSequence = emote->key == '6' ? animation : nullptr;
    playing = player->Mesh;
    playingIndex = playing->Index;
    endTime = now + static_cast<ULONGLONG>(animation->SequenceLength * 1000.0f) + 200;
    inputPawn = character;
    inputPawnIndex = character->Index;
    originalEmoteState = character->EmoteState;
    StartClip(playing, animation, *emote);
    roomHadEmote = true;
    if (ClipPlaying(playing)) {
        PsoDanceAudio::Start();
        if (world->NetDriver && character->GetLocalRole() == SDK::ENetRole::ROLE_AutonomousProxy) {
            nextSignal = (nextSignal + 1) % PsoEmoteWire::Tokens;
            publishedSignal = PsoEmoteWire::Encode(nextSignal, static_cast<int>(emote - emotes) + 1);
            PublishEmote(character, publishedSignal);
        }
    }
}
}

