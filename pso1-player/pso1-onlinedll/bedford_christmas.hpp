#pragma once
#include "SDK/MatchController_Regulation_classes.hpp"
#include "SDK/MP_GameState_classes.hpp"
#include "SDK/SoccerBall_classes.hpp"
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")

namespace PsoBedfordChristmas {
using namespace PsoLeagueHair;

inline SDK::UWorld* activeWorld = nullptr;
inline int activeWorldIndex = -1;
inline SDK::ULevel* activeLevel = nullptr;
inline int activeLevelIndex = -1;
inline int scoreStateIndex = -1, red = -1, blue = -1;
inline SDK::AGameStateBase* scoreState = nullptr;
inline SDK::UInstancedStaticMeshComponent* confetti = nullptr;
inline int confettiIndex = -1;
inline SDK::AActor* confettiOwner = nullptr;
inline int confettiOwnerIndex = -1;
inline int scoredGoal[2]{-1,-1}, trackedHalf = -1;
inline bool confettiRebuilt = false;
inline bool confettiShown = false, readyGoals = false;
inline std::array<SDK::FVector,2> goals{}, goalExtents{};
inline SDK::FVector burstOrigin{}, lastBallPosition{};
inline SDK::ASoccerBall_C* lastBall = nullptr;
inline ULONGLONG lastBallAt = 0;
struct BallEntry {
    SDK::FVector position{};
    ULONGLONG at = 0;
};
inline std::array<BallEntry,2> crossedGoals{}, nearGoals{};
inline SDK::AMatchController_Regulation_C* goalController=nullptr;
inline int goalControllerIndex=-1;
inline ULONGLONG started = 0, burst = 0;

inline SDK::UStaticMeshComponent* CreateMesh(SDK::AActor* owner, SDK::UStaticMesh* mesh,
                                               SDK::UClass* componentClass, SDK::UMaterialInterface* material, bool deferRegistration = false) {
    if (!mesh || !owner) return nullptr;
    SDK::Params::Actor_AddComponentByClass add{};
    add.Class_0 = componentClass;
    add.bManualAttachment = true;
    add.bDeferredFinish = deferRegistration;
    add.RelativeTransform = Identity();
    if (!Invoke(owner,"Actor","AddComponentByClass",&add) || !add.ReturnValue) return nullptr;
    auto* component = static_cast<SDK::UStaticMeshComponent*>(add.ReturnValue);
    SDK::Params::SceneComponent_SetMobility mobility{SDK::EComponentMobility::Movable};
    SDK::Params::PrimitiveComponent_SetCollisionEnabled collision{SDK::ECollisionEnabled::NoCollision};
    SDK::Params::PrimitiveComponent_SetCastShadow shadow{};
    SDK::Params::StaticMeshComponent_SetStaticMesh set{};
    set.NewMesh = mesh;
    if (!Invoke(component,"SceneComponent","SetMobility",&mobility) ||
        !Invoke(component,"PrimitiveComponent","SetCollisionEnabled",&collision) ||
        !Invoke(component,"PrimitiveComponent","SetCastShadow",&shadow) ||
        !Invoke(component,"StaticMeshComponent","SetStaticMesh",&set) || !set.ReturnValue) {
        Destroy(component);
        return nullptr;
    }
    if (material) {
        SDK::Params::PrimitiveComponent_SetMaterial slot{};
        slot.Material = material;
        Invoke(component,"PrimitiveComponent","SetMaterial",&slot);
    }
    return component;
}

inline SDK::UInstancedStaticMeshComponent* Mesh(SDK::AActor* owner,const wchar_t* path,
                                                SDK::UMaterialInterface* material) {
    return static_cast<SDK::UInstancedStaticMeshComponent*>(
        CreateMesh(owner,LoadMesh(path),SDK::UInstancedStaticMeshComponent::StaticClass(),material,true));
}

inline bool RegisterMesh(SDK::AActor* owner, SDK::UInstancedStaticMeshComponent* mesh) {
    SDK::Params::Actor_FinishAddComponent finish{};
    finish.Component = mesh;
    finish.bManualAttachment = true;
    finish.RelativeTransform = Identity();
    return Invoke(owner,"Actor","FinishAddComponent",&finish);
}

inline SDK::FTransform At(SDK::FVector p, float x, float y, float z) {
    auto transform = Identity();
    transform.Translation = p;
    transform.Scale3D = {x,y,z};
    return transform;
}

inline bool Add(SDK::UInstancedStaticMeshComponent* mesh, SDK::FTransform transform) {
    if (!mesh) return false;
    SDK::Params::InstancedStaticMeshComponent_AddInstanceWorldSpace instance{};
    instance.WorldTransform = transform;
    instance.ReturnValue = -1;
    return Invoke(mesh,"InstancedStaticMeshComponent","AddInstanceWorldSpace",&instance) &&
           instance.ReturnValue >= 0;
}

template<std::size_t Count>
inline bool Batch(SDK::UInstancedStaticMeshComponent* mesh,std::array<SDK::FTransform,Count>& transforms) {
    SDK::Params::InstancedStaticMeshComponent_BatchUpdateInstancesTransforms update{};
    update.NewInstancesTransforms=SDK::TArray<SDK::FTransform>(transforms.data(),Count,Count);
    update.bWorldSpace=update.bTeleport=update.bMarkRenderStateDirty=true;
    return Invoke(mesh,"InstancedStaticMeshComponent","BatchUpdateInstancesTransforms",&update) && update.ReturnValue;
}

inline SDK::Params::KismetSystemLibrary_GetComponentBounds Bounds(SDK::USceneComponent* component) {
    SDK::Params::KismetSystemLibrary_GetComponentBounds data{};
    data.Component = component;
    if (component) Invoke(SDK::UKismetSystemLibrary::GetDefaultObj(),"KismetSystemLibrary","GetComponentBounds",&data);
    return data;
}

inline void NightSky(SDK::UStaticMeshComponent* sky) {
    SDK::Params::PrimitiveComponent_CreateDynamicMaterialInstance create{};
    if (!Invoke(sky,"PrimitiveComponent","CreateDynamicMaterialInstance",&create) || !create.ReturnValue) return;
    const auto scalar = [&](const wchar_t* key,float value) {
        SDK::Params::MaterialInstanceDynamic_SetScalarParameterValue p{};
        if (!Name(key,p.ParameterName)) return;
        p.Value = value;
        Invoke(create.ReturnValue,"MaterialInstanceDynamic","SetScalarParameterValue",&p);
    };
    const auto color = [&](const wchar_t* key,SDK::FLinearColor value) {
        SDK::Params::MaterialInstanceDynamic_SetVectorParameterValue p{};
        if (!Name(key,p.ParameterName)) return;
        p.Value = value;
        Invoke(create.ReturnValue,"MaterialInstanceDynamic","SetVectorParameterValue",&p);
    };
    scalar(L"Sun brightness",0.f);
    scalar(L"Cloud opacity",.02f);
    scalar(L"Stars brightness",2.8f);
    scalar(L"Sun height",-.65f);
    color(L"Zenith color",{.003f,.006f,.025f,1.f});
    color(L"Horizon color",{.012f,.02f,.055f,1.f});
}

inline constexpr int flakes = 320, pieces = 72;
inline SDK::FVector snowCenter{}, snowExtent{};
inline float snowHeight = 2600.f;
inline SDK::UInstancedStaticMeshComponent* snow = nullptr;
inline int snowIndex = -1;
inline bool snowShown = false;

inline bool AddGlow(SDK::AActor* owner, SDK::FVector center) {
    SDK::Params::Actor_AddComponentByClass add{};
    add.Class_0 = SDK::UPointLightComponent::StaticClass();
    add.bManualAttachment = true;
    add.RelativeTransform = Identity();
    if (!Invoke(owner,"Actor","AddComponentByClass",&add) || !add.ReturnValue) return false;
    auto* light = static_cast<SDK::UPointLightComponent*>(add.ReturnValue);
    SDK::Params::SceneComponent_SetMobility mobility{SDK::EComponentMobility::Movable};
    SDK::Params::LightComponent_SetLightColor color{};
    color.NewLightColor = {1.f,.75f,.55f,1.f};
    SDK::Params::SceneComponent_K2_SetWorldLocation place{};
    place.NewLocation = center;
    place.bTeleport = true;
    bool shadows = false;
    float radius = 680.f, intensity = 1050.f;
    if (!Invoke(light,"SceneComponent","SetMobility",&mobility) ||
        !Invoke(light,"LightComponentBase","SetCastShadows",&shadows) ||
        !Invoke(light,"LocalLightComponent","SetAttenuationRadius",&radius) ||
        !Invoke(light,"LightComponent","SetLightColor",&color) ||
        !Invoke(light,"LightComponent","SetIntensity",&intensity) ||
        !Invoke(light,"SceneComponent","K2_SetWorldLocation",&place)) {
        Destroy(light);
        return false;
    }
    return true;
}

inline bool TraceFixture(SDK::UStaticMeshComponent* fixture,SDK::FVector start,
                         SDK::FVector end,SDK::FVector& hit) {
    SDK::Params::PrimitiveComponent_K2_LineTraceComponent trace{};
    trace.TraceStart = start;
    trace.TraceEnd = end;
    trace.bTraceComplex = true;
    if (!Invoke(fixture,"PrimitiveComponent","K2_LineTraceComponent",&trace) || !trace.ReturnValue) return false;
    hit = trace.HitLocation;
    return true;
}

inline SDK::FTransform JoinAwningCable(SDK::FVector start,SDK::FVector direction,float length) {

    constexpr SDK::FVector first{-266.224f,.085f,-.586f};
    constexpr SDK::FVector last{282.256f,.694f,10.975f};
    constexpr float widthScale=1.75f, heightScale=.26f;
    const float wireY=(last.Y-first.Y)*widthScale;
    const float wireZ=(last.Z-first.Z)*heightScale;
    const float scale=std::sqrt(length*length-wireY*wireY-wireZ*wireZ)/(last.X-first.X);
    const SDK::FVector from{(last.X-first.X)*scale/length,wireY/length,wireZ/length};
    const SDK::FVector to{direction.X/length,direction.Y/length,direction.Z/length};
    const auto cross=[](SDK::FVector a,SDK::FVector b) {
        return SDK::FVector{a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X};
    };
    const float w=1.f+from.X*to.X+from.Y*to.Y+from.Z*to.Z;
    const auto axis=cross(from,to);
    const float norm=std::sqrt(w*w+axis.X*axis.X+axis.Y*axis.Y+axis.Z*axis.Z);
    const SDK::FVector q{axis.X/norm,axis.Y/norm,axis.Z/norm};
    const float qw=w/norm;
    const SDK::FVector v{first.X*scale,first.Y*widthScale,first.Z*heightScale};
    const auto offset=cross(q,v);
    const auto correction=cross(q,offset);
    auto result=At({start.X-v.X-2.f*(qw*offset.X+correction.X),
                    start.Y-v.Y-2.f*(qw*offset.Y+correction.Y),
                    start.Z-v.Z-2.f*(qw*offset.Z+correction.Z)},scale,widthScale,heightScale);
    result.Rotation={q.X,q.Y,q.Z,qw};
    return result;
}

inline bool StringSpan(SDK::AActor* owner, SDK::UStaticMesh* asset, SDK::FVector a,
                       SDK::FVector b, bool fence, int& glows, int index) {
    const float dx=b.X-a.X, dy=b.Y-a.Y, dz=b.Z-a.Z;
    const float horizontal=std::sqrt(dx*dx+dy*dy);
    const float length=std::sqrt(horizontal*horizontal+dz*dz);
    if (!asset || horizontal<65.f || length>720.f || std::fabs(dz)>horizontal*.35f) return false;
    auto* lights=CreateMesh(owner,asset,SDK::UStaticMeshComponent::StaticClass(),nullptr);
    if (!lights) return false;
    SDK::Params::SceneComponent_K2_SetWorldTransform place{};
    if (fence) {
        const float scale=(length-16.f)/549.51f;
        const float origin=.5f-7.58f*scale/length;
        place.NewTransform=At({a.X+dx*origin,a.Y+dy*origin,a.Z+dz*origin},scale,1.75f,.18f);
        const float yaw=std::atan2(dy,dx)*.5f, pitch=-std::atan2(dz,horizontal)*.5f;
        place.NewTransform.Rotation={-std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::sin(pitch),
                                      std::sin(yaw)*std::cos(pitch),std::cos(yaw)*std::cos(pitch)};
    } else {
        place.NewTransform=JoinAwningCable(a,{dx,dy,dz},length);
    }
    place.bTeleport=true;
    if (!Invoke(lights,"SceneComponent","K2_SetWorldTransform",&place) || !Visible(lights,true)) {
        Destroy(lights);
        return false;
    }
    if (glows<24 && index%3==1 && AddGlow(owner,{a.X+dx*.5f,a.Y+dy*.5f,a.Z+dz*.5f-24.f})) ++glows;
    return true;
}

inline int FenceLights(SDK::AActor* owner,SDK::UStaticMeshComponent* fence,
                       SDK::UStaticMesh* asset,int& glows) {
    const auto bounds=Bounds(fence);
    const auto c=bounds.Origin, e=bounds.BoxExtent;
    if (e.X<400.f || e.Y<400.f || e.Z<20.f) return 0;
    const int count=std::clamp(static_cast<int>(std::ceil(4.f*(e.X+e.Y)/350.f)),24,160);
    SDK::FVector previous{};
    bool valid=false;
    int placed=0;

    const float perimeter=4.f*(e.X+e.Y);
    for (int i=0;i<=count;++i) {
        float distance=perimeter*i/count;
        SDK::FVector edge{e.X,e.Y,0.f};
        if (distance<=2.f*e.X) edge.X=-e.X+distance;
        else if ((distance-=2.f*e.X)<=2.f*e.Y) edge.Y=e.Y-distance;
        else if ((distance-=2.f*e.Y)<=2.f*e.X) { edge.X=e.X-distance; edge.Y=-e.Y; }
        else { distance-=2.f*e.X; edge.X=-e.X; edge.Y=-e.Y+distance; }
        SDK::FVector hit{};
        bool found=false;
        for (float drop : {2.f,8.f,14.f,20.f,28.f}) {
            const float z=c.Z+e.Z-drop;
            if (TraceFixture(fence,{c.X+edge.X*1.10f,c.Y+edge.Y*1.10f,z},
                                  {c.X+edge.X*.67f,c.Y+edge.Y*.67f,z},hit)) {
                hit.Z+=3.f;
                found=true;
                break;
            }
        }
        if (found && valid && StringSpan(owner,asset,previous,hit,true,glows,i)) ++placed;
        previous=hit;
        valid=found;
    }
    return placed;
}

inline int AwningLights(SDK::AActor* owner,SDK::UStaticMeshComponent* awning,
                        SDK::UStaticMesh* asset,int& glows) {
    const auto b=Bounds(awning);
    const bool alongX=b.BoxExtent.X>=b.BoxExtent.Y;
    const float length=alongX?b.BoxExtent.X:b.BoxExtent.Y;
    const float across=alongX?b.BoxExtent.Y:b.BoxExtent.X;
    if (length<100.f || length>15000.f || across<10.f) return 0;
    const float inward=(alongX?b.Origin.Y:b.Origin.X)>=0.f?-1.f:1.f;
    const int count=std::clamp(static_cast<int>(std::ceil(2.f*length/385.f)),1,80);
    SDK::FVector previous{};
    bool valid=false;
    int placed=0;
    constexpr float anchorLift=10.f;
    for (int i=0;i<=count;++i) {
        const float along=(length-12.f)*(2.f*i/count-1.f);
        SDK::FVector point{};
        bool found=false;
        for (float inset : {12.f,26.f,45.f,68.f}) {
            const float edge=inward*(across-std::min(inset,across));
            const float x=b.Origin.X+(alongX?along:edge),y=b.Origin.Y+(alongX?edge:along);
            if (TraceFixture(awning,{x,y,b.Origin.Z-b.BoxExtent.Z-75.f},
                                    {x,y,b.Origin.Z+b.BoxExtent.Z+30.f},point)) {
                point.Z+=anchorLift-8.f;
                found=true;
                break;
            }
        }
        if (!found) {
            const float edge=inward*(across-std::min(18.f,across));
            point={b.Origin.X+(alongX?along:edge),b.Origin.Y+(alongX?edge:along),b.Origin.Z+b.BoxExtent.Z-25.f+anchorLift};
        }
        if (valid && StringSpan(owner,asset,previous,point,false,glows,i)) ++placed;
        previous=point;
        valid=true;
    }
    return placed;
}

inline SDK::AActor* ReplaceMenuStadium(SDK::UWorld* world) {
    SDK::AActor* prospect = nullptr;
    for (auto* actor : world->PersistentLevel->Actors) {
        if (actor && actor->Class && actor->Class->GetName()=="ProspectParkActor_C") {
            prospect = actor;
            break;
        }
    }
    if (!prospect) return nullptr;

    auto* asset = LoadAsset(L"/Game/Assets/Stadiums/BedfordPark/BedfordParkActor.BedfordParkActor_C");
    if (!asset || !asset->IsA(SDK::UClass::StaticClass())) return nullptr;
    auto* type = static_cast<SDK::UClass*>(asset);
    SDK::Params::Actor_GetTransform transform{};
    if (!Invoke(prospect,"Actor","GetTransform",&transform)) return nullptr;

    auto* gameplay = SDK::UGameplayStatics::GetDefaultObj();
    SDK::Params::GameplayStatics_BeginDeferredActorSpawnFromClass spawn{};
    spawn.WorldContextObject = world;
    spawn.ActorClass = type;
    spawn.SpawnTransform = transform.ReturnValue;
    spawn.CollisionHandlingOverride = SDK::ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (!Invoke(gameplay,"GameplayStatics","BeginDeferredActorSpawnFromClass",&spawn) || !spawn.ReturnValue)
        return nullptr;

    SDK::Params::GameplayStatics_FinishSpawningActor finish{};
    finish.Actor = spawn.ReturnValue;
    finish.SpawnTransform = spawn.SpawnTransform;
    if (!Invoke(gameplay,"GameplayStatics","FinishSpawningActor",&finish) || !finish.ReturnValue)
        return nullptr;

    SDK::Params::Actor_SetActorHiddenInGame hide{};
    hide.bNewHidden = true;
    Invoke(prospect,"Actor","SetActorHiddenInGame",&hide);
    return finish.ReturnValue;
}

inline void CreateConfetti() {
    if (!Live(confettiOwner,confettiOwnerIndex) || !readyGoals) return;
    if (Live(confetti,confettiIndex)) Destroy(confetti);
    confetti = Mesh(confettiOwner,L"/Game/BedfordConfetti/SM_BedfordConfetti.SM_BedfordConfetti",nullptr);
    confettiIndex = confetti ? confetti->Index : -1;
    confettiShown = false;
    if (!confetti) return;
    Visible(confetti,false);
    bool ready = true;
    for (int i=0; i<pieces && ready; ++i)
        ready = Add(confetti,At(goals[i%2],1.f,1.f,1.f));
    if (!ready || !RegisterMesh(confettiOwner,confetti)) {
        Destroy(confetti);
        confetti = nullptr;
        confettiIndex = -1;
    }
}

inline void Setup(SDK::UWorld* world,bool menu) {
    auto* treeAsset = LoadMesh(L"/Game/BedfordChristmas/SM_BedfordChristmasTree.SM_BedfordChristmasTree");
    auto* lightsAsset = LoadMesh(L"/Game/BedfordRailLights/SM_BedfordRailLights.SM_BedfordRailLights");
    snow = nullptr;
    snowIndex = -1;
    snowShown = false;
    snowCenter = snowExtent = {};
    snowHeight = 2600.f;
    float roofTop = 0.f;
    std::vector<SDK::FVector> treeLocations;
    std::vector<SDK::Params::KismetSystemLibrary_GetComponentBounds> outerBounds;
    confetti=nullptr;
    confettiIndex=-1;
    confettiOwner=nullptr;
    confettiOwnerIndex=-1;
    confettiShown=readyGoals=false;
    goalController=nullptr;
    goalControllerIndex=-1;
    int trees = 0, rows = 0, fenceRows = 0, lightStrings = 0, glows = 0;
    const auto tree = [&](SDK::AActor* owner,SDK::FVector base,float originalHeight) {
        const float scale = std::clamp(originalHeight / 307.69f,1.f,1.75f);
        base.Z += 5.03f * scale;
        auto* replacement = CreateMesh(owner,treeAsset,SDK::UStaticMeshComponent::StaticClass(),nullptr);
        if (!replacement) return false;
        SDK::Params::SceneComponent_K2_SetWorldTransform place{};
        place.NewTransform = At(base,scale,scale,scale);
        place.bTeleport = true;
        if (!Invoke(replacement,"SceneComponent","K2_SetWorldTransform",&place) ||
            !Visible(replacement,true)) {
            Destroy(replacement);
            return false;
        }
        treeLocations.push_back(base);
        ++trees;
        return true;
    };

    SDK::AActor* snowOwner=nullptr;
    for (auto* actor : world->PersistentLevel->Actors) {
        if (!actor) continue;
        if (actor->IsA(SDK::AMatchController_Regulation_C::StaticClass())) {
            auto* match = static_cast<SDK::AMatchController_Regulation_C*>(actor);
            goalController=match;
            goalControllerIndex=match->Index;
            if (match->EastGoal && match->WestGoal) {
                const auto east=Bounds(match->EastGoal), west=Bounds(match->WestGoal);
                goals={east.Origin,west.Origin};
                goalExtents={east.BoxExtent,west.BoxExtent};
                readyGoals = std::fabs(goals[0].X-goals[1].X)+std::fabs(goals[0].Y-goals[1].Y)>1000.f;
            }
        }
        if (actor->IsA(SDK::ADirectionalLight::StaticClass())) {
            auto* light = static_cast<SDK::ALight*>(actor)->LightComponent;
            if (light) {
                SDK::Params::LightComponent_SetLightColor color{};
                color.NewLightColor = {.37f,.50f,1.f,1.f};
                Invoke(light,"LightComponent","SetLightColor",&color);
                float intensity = 2.2f;
                Invoke(light,"LightComponent","SetIntensity",&intensity);
            }
        }
        SDK::Params::Actor_K2_GetComponentsByClass components{};
        components.ComponentClass = SDK::UStaticMeshComponent::StaticClass();
        if (!Invoke(actor,"Actor","K2_GetComponentsByClass",&components)) continue;
        for (auto* candidate : components.ReturnValue) {
            auto* part = static_cast<SDK::UStaticMeshComponent*>(candidate);
            if (!part || !part->StaticMesh || part->StaticMesh==treeAsset) continue;
            const auto name = part->StaticMesh->GetName();
            if (name.find("BedfordPark_")==0 && name.find("Awning")!=std::string::npos) {
                const auto roof=Bounds(part);
                roofTop=std::max(roofTop,roof.Origin.Z+roof.BoxExtent.Z);
            }
            if (name=="BedfordPark_Ground" || name=="BedfordPark_FieldWall")
                outerBounds.push_back(Bounds(part));
            if (name=="BedfordPark_FieldFence") {
                const auto fence=Bounds(part);
                if (fence.BoxExtent.X>500.f && fence.BoxExtent.Y>500.f &&
                    fence.BoxExtent.X*fence.BoxExtent.Y>snowExtent.X*snowExtent.Y) {
                    snowCenter={fence.Origin.X,fence.Origin.Y,fence.Origin.Z-fence.BoxExtent.Z};
                    snowExtent=fence.BoxExtent;
                }
            }
            if (!snowOwner && name.find("BedfordPark_")==0 &&
                (name.find("Awning")!=std::string::npos || name=="BedfordPark_FieldFence") &&
                !actor->bHidden && !part->bHiddenInGame && IsVisible(part))
                snowOwner=actor;
            if (name=="SM_SkySphere") NightSky(part);
            if (name.find("Tree")!=std::string::npos && name.find("Billboard")==std::string::npos &&
                treeAsset && trees<32) {
                if (part->IsA(SDK::UInstancedStaticMeshComponent::StaticClass())) {
                    SDK::Params::InstancedStaticMeshComponent_GetInstanceCount count{};
                    if (!Invoke(part,"InstancedStaticMeshComponent","GetInstanceCount",&count) ||
                        count.ReturnValue<=0 || count.ReturnValue>32-trees) continue;
                    const auto bounds = Bounds(part);
                    int added = 0;
                    for (int i=0;i<count.ReturnValue;++i) {
                        SDK::Params::InstancedStaticMeshComponent_GetInstanceTransform instance{};
                        instance.InstanceIndex=i;
                        instance.bWorldSpace=true;
                        if (Invoke(part,"InstancedStaticMeshComponent","GetInstanceTransform",&instance) && instance.ReturnValue) {
                            if (tree(actor,instance.OutInstanceTransform.Translation,
                                     count.ReturnValue==1 ? bounds.BoxExtent.Z*2.f : 550.f)) ++added;
                        }
                    }
                    if (added==count.ReturnValue) Visible(part,false);
                } else {
                    const auto b = Bounds(part);
                    if (tree(actor,{b.Origin.X,b.Origin.Y,b.Origin.Z-b.BoxExtent.Z},b.BoxExtent.Z*2.f))
                        Visible(part,false);
                }
            }
            if (!lightsAsset || name.find("BedfordPark_")!=0) continue;
            if (name == "BedfordPark_FieldFence" && fenceRows<8) {
                lightStrings += FenceLights(actor,part,lightsAsset,glows);
                ++fenceRows;
            } else if (name.find("Awning")!=std::string::npos && rows<8) {
                lightStrings += AwningLights(actor,part,lightsAsset,glows);
                ++rows;
            }
        }
    }
    if (!readyGoals && snowExtent.X>500.f && snowExtent.Y>500.f) {
        const bool alongX=snowExtent.X>=snowExtent.Y;
        goals={snowCenter,snowCenter};
        for (auto& extent:goalExtents) extent=alongX?SDK::FVector{35.f,235.f,110.f}:SDK::FVector{235.f,35.f,110.f};
        goals[0].Z+=110.f;
        goals[1].Z+=110.f;
        for (int i=0;i<2;++i) {
            const float sign=i==0?-1.f:1.f;
            goals[i].X+=alongX?sign*.86f*snowExtent.X:0.f;
            goals[i].Y+=alongX?0.f:sign*.86f*snowExtent.Y;
        }
        readyGoals=true;
    }
    if (!menu && snowOwner && readyGoals) {
        confettiOwner = snowOwner;
        confettiOwnerIndex = snowOwner->Index;
        CreateConfetti();
    }
    if (snowOwner && snowExtent.X>0.f) {
        snowHeight=std::max(snowHeight,roofTop-snowCenter.Z+1600.f);
        constexpr float outerMargin=1000.f;
        auto left=snowCenter.X-snowExtent.X-outerMargin;
        auto right=snowCenter.X+snowExtent.X+outerMargin;
        auto nearEdge=snowCenter.Y-snowExtent.Y-outerMargin;
        auto farEdge=snowCenter.Y+snowExtent.Y+outerMargin;
        for (const auto& tree:treeLocations) {
            left=std::min(left,tree.X-outerMargin);
            right=std::max(right,tree.X+outerMargin);
            nearEdge=std::min(nearEdge,tree.Y-outerMargin);
            farEdge=std::max(farEdge,tree.Y+outerMargin);
        }
        for (const auto& bounds:outerBounds) {
            const auto e=bounds.BoxExtent, c=bounds.Origin;

            if (e.X<snowExtent.X || e.Y<snowExtent.Y ||
                e.X>snowExtent.X*2.f || e.Y>snowExtent.Y*2.f ||
                std::fabs(c.X-snowCenter.X)>snowExtent.X*.35f ||
                std::fabs(c.Y-snowCenter.Y)>snowExtent.Y*.35f) continue;
            left=std::min(left,c.X-e.X);
            right=std::max(right,c.X+e.X);
            nearEdge=std::min(nearEdge,c.Y-e.Y);
            farEdge=std::max(farEdge,c.Y+e.Y);
        }
        snowCenter.X=(left+right)*.5f;
        snowCenter.Y=(nearEdge+farEdge)*.5f;
        snowExtent.X=(right-left)*.5f;
        snowExtent.Y=(farEdge-nearEdge)*.5f;
        snow=Mesh(snowOwner,L"/Game/BedfordSnow/SM_BedfordSnowflake.SM_BedfordSnowflake",nullptr);
        if (snow) {
            snowIndex=snow->Index;
            SDK::Params::SceneComponent_SetHiddenInGame hidden{};
            Invoke(snow,"SceneComponent","SetHiddenInGame",&hidden);
            Visible(snow,false);
            for (int i=0;i<flakes;++i) {
                if (Add(snow,At(snowCenter,1.f,1.f,1.f))) continue;
                Destroy(snow);
                snow=nullptr;
                snowIndex=-1;
                break;
            }
            if (snow && !RegisterMesh(snowOwner,snow)) {
                Destroy(snow);
                snow=nullptr;
                snowIndex=-1;
            }
        }
    }
    PsoRelay::Diagnostic("BedfordChristmas","TreeAsset="+std::string(treeAsset?"LOADED":"MISSING")+" Trees="+std::to_string(trees)+" AwningRows="+std::to_string(rows)+" FenceMeshes="+std::to_string(fenceRows)+" LightStrings="+std::to_string(lightStrings)+" Glows="+std::to_string(glows));
}

inline void TrackBall(SDK::UWorld* world, ULONGLONG now) {
    auto* state=world->GameState;
    if (!readyGoals || !state || !state->IsA(SDK::AMP_GameState_C::StaticClass())) return;
    auto* ball=static_cast<SDK::AMP_GameState_C*>(state)->MatchBall;
    if (!ball) return;
    const auto current=ball->K2_GetActorLocation();
    const bool alongX=std::fabs(goals[0].X-goals[1].X)>=std::fabs(goals[0].Y-goals[1].Y);
    const auto along=[=](SDK::FVector p){return alongX?p.X:p.Y;};
    const auto across=[=](SDK::FVector p){return alongX?p.Y:p.X;};
    const float middle=(along(goals[0])+along(goals[1]))*.5f;
    const bool hasPrevious=ball==lastBall && lastBallAt && now-lastBallAt<250 &&
        std::fabs(along(current)-along(lastBallPosition))<1400.f;
    for (int i=0;i<2;++i) {
        const auto center=goals[i], extent=goalExtents[i];
        const float sign=along(center)>middle?1.f:-1.f;
        const float line=along(center)-sign*std::clamp(along(extent),0.f,250.f);
        const float distance=(along(current)-line)*sign;
        const float previous=(along(lastBallPosition)-line)*sign;
        const bool crossing=hasPrevious && previous<0.f && distance>=0.f;
        SDK::FVector contact=current;
        if (crossing) {
            const float mix=-previous/(distance-previous);
            contact={lastBallPosition.X+(current.X-lastBallPosition.X)*mix,
                     lastBallPosition.Y+(current.Y-lastBallPosition.Y)*mix,
                     lastBallPosition.Z+(current.Z-lastBallPosition.Z)*mix};
        } else if (distance < -650.f || distance > 650.f) {
            continue;
        }
        const float halfWidth=std::clamp(across(extent),135.f,440.f);
        const float halfHeight=std::clamp(extent.Z,70.f,160.f);
        const float floor=center.Z-halfHeight;
        const float margin=crossing?45.f:150.f;
        if (std::fabs(across(contact)-across(center))>halfWidth+margin ||
            contact.Z<floor-margin || contact.Z>center.Z+halfHeight+margin) continue;
        if (alongX) contact.Y=std::clamp(contact.Y,center.Y-halfWidth,center.Y+halfWidth);
        else contact.X=std::clamp(contact.X,center.X-halfWidth,center.X+halfWidth);
        contact.Z=std::clamp(contact.Z,floor,center.Z+halfHeight);
        if (alongX) contact.X=line;
        else contact.Y=line;
        if (crossing) crossedGoals[i]={contact,now};
        else nearGoals[i]={contact,now};
    }
    lastBall=ball;
    lastBallPosition=current;
    lastBallAt=now;
}

inline void UpdateScore(SDK::UWorld* world, ULONGLONG now) {
    auto* state=world->GameState;
    if (!state || !state->IsA(SDK::AMP_GameState_C::StaticClass())) return;
    const auto* game=static_cast<SDK::AMP_GameState_C*>(state);
    const int currentRed=game->T1Score, currentBlue=game->T2Score;
    const bool sameMatch=state==scoreState && state->Index==scoreStateIndex;
    if (!sameMatch) {
        scoreState=state;
        scoreStateIndex=state->Index;
    }
    if (!sameMatch || trackedHalf != game->CurrentHalf || currentRed < red || currentBlue < blue) {
        trackedHalf = game->CurrentHalf;
        scoredGoal[0] = scoredGoal[1] = -1;
    }
    if (sameMatch && red>=0 && blue>=0 &&
        ((currentRed>red && currentBlue==blue) || (currentBlue>blue && currentRed==red))) {
        int confirmedGoal=-1;
        if (readyGoals && Live(goalController,goalControllerIndex) &&
            goalController->EastGoalHasBall!=goalController->WestGoalHasBall) {
            confirmedGoal=goalController->EastGoalHasBall?0:1;
        }
        const int scoringTeam = currentRed > red ? 0 : 1;
        BallEntry entry{};
        int goal = -1;
        const auto pick = [&](const auto& samples, int expected) {
            for (int i=0; i<2; ++i) {
                if (expected >= 0 && i != expected) continue;
                const auto& candidate = samples[i];
                if (candidate.at > entry.at && now-candidate.at <= 3000) {
                    entry = candidate;
                    goal = i;
                }
            }
        };

        pick(crossedGoals,-1);
        const int learned = scoredGoal[scoringTeam] >= 0
            ? scoredGoal[scoringTeam] : (scoredGoal[1-scoringTeam] >= 0 ? 1-scoredGoal[1-scoringTeam] : -1);
        if (goal < 0) pick(nearGoals,confirmedGoal >= 0 ? confirmedGoal : learned);
        if (goal < 0) goal = confirmedGoal >= 0 ? confirmedGoal : learned;
        if (goal >= 0 && readyGoals) {
            if (entry.at || confirmedGoal >= 0) scoredGoal[scoringTeam] = goal;
            burstOrigin = entry.at ? entry.position : goals[goal];
            if (!Live(confetti,confettiIndex)) CreateConfetti();
            burst = now;
            confettiRebuilt = false;
        }
        crossedGoals=nearGoals={};
        const auto sound=PsoRelay::ExeDirectory()/L".."/L".."/L"Content"/L"Paks"/L"confetti.wav";
        PlaySoundW(sound.c_str(), nullptr, SND_ASYNC | SND_FILENAME | SND_NODEFAULT);
    }
    red = currentRed;
    blue = currentBlue;
}

inline void UpdateSnow(ULONGLONG now) {
    if (!Live(snow,snowIndex)) return;
    const float time=static_cast<float>(now-started)*.001f;
    const auto wrap=[](float point,float center,float span) {
        return point-span*std::floor((point-center)/span+.5f);
    };
    const float xSpan=snowExtent.X*2.f, ySpan=snowExtent.Y*2.f;
    const float height=snowHeight;
    std::array<SDK::FTransform,flakes> transforms{};
    for (int i=0;i<flakes;++i) {
        const float x=(i*619%997)/997.f*xSpan+7.f*time+28.f*std::sin(i+time*.72f);
        const float y=(i*397%991)/991.f*ySpan+4.f*time+24.f*std::cos(i+time*.51f);
        const float z=(i*833%983)/983.f*height-(85.f+i%55)*time;
        const float vertical=wrap(z,height*.5f,height);
        const float fraction=vertical/height;
        const float floorBias=fraction*(.55f+.45f*fraction);
        const SDK::FVector location{wrap(snowCenter.X+x,snowCenter.X,xSpan),
            wrap(snowCenter.Y+y,snowCenter.Y,ySpan),snowCenter.Z+floorBias*height};
        const float fade=std::clamp(std::min(vertical,height-vertical)/110.f,.01f,1.f);
        const float size=(.90f+.05f*(i%13))*fade;
        auto& pose=transforms[i];
        pose=At(location,size,size,size);
        const float angle=.45f*i+time*(.22f+(i%5)*.04f);
        pose.Rotation={0.f,0.f,std::sin(angle),std::cos(angle)};
    }
    if (!Batch(snow,transforms)) {
        Destroy(snow);
        snow=nullptr;
        snowIndex=-1;
        return;
    }
    if (!snowShown) snowShown=Visible(snow,true);
}

inline void Tick() {
    auto* world=SDK::UWorld::GetWorld();
    static ULONGLONG next=0;
    const auto now=GetTickCount64();
    if (now<next) return;
    next=now+16;
    if (!world || !world->PersistentLevel) {
        activeWorld=nullptr;
        return;
    }
    const auto level=SDK::UGameplayStatics::GetCurrentLevelName(world,true).ToString();
    const bool menu=level=="MainMenu";
    const auto* state = world->GameState && world->GameState->IsA(SDK::AMP_GameState_C::StaticClass())
        ? static_cast<SDK::AMP_GameState_C*>(world->GameState) : nullptr;
    constexpr std::string_view christmasMarker = "\xE2\x81\xA3\xE2\x81\xA2\xE2\x81\xA3";
    const bool christmasMatch = level == "MP_6v6_BedfordPark_Day" && state &&
        state->SessionName.ToString().ends_with(christmasMarker);
    if (!menu && !christmasMatch) {
        activeWorld=nullptr;
        return;
    }
    auto* menuWidgets = menu ? PsoLocalMenuReturn::MainMenu(world) : nullptr;
    const bool menuVisible = menuWidgets && PsoLocalMenuReturn::Visible(menuWidgets->StartMenu);
    const auto* persistentLevel = world->PersistentLevel;
    if (activeWorld != world || activeWorldIndex != world->Index ||
        activeLevel != persistentLevel || activeLevelIndex != persistentLevel->Index) {
        SDK::AActor* menuStadium=nullptr;
        static ULONGLONG nextMenuAttempt=0;
        if (menu) {
            if (!menuVisible || !menuWidgets->StartMenu->MM_Character || now < nextMenuAttempt) return;
            nextMenuAttempt = now + 1000;

            if (!LoadMesh(L"/Game/BedfordChristmas/SM_BedfordChristmasTree.SM_BedfordChristmasTree") ||
                !LoadMesh(L"/Game/BedfordSnow/SM_BedfordSnowflake.SM_BedfordSnowflake")) {
                PsoRelay::Diagnostic("BedfordMenu","WAITING_FOR_CHRISTMAS_ASSETS");
                return;
            }
            menuStadium = ReplaceMenuStadium(world);
            if (!menuStadium) {
                PsoRelay::Diagnostic("BedfordMenu","WAITING_FOR_STADIUM");
                return;
            }
        }

        activeWorld = world;
        activeWorldIndex = world->Index;
        activeLevel = world->PersistentLevel;
        activeLevelIndex = persistentLevel->Index;
        started=now;
        burst=0;
        red=blue=-1;
        scoreState=nullptr;
        scoreStateIndex=-1;
        lastBall=nullptr;
        lastBallAt=0;
        crossedGoals=nearGoals={};

        Setup(world,menu);
        if (menuStadium) {
            SDK::Params::Actor_SetActorEnableCollision collision{};
            Invoke(menuStadium,"Actor","SetActorEnableCollision",&collision);
            PsoRelay::Diagnostic("BedfordMenu","CHRISTMAS_STADIUM_READY");
        }
    }
    if (menu) {
        if (menuVisible) {
            UpdateSnow(now);
        } else if (snowShown && Live(snow,snowIndex)) {
            Visible(snow,false);
            snowShown=false;
        }
        return;
    }
    UpdateSnow(now);
    TrackBall(world,now);
    static ULONGLONG nextScore=0;
    if (now>=nextScore) {
        nextScore=now+40;
        UpdateScore(world,now);
    }
    if (!burst) return;
    const float t=static_cast<float>(now-burst)*.001f;
    constexpr float lifetime=2.65f;
    constexpr float fadeDuration=.75f;
    if (!Live(confetti,confettiIndex) || t>=lifetime) {
        if (Live(confetti,confettiIndex)) Visible(confetti,false);
        confettiShown=false;
        burst=0;
        return;
    }

    const float remaining=std::clamp((lifetime-t)/fadeDuration,0.f,1.f);
    const float scale=remaining*std::sqrt(3.f-2.f*remaining);
    std::array<SDK::FTransform,pieces> transforms{};
    for (int i=0;i<pieces;++i) {
        const auto& origin=burstOrigin;
        const float angle=i*2.39996f;
        const float size=(.0027f+.00025f*(i%5))*scale;
        const float speed=130.f+12.f*(i%17);
        const float height=std::max(20.f,t*(380.f+i%17*18.f)-175.f*t*t);
        auto frame=At({origin.X+t*speed*std::cos(angle),origin.Y+t*speed*std::sin(angle),
            origin.Z+height},size,size,size);
        const float spin=angle+t*(4.f+i%5);
        frame.Rotation={std::sin(spin)*.70710678f,0.f,.70710678f,std::cos(spin)*.70710678f};
        transforms[i]=frame;
    }
    if (Batch(confetti,transforms)) {
        if (!confettiShown) confettiShown=Visible(confetti,true);
    } else if (!confettiRebuilt) {
        confettiRebuilt = true;
        CreateConfetti();
    }
}
}
