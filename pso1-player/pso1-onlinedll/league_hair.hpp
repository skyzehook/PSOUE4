#pragma once
#include <Windows.h>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include "SDK/Engine_classes.hpp"
#include "SDK/Engine_parameters.hpp"
#include "SDK/SP_Character_classes.hpp"
#include "SDK/MM_Character_classes.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "league_hair_policy.hpp"
#include "mask_appearance.hpp"
#include "reward_client.hpp"
#include "SDK/MP_PlayerState_classes.hpp"

namespace PsoLeagueHair {
inline int RawStyle(const SDK::FSP_PlayerAppearance& appearance) { return appearance.HairStyle_120_DFD8C66348535591316B808F57A8F7FD; }
inline int Style(const SDK::FSP_PlayerAppearance& appearance) { return PsoMaskAppearance::Hair(RawStyle(appearance)); }
inline void Style(SDK::FSP_PlayerAppearance& appearance, int value) { appearance.HairStyle_120_DFD8C66348535591316B808F57A8F7FD = value; }
inline const wchar_t* Asset(int style) {
    using namespace PsoLeagueHairPolicy;
    static constexpr const wchar_t* tintedAssets[TintCount] = {
        L"/Game/PSOHair/Hair1/SM_Hair_01.SM_Hair_01",
        L"/Game/PSOHair/Hair2/SM_Hair_02.SM_Hair_02",
        nullptr,
        L"/Game/PSOHair/Hair4/SM_Hair_04.SM_Hair_04",
        L"/Game/PSOHair/Hair5/SM_Hair_05.SM_Hair_05",
        L"/Game/PSOHair/Hair6/SM_Hair_06.SM_Hair_06",
        L"/Game/PSOHair/Hair7/SM_Hair_07.SM_Hair_07"
    };
    if (Tinted(style)) return tintedAssets[style - FirstTintedStyle];
    switch (style) {
    case CustomStyle: return L"/Game/PSOCosmetics/SM_PSO_LeagueDreads_HeadLocal.SM_PSO_LeagueDreads_HeadLocal";
    case Hair01: return L"/Game/PSOCosmetics/SM_PSO_Hair01.SM_PSO_Hair01";
    case Hair02: return L"/Game/PSOCosmetics/SM_PSO_Hair02.SM_PSO_Hair02";
    default: return nullptr;
    }
}
inline bool Allowed(int style, const std::string& steamId) {
    using namespace PsoLeagueHairPolicy;
    return PublicStyle(style) || (style == CustomStyle && PsoRewards::Hair(steamId));
}
inline std::mutex statusMutex;
inline std::string status = "WAITING_GAME_THREAD";
inline std::string scaleDetails;
inline void Report(const char* value) {
    std::lock_guard<std::mutex> lock(statusMutex);
    if (status != value) PsoRelay::Diagnostic("LeagueHairAttachment", value);
    status = value;
}
inline void WriteStatus() {   }
inline bool Live(SDK::UObject* object, int index) {
    constexpr auto destroying = static_cast<unsigned>(SDK::EObjectFlags::BeginDestroyed) |
                                static_cast<unsigned>(SDK::EObjectFlags::FinishDestroyed);
    return object && index >= 0 && SDK::UObject::GObjects->GetByIndex(index) == object &&
        !(static_cast<unsigned>(object->Flags) & destroying);
}
inline bool Invoke(SDK::UObject* object, const char* owner, const char* name, void* params) {
    if (!object || !object->Class) return false;
    auto* fn = object->Class->GetFunction(owner, name);
    if (!fn || !(fn->FunctionFlags & 0x400)) return false;
    object->ProcessEvent(fn, params); return true;
}
inline SDK::FTransform Identity() {
    SDK::FTransform transform{}; transform.Rotation.W = 1;
    transform.Scale3D.X = transform.Scale3D.Y = transform.Scale3D.Z = 1;
    return transform;
}
inline std::string VectorText(const SDK::FVector& value) {
    return std::to_string(value.X) + "," + std::to_string(value.Y) + "," + std::to_string(value.Z);
}
struct HairFit {
    float scale;
    SDK::FVector offset;
    bool mirrorHorizontally = false;
    float yaw = 0.0f;
    float roll = -90.0f;
    SDK::FVector axisScale{1.0f, 1.0f, 1.0f};
};
inline HairFit Fit(int style) {
    using namespace PsoLeagueHairPolicy;

    static constexpr HairFit tintedFits[TintCount] = {
        {0.71201f, {-0.06f, 108.02f, 1.12f}, false, 0.0f, 180.0f},
        {0.73551f, {-0.04f, 112.02f, 1.05f}, false, 0.0f, 180.0f},
        {1.0f, {}},
        {0.71541f, {0.02f, 109.31f, 0.54f}, false, 0.0f, 180.0f},
        {0.70595f, {-0.04f, 106.54f, 0.34f}, false, 0.0f, 180.0f},
        {0.71409f, {-0.04f, 108.05f, 0.65f}, false, 0.0f, 180.0f},
        {0.68463f, {0.35f, 102.87f, 1.41f}, false, 0.0f, 180.0f}
    };
    if (Tinted(style)) return tintedFits[style - FirstTintedStyle];

    switch (style) {
    case Hair01: return {0.1881f, {0.05f, 90.73f, -16.58f}};
    case Hair02: return {0.0058f, {0.65f, 121.10f, 6.23f}, false, 0.0f, -90.0f, {1.0f, 0.91f, 1.0f}};
    default: return {1.0f, {}};
    }
}
inline bool ApplyWorldScale(SDK::UStaticMeshComponent* component, SDK::USkeletalMeshComponent* body, HairFit fit, bool position) {

    SDK::Params::SceneComponent_K2_GetComponentScale base{};
    if (!Invoke(body, "SceneComponent", "K2_GetComponentScale", &base)) return false;
    const auto valid = [](float value) { return std::isfinite(value) && value >= 0.001f && value <= 100.0f; };
    if (!valid(base.ReturnValue.X) || !valid(base.ReturnValue.Y) || !valid(base.ReturnValue.Z)) return false;
    SDK::Params::SceneComponent_SetWorldScale3D set{};
    const float lateralScale = fit.mirrorHorizontally ? -fit.scale : fit.scale;
    set.NewScale = {
        base.ReturnValue.X * lateralScale * fit.axisScale.X,
        base.ReturnValue.Y * fit.scale * fit.axisScale.Y,
        base.ReturnValue.Z * fit.scale * fit.axisScale.Z,
    };
    if (!Invoke(component, "SceneComponent", "SetWorldScale3D", &set)) return false;
    SDK::Params::SceneComponent_K2_GetComponentScale actual{};
    if (!Invoke(component, "SceneComponent", "K2_GetComponentScale", &actual)) return false;
    SDK::FName head{};
    SDK::Params::SceneComponent_GetSocketTransform socket{};
    SDK::Params::StaticMeshComponent_GetLocalBounds bounds{};
    bool hasSocket = false;

    SDK::Params::KismetStringLibrary_Conv_StringToName n{}; n.inString = SDK::FString(L"Head");
    if (Invoke(SDK::UKismetStringLibrary::GetDefaultObj(), "KismetStringLibrary", "Conv_StringToName", &n)) {
        head = n.ReturnValue; socket.InSocketName = head; socket.TransformSpace = SDK::ERelativeTransformSpace::RTS_World;
        hasSocket = Invoke(body, "SceneComponent", "GetSocketTransform", &socket);
    }
    if (position) {
        if (!hasSocket) { PsoRelay::Diagnostic("LeagueHairSocketScale", "Unavailable"); return false; }
        const auto& scale = socket.ReturnValue.Scale3D;
        const auto validSocket = [](float v) { return std::isfinite(v) && std::fabs(v) >= 0.000001f; };
        if (!validSocket(scale.X) || !validSocket(scale.Y) || !validSocket(scale.Z)) { PsoRelay::Diagnostic("LeagueHairSocketScale", VectorText(scale)); return false; }
        SDK::Params::SceneComponent_K2_SetRelativeLocationAndRotation offset{};
        offset.NewLocation = {
            fit.offset.X * base.ReturnValue.X / scale.X,
            fit.offset.Y * base.ReturnValue.Y / scale.Y,
            fit.offset.Z * base.ReturnValue.Z / scale.Z,
        };
        offset.NewRotation.Roll = fit.roll;
        offset.NewRotation.Yaw = fit.yaw;
        offset.bTeleport = true;
        if (!Invoke(component, "SceneComponent", "K2_SetRelativeLocationAndRotation", &offset)) { PsoRelay::Diagnostic("LeagueHairSocketScale", "Relative transform unavailable"); return false; }
    }
    const bool hasBounds = Invoke(component, "StaticMeshComponent", "GetLocalBounds", &bounds);
    {
        std::lock_guard<std::mutex> lock(statusMutex);
        scaleDetails = "BodyComponentWorldScale=" + VectorText(base.ReturnValue) +
            "\nHairComponentWorldScale=" + VectorText(actual.ReturnValue) + "\n";
        if (hasSocket) scaleDetails += "HeadSocketWorldScale=" + VectorText(socket.ReturnValue.Scale3D) + "\n";
        if (hasBounds) scaleDetails += "HairLocalMinCM=" + VectorText(bounds.Min) + "\nHairLocalMaxCM=" + VectorText(bounds.Max) + "\n";
    }
    const float epsilon = 0.001f;
    return std::fabs(actual.ReturnValue.X-set.NewScale.X) < epsilon &&
        std::fabs(actual.ReturnValue.Y-set.NewScale.Y) < epsilon && std::fabs(actual.ReturnValue.Z-set.NewScale.Z) < epsilon;
}
inline bool Name(const wchar_t* text, SDK::FName& name) {
    SDK::Params::KismetStringLibrary_Conv_StringToName p{};
    p.inString = SDK::FString(text);
    if (!Invoke(SDK::UKismetStringLibrary::GetDefaultObj(), "KismetStringLibrary", "Conv_StringToName", &p)) return false;
    name = p.ReturnValue; return true;
}
inline SDK::UObject* LoadAsset(const wchar_t* asset) {
    if (!asset) return nullptr;
    struct CachedAsset { SDK::UObject* object = nullptr; int index = -1; };
    static std::unordered_map<std::wstring, CachedAsset> cache;
    auto& cached = cache[asset];
    if (Live(cached.object, cached.index)) return cached.object;
    auto* library = SDK::UKismetSystemLibrary::GetDefaultObj();
    SDK::Params::KismetSystemLibrary_MakeSoftObjectPath path{};
    path.PathString = SDK::FString(asset);
    if (!Invoke(library, "KismetSystemLibrary", "MakeSoftObjectPath", &path)) { Report("SOFT_PATH_FUNCTION_MISSING"); return nullptr; }
    SDK::Params::KismetSystemLibrary_Conv_SoftObjPathToSoftObjRef reference{};
    reference.SoftObjectPath = path.ReturnValue;
    if (!Invoke(library, "KismetSystemLibrary", "Conv_SoftObjPathToSoftObjRef", &reference)) { Report("SOFT_REFERENCE_FUNCTION_MISSING"); return nullptr; }
    SDK::Params::KismetSystemLibrary_LoadAsset_Blocking load{};
    load.Asset = reference.ReturnValue;
    if (!Invoke(library, "KismetSystemLibrary", "LoadAsset_Blocking", &load)) { Report("LOAD_FUNCTION_MISSING"); return nullptr; }
    if (!load.ReturnValue) { Report("ASSET_NOT_LOADED_CHECK_PAK_AND_GAME_LOG"); return nullptr; }
    cached = {load.ReturnValue, load.ReturnValue->Index};
    return cached.object;
}
inline SDK::UStaticMesh* LoadMesh(const wchar_t* asset) {
    auto* object = LoadAsset(asset);
    if (!object) return nullptr;
    if (!object->IsA(SDK::UStaticMesh::StaticClass())) { Report("ASSET_IS_NOT_STATIC_MESH"); return nullptr; }
    return static_cast<SDK::UStaticMesh*>(object);
}
inline bool Visible(SDK::USceneComponent* component, bool value) {
    SDK::Params::SceneComponent_SetVisibility p{}; p.bNewVisibility = value; p.bPropagateToChildren = false;
    return Invoke(component, "SceneComponent", "SetVisibility", &p);
}
inline bool IsVisible(SDK::USceneComponent* component) {
    SDK::Params::SceneComponent_IsVisible p{};
    return Invoke(component, "SceneComponent", "IsVisible", &p) && p.ReturnValue;
}
inline void Destroy(SDK::UActorComponent* component) {
    SDK::Params::ActorComponent_GetOwner owner{};
    if (Invoke(component,"ActorComponent","GetOwner",&owner) && owner.ReturnValue &&
        (!Live(owner.ReturnValue,owner.ReturnValue->Index) || owner.ReturnValue->bActorIsBeingDestroyed)) return;
    SDK::Params::ActorComponent_K2_DestroyComponent p{};
    p.Object = component;
    Invoke(component, "ActorComponent", "K2_DestroyComponent", &p);
}
}
#include "league_hair_menu.hpp"
namespace PsoLeagueHair {
inline SDK::FLinearColor HairColor(const SDK::FSP_PlayerAppearance& appearance) {
    return appearance.HairColor_123_0D81A3E14415E797E47550A171D62F35;
}
struct Target { SDK::ACharacter* character; SDK::USkeletalMeshComponent* hair; int style; SDK::FLinearColor color; };
inline int CharacterStyle(SDK::ACharacter* character) {
    if (character->IsA(SDK::ASP_Character_C::StaticClass())) return Style(static_cast<SDK::ASP_Character_C*>(character)->SP_PlayerAppearance);
    if (character->IsA(SDK::AMM_Character_C::StaticClass())) return Style(static_cast<SDK::AMM_Character_C*>(character)->SP_PlayerAppearance);
    return 0;
}
struct Attachment {
    SDK::ACharacter* character; int characterIndex; int style;
    SDK::UStaticMeshComponent* component; int componentIndex;
    SDK::USkeletalMeshComponent* oldHair; int oldHairIndex; bool wasVisible;
    SDK::UMaterialInstanceDynamic* tint = nullptr;
    int tintIndex = -1;
    SDK::FLinearColor lastColor{};
    bool colorApplied = false;
};
inline std::vector<Attachment> attachments;
inline bool UsesHairPalette(int style) {
    return style == PsoLeagueHairPolicy::CustomStyle || PsoLeagueHairPolicy::Tinted(style);
}
inline void SetTint(Attachment& entry, const SDK::FLinearColor& color) {
    if (!UsesHairPalette(entry.style)) return;
    if (!Live(entry.tint, entry.tintIndex)) {
        SDK::Params::PrimitiveComponent_CreateDynamicMaterialInstance create{};
        if (entry.style == PsoLeagueHairPolicy::CustomStyle) {
            auto* material = LoadAsset(L"/Game/PSOHair/M_PSO_HairColor.M_PSO_HairColor");
            if (!material || !material->IsA(SDK::UMaterialInterface::StaticClass())) return;
            create.SourceMaterial = static_cast<SDK::UMaterialInterface*>(material);
        }
        if (!Invoke(entry.component, "PrimitiveComponent", "CreateDynamicMaterialInstance", &create) || !create.ReturnValue) return;
        entry.tint = create.ReturnValue;
        entry.tintIndex = entry.tint->Index;
        entry.colorApplied = false;
        SDK::Params::PrimitiveComponent_GetNumMaterials count{};
        if (Invoke(entry.component, "PrimitiveComponent", "GetNumMaterials", &count)) {
            for (int i = 1; i < count.ReturnValue && i < 64; ++i) entry.component->SetMaterial(i, entry.tint);
        }
    }
    const auto& last = entry.lastColor;
    if (entry.colorApplied && last.R == color.R && last.G == color.G && last.B == color.B && last.A == color.A) return;
    SDK::Params::MaterialInstanceDynamic_SetVectorParameterValue parameter{};
    if (!Name(L"HairTint", parameter.ParameterName)) return;

    const float brightness = std::clamp(color.A, 0.0f, 1.0f);
    parameter.Value = {color.R * brightness, color.G * brightness, color.B * brightness, 1.0f};
    if (Invoke(entry.tint, "MaterialInstanceDynamic", "SetVectorParameterValue", &parameter)) {
        entry.lastColor = color;
        entry.colorApplied = true;
    }
}
inline void Remove(const Attachment& entry) {
    if (Live(entry.oldHair, entry.oldHairIndex)) {
        const bool nativeHasMesh = entry.oldHair->SkeletalMesh != nullptr;
        Visible(entry.oldHair, nativeHasMesh || entry.wasVisible);
    }
    if (Live(entry.component, entry.componentIndex)) Destroy(entry.component);
}
inline bool FinishAttachment(SDK::ACharacter* owner, SDK::UStaticMeshComponent* component) {

    SDK::Params::KismetMathLibrary_MakeTransform relative{};
    relative.Location = component->RelativeLocation;
    relative.Rotation = component->RelativeRotation;
    relative.Scale = component->RelativeScale3D;
    if (!Invoke(SDK::UKismetMathLibrary::GetDefaultObj(),"KismetMathLibrary","MakeTransform",&relative)) return false;
    SDK::Params::Actor_FinishAddComponent finish{};
    finish.Component = component;
    finish.bManualAttachment = true;
    finish.RelativeTransform = relative.ReturnValue;
    return Invoke(owner,"Actor","FinishAddComponent",&finish);
}

inline SDK::UStaticMeshComponent* Attach(SDK::ACharacter* character, SDK::UStaticMesh* mesh, HairFit fit,
                                         bool position, const wchar_t* socket = L"Head", bool deferRegistration = false) {
    if (!Live(character,character->Index) || character->bActorIsBeingDestroyed || !character->Mesh) return nullptr;
    SDK::FName head{};
    if (socket) {
        if (!Name(socket, head)) return nullptr;
        SDK::Params::SkinnedMeshComponent_GetBoneIndex bone{};
        bone.BoneName = head;
        if (!Invoke(character->Mesh, "SkinnedMeshComponent", "GetBoneIndex", &bone) || bone.ReturnValue < 0) {
            Report("HEAD_BONE_NOT_FOUND");
            return nullptr;
        }
    }
    SDK::Params::Actor_AddComponentByClass create{};
    create.Class_0 = SDK::UStaticMeshComponent::StaticClass();
    create.bManualAttachment = true; create.RelativeTransform = Identity(); create.bDeferredFinish = true;
    if (!Invoke(character, "Actor", "AddComponentByClass", &create) || !create.ReturnValue) { Report("ADD_COMPONENT_FAILED"); return nullptr; }
    if (!create.ReturnValue->IsA(SDK::UStaticMeshComponent::StaticClass())) { Destroy(create.ReturnValue); Report("WRONG_COMPONENT_CLASS"); return nullptr; }
    auto* component = static_cast<SDK::UStaticMeshComponent*>(create.ReturnValue);
    SDK::Params::SceneComponent_SetMobility mobility{}; mobility.NewMobility = SDK::EComponentMobility::Movable;
    if (!Invoke(component, "SceneComponent", "SetMobility", &mobility)) { Destroy(component); Report("MOBILITY_SETUP_FAILED"); return nullptr; }
    SDK::Params::PrimitiveComponent_SetCollisionEnabled collision{}; collision.NewType = SDK::ECollisionEnabled::NoCollision;
    if (!Invoke(component, "PrimitiveComponent", "SetCollisionEnabled", &collision)) { Destroy(component); Report("COLLISION_SETUP_FAILED"); return nullptr; }
    SDK::Params::StaticMeshComponent_SetStaticMesh set{}; set.NewMesh = mesh;
    if (!Invoke(component, "StaticMeshComponent", "SetStaticMesh", &set) || !set.ReturnValue) { Destroy(component); Report("SET_MESH_FAILED"); return nullptr; }
    SDK::Params::SceneComponent_K2_AttachToComponent attach{};
    attach.Parent = character->Mesh; attach.SocketName = head;
    attach.LocationRule = attach.RotationRule = SDK::EAttachmentRule::SnapToTarget;
    attach.ScaleRule = SDK::EAttachmentRule::KeepWorld;
    attach.bWeldSimulatedBodies = false;
    if (!Invoke(component, "SceneComponent", "K2_AttachToComponent", &attach) || !attach.ReturnValue) { Destroy(component); Report("HEAD_ATTACHMENT_FAILED"); return nullptr; }
    if (!ApplyWorldScale(component, character->Mesh, fit, position)) { Destroy(component); Report("WORLD_SCALE_SETUP_FAILED"); return nullptr; }
    if (!deferRegistration && !FinishAttachment(character,component)) {
        Destroy(component);
        Report("COMPONENT_REGISTRATION_FAILED");
        return nullptr;
    }
    return component;
}
inline void FastTick() {
    PsoLeagueHairMenu::Poll();
    if (!PsoLeagueHairMenu::Active()) return;
    const auto* widget = PsoLeagueHairMenu::view.widget;
    const int style = Style(widget->SP_PlayerAppearance);
    if (!UsesHairPalette(style)) return;
    for (auto& entry : attachments) {
        if (entry.character == widget->MM_Character && entry.style == style && Live(entry.component, entry.componentIndex)) {
            SetTint(entry, HairColor(widget->SP_PlayerAppearance));
            break;
        }
    }
}
inline void Tick() {
    auto* world = SDK::UWorld::GetWorld();
    if (!world) { Report("WAITING_WORLD"); return; }
    PsoLeagueHairMenu::Discover(world);
    PsoLeagueHairMenu::Poll();
    auto* local = SDK::UGameplayStatics::GetPlayerCharacter(world, 0);
    std::vector<Target> eligible;
    SDK::TArray<SDK::AActor*> actors;
    SDK::UGameplayStatics::GetAllActorsOfClass(world, SDK::ASP_Character_C::StaticClass(), &actors);
    const int count = actors.Num();
    if (count < 0 || count > 128) { Report("INVALID_ACTOR_COUNT"); return; }
    for (int i = 0; i < count; ++i) {
        auto* actor = actors[i];
        if (!actor || !actor->IsA(SDK::ASP_Character_C::StaticClass())) continue;
        auto* character = static_cast<SDK::ASP_Character_C*>(actor);

        if (character == local) {
            if (const auto* instance = PsoLeagueHairMenu::Instance(world)) {
                const auto& appearance = instance->SP_PlayerAppearance;
                const int style = Style(appearance);
                if (Allowed(style, instance->SteamID.ToString())) {
                    eligible.push_back({character, character->Hair, style, HairColor(appearance)});
                }
                continue;
            }
        }
        if (!character->PlayerState || !character->PlayerState->IsA(SDK::AMP_PlayerState_C::StaticClass())) continue;
        const auto* state = static_cast<SDK::AMP_PlayerState_C*>(character->PlayerState);
        const auto& appearance = PsoLeagueHairPolicy::Selected(Style(character->SP_PlayerAppearance))
            ? character->SP_PlayerAppearance : state->SP_PlayerAppearance;
        const int style = Style(appearance);
        if (Allowed(style, state->SteamID.ToString())) eligible.push_back({character, character->Hair, style, HairColor(appearance)});
    }
    SDK::TArray<SDK::AActor*> previews;
    SDK::UGameplayStatics::GetAllActorsOfClass(world, SDK::AMM_Character_C::StaticClass(), &previews);
    if (previews.Num() >= 0 && previews.Num() <= 16) for (int i = 0; i < previews.Num(); ++i) {
        auto* actor = previews[i];
        if (!actor || !actor->IsA(SDK::AMM_Character_C::StaticClass())) continue;
        auto* preview = static_cast<SDK::AMM_Character_C*>(actor);
        const auto selected = PsoLeagueHairMenu::PreviewStyle(preview, world);
        auto* instance=PsoLeagueHairMenu::Instance(world);
        const auto& menu = PsoLeagueHairMenu::view;
        const auto& appearance = PsoLeagueHairMenu::Active() && menu.widget->MM_Character == preview
            ? menu.widget->SP_PlayerAppearance : (instance ? instance->SP_PlayerAppearance : preview->SP_PlayerAppearance);
        if (Allowed(selected, instance ? instance->SteamID.ToString() : std::string{})) {
            eligible.push_back({preview, preview->Hair, selected, HairColor(appearance)});
        }
    }
    for (auto it = attachments.begin(); it != attachments.end();) {
        const bool selected = std::any_of(eligible.begin(), eligible.end(), [&](const Target& target) { return target.character == it->character && target.style == it->style; });
        if (!Live(it->character, it->characterIndex) || !Live(it->component, it->componentIndex) || !selected) {
            Remove(*it); it = attachments.erase(it);
        } else ++it;
    }
    if (eligible.empty()) { Report("NO_CUSTOM_HAIR_SELECTED"); return; }
    static ULONGLONG nextLoad[PsoLeagueHairPolicy::CustomCount]{};
    for (const auto& target : eligible) {
        auto* character = target.character;
        const auto existing = std::find_if(attachments.begin(), attachments.end(), [&](const Attachment& entry) { return entry.character == character; });
        if (existing != attachments.end()) {
            if (!ApplyWorldScale(existing->component, character->Mesh, Fit(target.style), PsoLeagueHairPolicy::PublicStyle(target.style))) {
                Remove(*existing); attachments.erase(existing); Report("WORLD_SCALE_UPDATE_FAILED"); continue;
            }
            if (Live(existing->oldHair, existing->oldHairIndex)) Visible(existing->oldHair, false);
            SetTint(*existing, target.color);
            Report("SELECTED_HAIR_ATTACHED"); continue;
        }
        const auto now = GetTickCount64();
        auto& retry = nextLoad[target.style - PsoLeagueHairPolicy::CustomStyle];
        if (now < retry) continue;
        auto* mesh = LoadMesh(Asset(target.style));
        if (!mesh) { retry = now + 1000; continue; }
        auto* component = Attach(character, mesh, Fit(target.style), PsoLeagueHairPolicy::PublicStyle(target.style));
        if (!component) continue;
        auto* old = target.hair;
        const bool visible = old ? IsVisible(old) : false;
        attachments.push_back({character,character->Index,target.style,component,component->Index,old,old ? old->Index : -1,visible});
        SetTint(attachments.back(), target.color);
        if (old) Visible(old, false);
        PsoRelay::Diagnostic("LeagueHairAttachedStyle", std::to_string(target.style));
        Report("SELECTED_HAIR_ATTACHED");
    }
}
}
