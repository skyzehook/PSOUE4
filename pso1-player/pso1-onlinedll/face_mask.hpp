#pragma once

#include <unordered_map>
#include <string_view>
#include "league_hair.hpp"
#include "SDK/SP_Character_parameters.hpp"

namespace PsoMask {
using namespace PsoLeagueHair;
using namespace PsoLeagueHairMenu;

struct Option {
    const wchar_t* label;
    const wchar_t* asset;
    HairFit fit;
};
inline constexpr int DogHat = PsoMaskAppearance::DogHat;
inline constexpr Option options[] = {
    {L"No Mask", nullptr, {1.0f, {}}},
    {L"Clown", L"/Game/PSOMask/SM_Mask_Clown.SM_Mask_Clown", {0.74f, {0.0f, 2.45f, 7.6f}}},
    {L"Phantom", L"/Game/PSOMask/SM_Mask_Phantom.SM_Mask_Phantom", {0.70f, {1.35f, -0.10f, 8.35f}, true}},
    {L"Dog Hat (Admin Only)", L"/Game/PSODoge/roblox_doge_hat/Doge.Doge", {0.16f, {0.0f, -7.5f, 2.0f}, false, 180.0f, -30.0f}},
};

struct WidgetRef {
    SDK::UWidget* widget = nullptr;
    int index = -1;
    void Set(SDK::UWidget* value) { widget = value; index = value->Index; }
    bool Alive() const { return Live(widget, index); }
    void Remove() {
        if (Alive()) Invoke(widget, "Widget", "RemoveFromParent", nullptr);
        *this = {};
    }
};

inline WidgetRef tab, panel;
inline WidgetRef chainTab, chainPanel;
struct HeadAttachment {
    SDK::ACharacter* wearer = nullptr;
    SDK::UStaticMeshComponent* component = nullptr;
    int wearerIndex = -1, componentIndex = -1;
};

struct HeadAccessory {
    const wchar_t* category;
    const wchar_t* settingsKey;
    std::array<const wchar_t*, 2> labels;
    const wchar_t* asset;
    HairFit fit;
    WidgetRef tab, panel;
    std::array<WidgetRef, 2> buttons{};
    int selection = 0, saved = 0;
    bool wasOpen = false;
    HeadAttachment attachment;
};

inline HeadAccessory headAccessories[] = {
    {L"Hat", L"Hat", {L"No Hat", L"Santa"}, L"/Game/Christmas/Christmas_Hat.Christmas_Hat",
     {0.73f, {0.0f, 68.0f, 1.5f}, false, 0.0f, -90.0f, {0.82f, 0.87f, 1.0f}}},
    {L"Glasses", L"Glasses", {L"No Glasses", L"Urban"}, L"/Game/PSOUrbanGlasses/SM_UrbanGlasses.SM_UrbanGlasses",
     {1.0f, {0.0f, -7.5f, 7.0f}}},
};
inline constexpr int headBits[] = {PsoMaskAppearance::SantaHat, PsoMaskAppearance::UrbanGlasses};
static_assert(std::size(headBits) == std::size(headAccessories));
inline std::array<WidgetRef, 3> chainButtons;
inline constexpr const wchar_t* chainAssets[] = {
    nullptr, L"/Game/PSOChain/SM_PSO_Chain1.SM_PSO_Chain1", L"/Game/PSOChain/SM_PSO_Chain2.SM_PSO_Chain2"
};
inline int chainSelection = 0;
inline int savedChain = 0;
inline bool chainWasOpen = false;
inline std::array<WidgetRef, std::size(options)> buttons;
inline bool dogHatAvailable = false;
inline int availableHead = 0;
inline SDK::UPlayerCustomization_C* menuWidget = nullptr;
inline int menuIndex = -1;
inline int selection = 0;
inline int savedSelection = 0;
enum class EditAction { None, Save, Cancel };
inline EditAction pendingAction = EditAction::None;
inline bool loaded = false;
inline bool wasOpen = false;

inline SDK::UCheckBox* Toggle(SDK::UPlayerCustomization_C* widget, const wchar_t* text, float labelHeight) {
    auto* checkbox = static_cast<SDK::UCheckBox*>(Spawn(SDK::UCheckBox::StaticClass(), widget->WidgetTree));
    auto* label = static_cast<SDK::UTextBlock*>(Spawn(SDK::UTextBlock::StaticClass(), widget->WidgetTree));
    auto* labelBox = static_cast<SDK::USizeBox*>(Spawn(SDK::USizeBox::StaticClass(), widget->WidgetTree));
    if (!checkbox || !label || !labelBox) return nullptr;
    auto& style = checkbox->WidgetStyle;
    const auto& native = widget->BallTabButton->WidgetStyle;
    style.CheckBoxType = SDK::ESlateCheckBoxType::ToggleButton;
    style.Padding = {};
    style.UncheckedImage = native.Normal;
    style.UncheckedHoveredImage = native.Hovered;
    style.UncheckedPressedImage = native.Pressed;
    style.CheckedImage = native.Pressed;
    style.CheckedHoveredImage = native.Hovered;
    style.CheckedPressedImage = native.Pressed;
    if (widget->BallTabButtonText) {
        label->Font = widget->BallTabButtonText->Font;
        label->ColorAndOpacity = widget->BallTabButtonText->ColorAndOpacity;
    }
    label->Justification = SDK::ETextJustify::Center;
    SDK::Params::TextBlock_SetText p{};
    p.InText = SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(text));
    SDK::Params::SizeBox_SetHeightOverride height{};
    height.InHeightOverride = labelHeight;
    if (!Invoke(label, "TextBlock", "SetText", &p) ||
        !Invoke(labelBox, "SizeBox", "SetHeightOverride", &height)) return nullptr;
    auto* labelSlot = Add(labelBox, label);
    SDK::Params::SizeBoxSlot_SetVerticalAlignment alignment{};
    alignment.InVerticalAlignment = SDK::EVerticalAlignment::VAlign_Center;
    if (!Invoke(labelSlot, "SizeBoxSlot", "SetVerticalAlignment", &alignment) || !Add(checkbox, labelBox)) return nullptr;
    return checkbox;
}

inline void RemoveMenu() {
    for (auto& accessory : headAccessories) {
        accessory.tab.Remove();
        accessory.panel.Remove();
        accessory.buttons = {};
        accessory.selection = accessory.saved;
        accessory.wasOpen = false;
    }
    chainTab.Remove();
    chainPanel.Remove();
    chainButtons = {};
    chainSelection = savedChain;
    chainWasOpen = false;
    tab.Remove();
    panel.Remove();
    buttons = {};
    menuWidget = nullptr;
    menuIndex = -1;
    wasOpen = false;
    selection = savedSelection;
    pendingAction = EditAction::None;
}

inline bool DogHatAllowed(const std::string& steamId) {
    return steamId == PsoRewardPolicy::Owner || PsoRewards::Get(steamId).dogHat;
}

inline bool DogHatAllowed(SDK::UWorld* world) {
    const auto* instance = Instance(world);
    return instance && DogHatAllowed(instance->SteamID.ToString());
}

inline int AllowedHead(const std::string& id) {
    const auto reward = PsoRewards::Get(id);
    const bool owner = id == PsoRewardPolicy::Owner;
    return ((owner || reward.santaHat) ? PsoMaskAppearance::SantaHat : 0) |
           ((owner || reward.urbanGlasses) ? PsoMaskAppearance::UrbanGlasses : 0);
}

inline bool Install(SDK::UPlayerCustomization_C* widget, bool allowDogHat, int allowHead) {
    if (!widget->WidgetTree || !widget->BallTabButton || !widget->PanelSwitcher) return false;
    auto* row = Parent(widget->BallTabButton);
    if (!row || !row->IsA(SDK::UHorizontalBox::StaticClass())) return false;
    auto* toggle = Toggle(widget, L"Mask", 40.0f);
    auto* choices = static_cast<SDK::UVerticalBox*>(Spawn(SDK::UVerticalBox::StaticClass(), widget->WidgetTree));
    if (!toggle || !choices) return false;
    tab.Set(toggle);
    panel.Set(choices);
    if (!Place(Add(row, toggle), widget->BallTabButton->Slot, 0, 0) || !Add(widget->PanelSwitcher, choices)) {
        RemoveMenu();
        return false;
    }

    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        if (i == DogHat && !allowDogHat) continue;
        auto* choice = Toggle(widget, options[i].label, 60.0f);
        auto* box = static_cast<SDK::USizeBox*>(Spawn(SDK::USizeBox::StaticClass(), widget->WidgetTree));
        SDK::Params::SizeBox_SetHeightOverride height{};
        height.InHeightOverride = 60.0f;
        if (!choice || !box || !Invoke(box, "SizeBox", "SetHeightOverride", &height) ||
            !Add(box, choice) || !Add(choices, box)) {
            RemoveMenu();
            return false;
        }
        buttons[i].Set(choice);
        Check(choice, i == selection);
    }
    auto* chainToggle = Toggle(widget, L"Chain", 40.0f);
    auto* chains = static_cast<SDK::UVerticalBox*>(Spawn(SDK::UVerticalBox::StaticClass(), widget->WidgetTree));
    if (!chainToggle || !chains) { RemoveMenu(); return false; }
    chainTab.Set(chainToggle);
    chainPanel.Set(chains);
    if (!Place(Add(row, chainToggle), widget->BallTabButton->Slot, 0, 0) || !Add(widget->PanelSwitcher, chains)) {
        RemoveMenu();
        return false;
    }
    const wchar_t* labels[] = {L"No Chain", L"Baby", L"Cannabis"};
    for (int i = 0; i < static_cast<int>(chainButtons.size()); ++i) {
        auto* choice = Toggle(widget, labels[i], 60.0f);
        if (!choice || !Add(chains, choice)) { RemoveMenu(); return false; }
        chainButtons[i].Set(choice);
        Check(choice, i == chainSelection);
    }
    for (std::size_t index = 0; index < std::size(headAccessories); ++index) {
        if (!(allowHead & headBits[index])) continue;
        auto& accessory = headAccessories[index];
        auto* accessoryToggle = Toggle(widget, accessory.category, 40.0f);
        auto* choicesPanel = static_cast<SDK::UVerticalBox*>(Spawn(SDK::UVerticalBox::StaticClass(), widget->WidgetTree));
        if (!accessoryToggle || !choicesPanel) { RemoveMenu(); return false; }
        accessory.tab.Set(accessoryToggle);
        accessory.panel.Set(choicesPanel);
        if (!Place(Add(row, accessoryToggle), widget->BallTabButton->Slot, 0, 0) || !Add(widget->PanelSwitcher, choicesPanel)) {
            RemoveMenu();
            return false;
        }
        for (int i = 0; i < static_cast<int>(accessory.buttons.size()); ++i) {
            auto* choice = Toggle(widget, accessory.labels[i], 60.0f);
            if (!choice || !Add(choicesPanel, choice)) { RemoveMenu(); return false; }
            accessory.buttons[i].Set(choice);
            Check(choice, i == accessory.selection);
        }
    }
    dogHatAvailable = allowDogHat;
    availableHead = allowHead;
    menuWidget = widget;
    menuIndex = widget->Index;
    return true;
}

inline auto Settings() { return PsoRelay::ExeDirectory() / L"PSOCosmetics" / L"FaceMask.ini"; }

inline bool Save(int value) {
    const auto path = Settings();
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    return !error && WritePrivateProfileStringW(L"Accessories", L"Mask", std::to_wstring(value).c_str(), path.c_str());
}

inline int savedHairStyle = -1;

inline void SaveHairStyle(int style) {
    if (!PsoMaskAppearance::ValidHair(style) || style == savedHairStyle) return;
    if (WritePrivateProfileStringW(L"Accessories", L"HairStyle", std::to_wstring(style).c_str(), Settings().c_str())) {
        savedHairStyle = style;
    }
}

inline bool ClickEnding(SDK::UButton* button, bool mouse) {
    SDK::Params::Button_IsPressed pressed{};
    if (!Invoke(button, "Button", "IsPressed", &pressed) || !pressed.ReturnValue) return false;
    if (mouse) {
        SDK::Params::Widget_IsHovered hovered{};
        return Invoke(button, "Widget", "IsHovered", &hovered) && hovered.ReturnValue;
    }
    SDK::Params::Widget_HasKeyboardFocus focused{};
    return Invoke(button, "Widget", "HasKeyboardFocus", &focused) && focused.ReturnValue;
}

inline void ObserveRelease(UINT message, WPARAM key) {
    if (!Live(menuWidget, menuIndex) || !Active()) return;
    const bool mouse = message == WM_LBUTTONUP;
    if (!mouse && (message != WM_KEYUP || (key != VK_RETURN && key != VK_SPACE))) return;
    if (ClickEnding(menuWidget->Save, mouse)) pendingAction = EditAction::Save;
    else if (ClickEnding(menuWidget->Cancel, mouse)) pendingAction = EditAction::Cancel;
}

inline void EnableEditButtons() {
    SDK::Params::Widget_SetIsEnabled state{};
    state.bInIsEnabled = true;
    Invoke(menuWidget->Save, "Widget", "SetIsEnabled", &state);
    Invoke(menuWidget->Cancel, "Widget", "SetIsEnabled", &state);
}

inline void Poll() {
    if (!Live(menuWidget, menuIndex) || !tab.Alive() || !panel.Alive()) return;
    const auto action = pendingAction;
    pendingAction = EditAction::None;
    if (action == EditAction::Save && (selection != DogHat || DogHatAllowed(SDK::UWorld::GetWorld()))) {
        if (Save(selection)) {
            savedSelection = selection;
            SaveHairStyle(Style(menuWidget->SP_PlayerAppearance));
            PsoRelay::Diagnostic("FaceMaskSelection", std::to_string(savedSelection));
        } else {
            PsoRelay::Diagnostic("FaceMaskSelection", "SAVE_FAILED");
        }
    } else if (action == EditAction::Cancel || !Active()) {
        selection = savedSelection;
    }
    if (action == EditAction::Save && chainSelection != savedChain) {
        const auto path = Settings();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (!error && WritePrivateProfileStringW(L"Accessories", L"Chain",
                                                std::to_wstring(chainSelection).c_str(), path.c_str())) {
            savedChain = chainSelection;
        }
    } else if (action == EditAction::Cancel || !Active()) {
        chainSelection = savedChain;
    }
    if (chainTab.Alive() && chainPanel.Alive()) {
        auto* chainToggle = static_cast<SDK::UCheckBox*>(chainTab.widget);
        SDK::Params::WidgetSwitcher_GetActiveWidget currentChain{};
        if (Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "GetActiveWidget", &currentChain)) {
            bool open = currentChain.ReturnValue == chainPanel.widget;
            if (!open && !chainWasOpen && Active() && PathVisible(chainToggle) && Checked(chainToggle)) {
                SDK::Params::WidgetSwitcher_SetActiveWidget change{};
                change.Widget = chainPanel.widget;
                open = Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "SetActiveWidget", &change);
            }
            if (Checked(chainToggle) != open) Check(chainToggle, open);
            chainWasOpen = open;
            for (int i = 0; i < static_cast<int>(chainButtons.size()); ++i) {
                if (!chainButtons[i].Alive()) continue;
                auto* choice = static_cast<SDK::UCheckBox*>(chainButtons[i].widget);
                if (open && Active() && action == EditAction::None && Checked(choice) && i != chainSelection) {
                    chainSelection = i;
                    break;
                }
            }
            for (int i = 0; i < static_cast<int>(chainButtons.size()); ++i) {
                if (!chainButtons[i].Alive()) continue;
                auto* choice = static_cast<SDK::UCheckBox*>(chainButtons[i].widget);
                if (Checked(choice) != (i == chainSelection)) Check(choice, i == chainSelection);
            }
        }
    }
    for (auto& accessory : headAccessories) {
        if (action == EditAction::Save && accessory.selection != accessory.saved) {
            const auto path = Settings();
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (!error && WritePrivateProfileStringW(L"Accessories", accessory.settingsKey,
                                                    std::to_wstring(accessory.selection).c_str(), path.c_str())) {
                accessory.saved = accessory.selection;
            }
        } else if (action == EditAction::Cancel || !Active()) {
            accessory.selection = accessory.saved;
        }
        if (accessory.tab.Alive() && accessory.panel.Alive()) {
            auto* accessoryToggle = static_cast<SDK::UCheckBox*>(accessory.tab.widget);
            SDK::Params::WidgetSwitcher_GetActiveWidget currentAccessory{};
            if (Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "GetActiveWidget", &currentAccessory)) {
                bool open = currentAccessory.ReturnValue == accessory.panel.widget;
                if (!open && !accessory.wasOpen && Active() && PathVisible(accessoryToggle) && Checked(accessoryToggle)) {
                    SDK::Params::WidgetSwitcher_SetActiveWidget change{};
                    change.Widget = accessory.panel.widget;
                    open = Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "SetActiveWidget", &change);
                }
                if (Checked(accessoryToggle) != open) Check(accessoryToggle, open);
                accessory.wasOpen = open;
                for (int i = 0; i < static_cast<int>(accessory.buttons.size()); ++i) {
                    if (!accessory.buttons[i].Alive()) continue;
                    auto* choice = static_cast<SDK::UCheckBox*>(accessory.buttons[i].widget);
                    if (open && Active() && action == EditAction::None && Checked(choice) && i != accessory.selection) {
                        accessory.selection = i;
                        break;
                    }
                }
                for (int i = 0; i < static_cast<int>(accessory.buttons.size()); ++i) {
                    if (!accessory.buttons[i].Alive()) continue;
                    auto* choice = static_cast<SDK::UCheckBox*>(accessory.buttons[i].widget);
                    if (Checked(choice) != (i == accessory.selection)) Check(choice, i == accessory.selection);
                }
            }
        }
    }
    auto* toggle = static_cast<SDK::UCheckBox*>(tab.widget);
    SDK::Params::WidgetSwitcher_GetActiveWidget current{};
    if (!Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "GetActiveWidget", &current)) return;
    bool open = current.ReturnValue == panel.widget;
    if (!open && !wasOpen && Active() && PathVisible(toggle) && Checked(toggle)) {
        SDK::Params::WidgetSwitcher_SetActiveWidget p{};
        p.Widget = panel.widget;
        open = Invoke(menuWidget->PanelSwitcher, "WidgetSwitcher", "SetActiveWidget", &p);
    }
    if (Checked(toggle) != open) Check(toggle, open);
    wasOpen = open;
    if (open && Active() && action == EditAction::None) {
        for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
            if (i != selection && (i != DogHat || DogHatAllowed(SDK::UWorld::GetWorld())) && buttons[i].Alive() &&
                Checked(static_cast<SDK::UCheckBox*>(buttons[i].widget))) {
                selection = i;
                break;
            }
        }
    }
    if (Active() && (selection != savedSelection || chainSelection != savedChain ||
                     std::any_of(std::begin(headAccessories), std::end(headAccessories),
                                 [](const auto& accessory) { return accessory.selection != accessory.saved; }))) EnableEditButtons();
    for (int i = 0; i < static_cast<int>(buttons.size()); ++i) {
        auto* choice = static_cast<SDK::UCheckBox*>(buttons[i].widget);
        if (buttons[i].Alive() && Checked(choice) != (i == selection)) Check(choice, i == selection);
    }
}

inline int SavedHeadAccessories() {
    return (headAccessories[0].saved ? PsoMaskAppearance::SantaHat : 0) |
        (headAccessories[1].saved ? PsoMaskAppearance::UrbanGlasses : 0);
}

inline void PublishAppearance() {
    if (!loaded) return;
    auto* world = SDK::UWorld::GetWorld();
    auto* instance = Instance(world);
    if (!instance) return;
    auto& appearance = instance->SP_PlayerAppearance;
    const int head = SavedHeadAccessories() & AllowedHead(instance->SteamID.ToString());
    int hair = Style(appearance);
    if ((savedSelection || savedChain || head) && hair == 0 && savedHairStyle > 0 && PsoMaskAppearance::ValidHair(savedHairStyle)) {
        hair = savedHairStyle;
    }
    if ((savedSelection || savedChain || head) && !Active() && hair > 0) SaveHairStyle(hair);
    const int mask = savedSelection == DogHat && !DogHatAllowed(world) ? 0 : savedSelection;

    const int outgoing = Active() ? hair : PsoMaskAppearance::Encode(hair, mask, savedChain, head);
    if (RawStyle(appearance) != outgoing) Style(appearance, outgoing);
    if (Active() && RawStyle(view.widget->SP_PlayerAppearance) != Style(view.widget->SP_PlayerAppearance)) {
        auto& draft = view.widget->SP_PlayerAppearance;
        Style(draft, Style(draft));
    }
}

struct RemoteMask {
    SDK::ASP_Character_C* character;
    int characterIndex;
    int mask;
    SDK::UStaticMeshComponent* mesh;
    int meshIndex;
};
inline std::vector<RemoteMask> remoteMasks;

inline void RestoreNativeHairMaterial(SDK::USkeletalMeshComponent* hair, SDK::UTexture* texture,
                                      const SDK::FLinearColor& color) {
    const float brightness = std::clamp(color.A, 0.0f, 1.0f);
    const SDK::FLinearColor tint{color.R * brightness, color.G * brightness, color.B * brightness, 1.0f};
    SDK::FName textureName{}, colorName{};
    if (!Name(L"Texture", textureName) || !Name(L"Color", colorName)) return;
    const int count = hair->GetNumMaterials();
    for (int slot = 0; slot < count && slot < 64; ++slot) {
        auto* material = hair->GetMaterial(slot);
        if (!material) continue;
        auto* dynamic = material->IsA(SDK::UMaterialInstanceDynamic::StaticClass())
            ? static_cast<SDK::UMaterialInstanceDynamic*>(material) : nullptr;
        if (!dynamic) {
            SDK::Params::PrimitiveComponent_CreateDynamicMaterialInstance create{};
            create.ElementIndex = slot;
            create.SourceMaterial = material;
            if (!Invoke(hair, "PrimitiveComponent", "CreateDynamicMaterialInstance", &create)) continue;
            dynamic = create.ReturnValue;
        }
        if (!dynamic) continue;
        SDK::Params::MaterialInstanceDynamic_K2_GetTextureParameterValue currentTexture{};
        currentTexture.ParameterName = textureName;
        if (!Invoke(dynamic, "MaterialInstanceDynamic", "K2_GetTextureParameterValue", &currentTexture)
            || currentTexture.ReturnValue != texture) {
            SDK::Params::MaterialInstanceDynamic_SetTextureParameterValue parameter{};
            parameter.ParameterName = textureName;
            parameter.Value = texture;
            Invoke(dynamic, "MaterialInstanceDynamic", "SetTextureParameterValue", &parameter);
        }
        SDK::Params::MaterialInstanceDynamic_K2_GetVectorParameterValue currentColor{};
        currentColor.ParameterName = colorName;
        const bool read = Invoke(dynamic, "MaterialInstanceDynamic", "K2_GetVectorParameterValue", &currentColor);
        const auto& previous = currentColor.ReturnValue;
        if (!read || previous.R != tint.R || previous.G != tint.G || previous.B != tint.B || previous.A != tint.A) {
            SDK::Params::MaterialInstanceDynamic_SetVectorParameterValue parameter{};
            parameter.ParameterName = colorName;
            parameter.Value = tint;
            Invoke(dynamic, "MaterialInstanceDynamic", "SetVectorParameterValue", &parameter);
        }
    }
}

template<class Character, class Params>
inline void RestoreNativeHair(Character* character, const SDK::FSP_PlayerAppearance& appearance, const char* owner) {
    const auto style = Style(appearance);
    auto* hair = character->Hair;
    if (style < 0 || style > 6 || !hair) return;

    auto& styles = character->SP_HairStyle;
    SDK::USkeletalMesh* expected = nullptr;
    for (int index = 0; index < styles.Max(); ++index) {
        if (!styles.IsValidIndex(index) || styles[index].Key() != style) continue;
        expected = styles[index].Value();
        break;
    }
    if (!expected) return;
    if (hair->SkeletalMesh != expected) {
        auto* fn = character->Class->GetFunction(owner, "UpdateHairAppearance");

        Params params{};
        params.HairStyle = style;
        params.HairColor = HairColor(appearance);

        hair->SetSkeletalMesh(expected, true);
        if (fn && !(fn->FunctionFlags & 0x40)) {
            auto& current = character->SP_PlayerAppearance;
            const int raw = RawStyle(current);
            Style(current, style);
            character->ProcessEvent(fn, &params);
            Style(current, raw);
        }
    }
    if (hair->SkeletalMesh != expected) return;
    auto& textures = character->SP_HairTexture;
    for (int index = 0; index < textures.Max(); ++index) {
        if (!textures.IsValidIndex(index) || textures[index].Key() != style) continue;
        if (auto* texture = textures[index].Value()) RestoreNativeHairMaterial(hair, texture, HairColor(appearance));
        break;
    }
    if (!IsVisible(hair)) Visible(hair, true);
    if (hair->bHiddenInGame) {
        SDK::Params::SceneComponent_SetHiddenInGame params{};
        params.NewHidden = false;
        Invoke(hair, "SceneComponent", "SetHiddenInGame", &params);
    }
}

struct ChainAttachment {
    SDK::ACharacter* wearer = nullptr;
    int wearerIndex = -1;
    SDK::UStaticMeshComponent* chain = nullptr;
    int chainIndex = -1;
    int worn = 0;
    SDK::FName leftShoulder{}, rightShoulder{};
    SDK::FRotator restRotation{};
    float restShoulderAngle = 0.0f;
    float appliedRoll = 0.0f;
    bool followShoulders = false;
};

inline void RenderChain(ChainAttachment& attachment, SDK::ACharacter* target, int style) {
    auto& [wearer, wearerIndex, chain, chainIndex, worn, leftShoulder, rightShoulder,
           restRotation, restShoulderAngle, appliedRoll, followShoulders] = attachment;
    if (target != wearer || worn != style || !Live(wearer, wearerIndex) || !Live(chain, chainIndex)) {
        if (Live(chain, chainIndex)) Destroy(chain);
        chain = nullptr;
        wearer = target;
        wearerIndex = target ? target->Index : -1;
        worn = style;
        followShoulders = false;
        appliedRoll = 0.0f;
    }
    if (!target || !target->Mesh || style <= 0 || style >= std::size(chainAssets)) return;

    const auto shoulderAngle = [&]() {
        const auto world = chain->K2_GetComponentToWorld();
        const auto left = SDK::UKismetMathLibrary::InverseTransformLocation(world, target->Mesh->GetSocketLocation(leftShoulder));
        const auto right = SDK::UKismetMathLibrary::InverseTransformLocation(world, target->Mesh->GetSocketLocation(rightShoulder));
        const float lateral = right.Y - left.Y;
        const float vertical = right.Z - left.Z;
        return std::atan2(vertical * (lateral < 0.0f ? -1.0f : 1.0f), std::fabs(lateral)) * 57.29578f;
    };
    if (chain) {
        if (!followShoulders) return;
        const auto velocity = target->GetVelocity();
        const float speed = std::hypot(velocity.X, velocity.Y);
        const float blend = std::clamp((speed - 100.0f) / 320.0f, 0.0f, 1.0f);
        const float desired = std::clamp(appliedRoll - (shoulderAngle() - restShoulderAngle), -8.0f, 8.0f) * blend;
        const float roll = blend == 0.0f ? 0.0f : appliedRoll + 0.65f * (desired - appliedRoll);
        if (std::fabs(roll - appliedRoll) < 0.05f && (blend > 0.0f || appliedRoll == 0.0f)) return;
        SDK::FRotator correction{};
        correction.Roll = roll;
        SDK::Params::SceneComponent_K2_SetRelativeRotation move{};
        move.NewRotation = SDK::UKismetMathLibrary::ComposeRotators(correction, restRotation);
        move.bTeleport = true;
        if (Invoke(chain, "SceneComponent", "K2_SetRelativeRotation", &move)) appliedRoll = roll;
        return;
    }
    auto boneExists = [target](const wchar_t* name, SDK::FName& socket) {
        SDK::Params::SkinnedMeshComponent_GetBoneIndex bone{};
        if (!Name(name, bone.BoneName) ||
            !Invoke(target->Mesh, "SkinnedMeshComponent", "GetBoneIndex", &bone) ||
            bone.ReturnValue < 0) return false;
        socket = bone.BoneName;
        return true;
    };
    SDK::FName neck{};
    const wchar_t* neckBone = L"neck_01";
    if (!boneExists(neckBone, neck)) {
        neckBone = L"Neck";
        if (!boneExists(neckBone, neck)) {
            neckBone = L"Head";
            if (!boneExists(neckBone, neck)) return;
        }
    }
    auto* mesh = LoadMesh(chainAssets[style]);
    if (!mesh) return;
    HairFit fit{1.0f, {}};
    fit.axisScale = style == 1 ? SDK::FVector{1.25f, 1.18f, 0.92f}
                               : SDK::FVector{1.30f, 0.99f, 0.72f};
    chain = Attach(target, mesh, fit, false, nullptr, true);
    if (!chain) return;

    SDK::Params::SceneComponent_K2_GetComponentRotation bodyRotation{};
    SDK::Params::SceneComponent_K2_SetWorldLocationAndRotation placement{};
    if (!Invoke(target->Mesh, "SceneComponent", "K2_GetComponentRotation", &bodyRotation)) {
        Destroy(chain);
        chain = nullptr;
        return;
    }
    placement.NewLocation = target->Mesh->GetSocketLocation(neck);
    placement.NewLocation.Z += std::wstring_view(neckBone) == L"Head" ? -5.5f : 6.0f;
    if (style == 2) placement.NewLocation.Z -= 1.5f;
    placement.NewRotation = bodyRotation.ReturnValue;
    placement.NewRotation.Yaw += 90.0f;
    const float facing = placement.NewRotation.Yaw * (3.14159265f / 180.0f);
    const float offset = style == 1 ? 5.0f : 4.2f;
    placement.NewLocation.X += offset * std::cos(facing);
    placement.NewLocation.Y += offset * std::sin(facing);
    placement.bTeleport = true;
    SDK::Params::SceneComponent_K2_SetRelativeRotation rotation{};
    rotation.NewRotation.Yaw = 90.0f;
    rotation.NewRotation.Pitch = style == 1 ? -11.0f : -9.0f;
    rotation.bTeleport = true;
    if (!Invoke(chain, "SceneComponent", "K2_SetWorldLocationAndRotation", &placement) ||
        !Invoke(chain, "SceneComponent", "K2_SetRelativeRotation", &rotation)) {
        Destroy(chain);
        chain = nullptr;
        return;
    }

    SDK::FName chest{};
    bool attachedToChest = false;
    for (auto* candidate : {L"spine_03", L"UpperChest", L"Chest", L"spine_02", L"Spine2", neckBone}) {
        if (!boneExists(candidate, chest)) continue;
        SDK::Params::SceneComponent_K2_AttachToComponent follow{};
        follow.Parent = target->Mesh;
        follow.SocketName = chest;
        follow.LocationRule = follow.RotationRule = follow.ScaleRule = SDK::EAttachmentRule::KeepWorld;
        attachedToChest = Invoke(chain, "SceneComponent", "K2_AttachToComponent", &follow) && follow.ReturnValue;
        if (attachedToChest) break;
    }
    if (!FinishAttachment(target,chain)) {
        Destroy(chain);
        chain = nullptr;
        PsoRelay::Diagnostic("ChainAttachment", "COMPONENT_REGISTRATION_FAILED");
        return;
    }
    chainIndex = chain->Index;
    if (!attachedToChest) {
        PsoRelay::Diagnostic("ChainAttachment", "CHEST_BONE_UNAVAILABLE");
    } else if (style == 1 &&
        ((boneExists(L"clavicle_l", leftShoulder) && boneExists(L"clavicle_r", rightShoulder)) ||
         (boneExists(L"LeftShoulder", leftShoulder) && boneExists(L"RightShoulder", rightShoulder)) ||
         (boneExists(L"upperarm_l", leftShoulder) && boneExists(L"upperarm_r", rightShoulder)))) {
        restRotation = chain->RelativeRotation;
        restShoulderAngle = shoulderAngle();
        followShoulders = true;
    }
}

inline ChainAttachment localChain;
inline std::unordered_map<SDK::ACharacter*, ChainAttachment> remoteChains;

inline void RenderHeadAccessory(HeadAttachment& attachment, const HeadAccessory& accessory,
                                SDK::ACharacter* target, bool selected) {
    if (!selected || !target || target != attachment.wearer ||
        !Live(attachment.wearer, attachment.wearerIndex) ||
        !Live(attachment.component, attachment.componentIndex)) {
        if (Live(attachment.component, attachment.componentIndex)) Destroy(attachment.component);
        attachment = {};
    }
    if (!selected || !target || !target->Mesh) return;
    if (!attachment.component) {
        if (auto* mesh = LoadMesh(accessory.asset)) {
            if (auto* component = Attach(target, mesh, accessory.fit, true))
                attachment = {target, component, target->Index, component->Index};
        }
    }
    if (attachment.component) ApplyWorldScale(attachment.component, target->Mesh, accessory.fit, true);
}

using HeadAttachments = std::array<HeadAttachment, std::size(headAccessories)>;
inline std::unordered_map<SDK::ACharacter*, HeadAttachments> remoteHeadAttachments;

inline void RenderReplicated(SDK::UWorld* world, SDK::ACharacter* local) {
    SDK::TArray<SDK::AActor*> actors{};
    if (world) SDK::UGameplayStatics::GetAllActorsOfClass(world, SDK::ASP_Character_C::StaticClass(), &actors);
    struct Target { SDK::ASP_Character_C* character; int mask; };
    std::vector<Target> targets;
    std::unordered_map<SDK::ACharacter*, ChainAttachment> activeChains;
    std::unordered_map<SDK::ACharacter*, HeadAttachments> activeHeads;
    if (actors.Num() >= 0 && actors.Num() <= 128) for (auto* actor : actors) {
        if (!actor || !actor->IsA(SDK::ASP_Character_C::StaticClass())) continue;
        auto* character = static_cast<SDK::ASP_Character_C*>(actor);
        auto* state = character->PlayerState;
        if (!state || !state->IsA(SDK::AMP_PlayerState_C::StaticClass())) continue;
        const auto* player = static_cast<SDK::AMP_PlayerState_C*>(state);
        const auto* appearance = &character->SP_PlayerAppearance;
        const int stateStyle = RawStyle(player->SP_PlayerAppearance);
        const int pawnStyle = RawStyle(*appearance);
        if (PsoMaskAppearance::Head(stateStyle) ||
            !(PsoMaskAppearance::Mask(pawnStyle) || PsoMaskAppearance::Chain(pawnStyle) || PsoMaskAppearance::Head(pawnStyle))) {
            appearance = &player->SP_PlayerAppearance;
        }
        const int style = RawStyle(*appearance);
        const int mask = PsoMaskAppearance::Mask(style);
        const int chain = PsoMaskAppearance::Chain(style);
        const int head = PsoMaskAppearance::Head(style);
        if (!(mask || chain || head)) continue;
        RestoreNativeHair<SDK::ASP_Character_C, SDK::Params::SP_Character_C_UpdateHairAppearance>(character, *appearance, "SP_Character_C");
        if (head && character != local) {
            auto previous = remoteHeadAttachments.extract(character);
            auto& attachments = activeHeads[character];
            if (!previous.empty()) attachments = previous.mapped();
            for (size_t i = 0; i < attachments.size(); ++i)
                RenderHeadAccessory(attachments[i], headAccessories[i], character, (head & headBits[i]) != 0);
        }
        if (chain && character != local) {
            auto previous = remoteChains.extract(character);
            auto& attachment = activeChains[character];
            if (!previous.empty()) attachment = previous.mapped();
            RenderChain(attachment, character, chain);
        }
        if (!mask) continue;
        if (mask == DogHat && !DogHatAllowed(player->SteamID.ToString())) continue;
        if (character != local) targets.push_back({character, mask});
    }
    for (auto& [character, attachment] : remoteChains) RenderChain(attachment, nullptr, 0);
    remoteChains.swap(activeChains);
    for (auto& [character, attachments] : remoteHeadAttachments)
        for (size_t i = 0; i < attachments.size(); ++i)
            RenderHeadAccessory(attachments[i], headAccessories[i], nullptr, false);
    remoteHeadAttachments.swap(activeHeads);
    for (auto it = remoteMasks.begin(); it != remoteMasks.end();) {
        const bool wanted = std::any_of(targets.begin(), targets.end(), [&](const Target& target) {
            return target.character == it->character && target.mask == it->mask;
        });
        if (!wanted || !Live(it->character, it->characterIndex) || !Live(it->mesh, it->meshIndex)) {
            if (Live(it->mesh, it->meshIndex)) Destroy(it->mesh);
            it = remoteMasks.erase(it);
        } else ++it;
    }
    for (const auto& target : targets) {
        const auto existing = std::find_if(remoteMasks.begin(), remoteMasks.end(), [&](const RemoteMask& item) {
            return item.character == target.character;
        });
        const auto& option = options[target.mask];
        if (existing != remoteMasks.end()) {
            ApplyWorldScale(existing->mesh, target.character->Mesh, option.fit, true);
            continue;
        }
        auto* asset = LoadMesh(option.asset);
        auto* mesh = asset ? Attach(target.character, asset, option.fit, true) : nullptr;
        if (mesh) remoteMasks.push_back({target.character, target.character->Index, target.mask, mesh, mesh->Index});
    }
}

inline SDK::ACharacter* wearer = nullptr;
inline int wearerIndex = -1;
inline SDK::UStaticMeshComponent* component = nullptr;
inline int componentIndex = -1;
inline int attached = 0;

inline void Tick() {
    if (!loaded) {
        const auto value = GetPrivateProfileIntW(L"Accessories", L"Mask", 0, Settings().c_str());
        if (value < std::size(options)) selection = savedSelection = static_cast<int>(value);
        savedHairStyle = static_cast<int>(GetPrivateProfileIntW(L"Accessories", L"HairStyle", -1, Settings().c_str()));
        const auto chain = GetPrivateProfileIntW(L"Accessories", L"Chain", 0, Settings().c_str());
        if (chain < std::size(chainAssets)) chainSelection = savedChain = static_cast<int>(chain);
        for (auto& accessory : headAccessories) {
            const auto value = GetPrivateProfileIntW(L"Accessories", accessory.settingsKey, 0, Settings().c_str());
            accessory.selection = accessory.saved = value == 1 ? 1 : 0;
        }
        loaded = true;
    }
    auto* world = SDK::UWorld::GetWorld();
    const bool allowDogHat = DogHatAllowed(world);
    auto* account = Instance(world);
    const int allowHead = account ? AllowedHead(account->SteamID.ToString()) : 0;
    auto* widget = Live(view.widget, view.widgetIndex) ? view.widget : nullptr;
    if (widget != menuWidget || (widget && (!Live(menuWidget, menuIndex) || allowDogHat != dogHatAvailable || allowHead != availableHead))) {
        RemoveMenu();
        if (widget && !Install(widget, allowDogHat, allowHead)) PsoRelay::Diagnostic("FaceMaskMenu", "INSTALL_FAILED");
        else if (widget) {
            auto& draft = widget->SP_PlayerAppearance;
            if ((savedSelection || savedChain) && Style(draft) == 0 && savedHairStyle > 0 && PsoMaskAppearance::ValidHair(savedHairStyle)) {
                Style(draft, savedHairStyle);
            }
            PsoRelay::Diagnostic("FaceMaskMenu", "READY");
        }
    }
    Poll();
    PublishAppearance();
    auto* local = world ? SDK::UGameplayStatics::GetPlayerCharacter(world, 0) : nullptr;
    if (world && (!local || !local->IsA(SDK::ASP_Character_C::StaticClass()))) {
        static ULONGLONG nextPreload = 0;
        const auto now = GetTickCount64();
        if (now >= nextPreload) {
            nextPreload = now + 1000;
            if (auto* instance = Instance(world)) {
                const int style = Style(instance->SP_PlayerAppearance);
                if (Allowed(style, instance->SteamID.ToString())) {
                    LoadMesh(Asset(style));
                    if (style == PsoLeagueHairPolicy::CustomStyle) {
                        LoadAsset(L"/Game/PSOHair/M_PSO_HairColor.M_PSO_HairColor");
                    }
                }
                if (savedSelection && (savedSelection != DogHat || allowDogHat)) {
                    LoadMesh(options[savedSelection].asset);
                }
            }
        }
    }
    RenderReplicated(world, local);
    const int worn = selection == DogHat && !allowDogHat ? 0 : selection;
    SDK::ACharacter* target = widget ? widget->MM_Character : nullptr;
    if (local && local->IsA(SDK::ASP_Character_C::StaticClass())) {
        target = local;

        if (auto* instance = Instance(world); (worn || savedChain || SavedHeadAccessories()) && instance) {
            RestoreNativeHair<SDK::ASP_Character_C, SDK::Params::SP_Character_C_UpdateHairAppearance>(static_cast<SDK::ASP_Character_C*>(local), instance->SP_PlayerAppearance, "SP_Character_C");
        }
    }
    if (widget && widget->MM_Character && (worn || savedChain || chainSelection)) {
        RestoreNativeHair<SDK::AMM_Character_C, SDK::Params::MM_Character_C_UpdateHairAppearance>(
            widget->MM_Character, widget->SP_PlayerAppearance, "MM_Character_C");
    }
    const bool editing = widget && Active() && target == widget->MM_Character;
    RenderChain(localChain, target, editing ? chainSelection : savedChain);

    for (std::size_t i = 0; i < std::size(headAccessories); ++i) {
        auto& accessory = headAccessories[i];
        RenderHeadAccessory(accessory.attachment, accessory, target,
            (allowHead & headBits[i]) && (editing ? accessory.selection : accessory.saved));
    }
    if (target != wearer || attached != worn || !Live(wearer, wearerIndex) || !Live(component, componentIndex)) {
        if (Live(component, componentIndex)) Destroy(component);
        component = nullptr;
        wearer = target;
        wearerIndex = target ? target->Index : -1;
        attached = worn;
    }
    if (!target || !worn) return;
    if (component) {
        ApplyWorldScale(component, target->Mesh, options[worn].fit, true);
        return;
    }
    auto* mesh = LoadMesh(options[worn].asset);
    if (mesh) component = Attach(target, mesh, options[worn].fit, true);
    if (component) componentIndex = component->Index;
    PsoRelay::Diagnostic("FaceMaskAttachment", component ? "ATTACHED" : "FAILED");
}
}
