#pragma once
#include <Windows.h>
#include <mutex>
#include <atomic>
#include <vector>
#include <string>
#include <string_view>
#include "SDK/Engine_classes.hpp"
#include "SDK/UMG_classes.hpp"
#include "SDK/UMG_parameters.hpp"
#include "SDK/PSO_GameInstance_classes.hpp"
#include "SDK/MP_PlayerState_classes.hpp"
#include "SDK/Intro_classes.hpp"
#include "SDK/Intro_parameters.hpp"
#include "SDK/MainMenu_classes.hpp"
#include "SDK/MainMenuStartScreen_classes.hpp"
#include "SDK/MM_HUD_New_classes.hpp"
#include "SDK/MM_Character_classes.hpp"
#include "SDK/VaRest_classes.hpp"
#include "local_menu_return_policy.hpp"
#include "guest_login.hpp"
#include "steam_login.hpp"
#include "anti-cheat.hpp"

namespace PsoLocalMenuReturn {
inline constexpr const char* LoginURL="https://ohiohook.cc/relay-test/PSO-Login1-6";
inline PsoLocalMenuPolicy::Session session;
inline DWORD gameThread=0;
inline bool hookReady=false,bypassGuard=false;
inline SDK::FName constructName{},tickName{},loginName{};
inline bool namesReady=false;
inline SDK::UPSO_GameInstance_C* observedInstance=nullptr;inline int observedIndex=-1;
struct View {SDK::UIntro_C* intro=nullptr;int index=-1;PsoLocalMenuPolicy::World world{};ULONGLONG since=0;bool exited=false;};
inline View view;
struct HomeState {
    PsoLocalMenuPolicy::Identity identity{};
    bool ready=false;
    int menuState=0,hudState=0;
};
inline HomeState home;
using Event=void(*)(const SDK::UObject*,SDK::UFunction*,void*);
using InputFilter=bool(*)(const SDK::UObject*,const SDK::UFunction*);
inline std::atomic<InputFilter> inputFilter{nullptr};
using EventOverride=bool(*)(Event,const SDK::UObject*,SDK::UFunction*,void*);
inline std::atomic<EventOverride> eventOverride{nullptr};
inline EventOverride lobbyRulesetOverride = nullptr;
inline bool christmasLobbySelected = false;
struct Hook {void** table;Event original;};
inline std::mutex hookMutex;inline std::vector<Hook> hooks;
inline bool Live(const SDK::UObject* object,int index){return object&&index>=0&&index<SDK::UObject::GObjects->Num()&&SDK::UObject::GObjects->GetByIndex(index)==object;}
inline void Status(const char* text){PsoRelay::Diagnostic("LocalMenuReturn",text);}
inline SDK::UPSO_GameInstance_C* Instance(SDK::UWorld* world){
    auto* base=world?world->OwningGameInstance:nullptr;
    return base&&base->IsA(SDK::UPSO_GameInstance_C::StaticClass())?static_cast<SDK::UPSO_GameInstance_C*>(base):nullptr;
}
inline bool Menu(SDK::UWorld* world){return world&&SDK::UGameplayStatics::GetCurrentLevelName(world,true).ToString()=="MainMenu";}
inline PsoLocalMenuPolicy::World Key(SDK::UWorld* world){return {reinterpret_cast<std::uintptr_t>(world),world?world->Index:-1};}
inline bool SameSession(SDK::UPSO_GameInstance_C* gi){
    return gi&&gi==observedInstance&&Live(gi,observedIndex)&&session.Authenticated()&&!gi->UserId.ToString().empty();
}
inline void ObserveIdentity(SDK::UPSO_GameInstance_C* gi){
    if(!gi)return;
    const PsoLocalMenuPolicy::Identity identity{reinterpret_cast<std::uintptr_t>(gi),gi->Index,gi->SteamID.ToString(),gi->CurrentVersion.ToString()};
    session.Observe(identity);
    if(!(home.identity==identity)){home={};home.identity=identity;}
    observedInstance=gi;observedIndex=gi->Index;
}
inline bool Read(SDK::UVaRestJsonObject* json,const wchar_t* key,std::string& value){
    const SDK::FString name(key);auto* field=json&&json->HasField(name)?json->GetField(name):nullptr;
    if(!field||field->GetType()!=SDK::EVaJson::String)return false;
    value=field->AsString().ToString();return true;
}
inline SDK::UMainMenu_C* MainMenu(SDK::UWorld* world){
    auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);auto* hud=pc?pc->MyHUD:nullptr;
    return hud&&hud->IsA(SDK::AMM_HUD_New_C::StaticClass())?static_cast<SDK::AMM_HUD_New_C*>(hud)->MainMenu:nullptr;
}
inline bool Active(SDK::UWorld* world){
    auto* gi=Instance(world);if(!gi)return false;
    ObserveIdentity(gi);
    return Menu(world)&&SameSession(gi)&&session.Returning(Key(world));
}
inline SDK::APlayerController* OwningPlayer(SDK::UIntro_C* intro){

    auto* fn=intro&&intro->Class?intro->Class->GetFunction("Widget","GetOwningPlayer"):nullptr;
    if(!fn)return nullptr;
    struct Params {SDK::APlayerController* ReturnValue=nullptr;} params;
    static_assert(sizeof(Params)==sizeof(void*));
    const auto flags=fn->FunctionFlags;
    fn->FunctionFlags|=0x400;
    intro->ProcessEvent(fn,&params);
    fn->FunctionFlags=flags;
    return params.ReturnValue;
}

inline bool WidgetCall(SDK::UWidget* widget,const char* name,void* params){
    auto* fn=widget&&widget->Class?widget->Class->GetFunction("Widget",name):nullptr;
    if(!fn)return false;
    const auto flags=fn->FunctionFlags;
    fn->FunctionFlags|=0x400;
    widget->ProcessEvent(fn,params);
    fn->FunctionFlags=flags;
    return true;
}
inline bool Visible(SDK::UWidget* widget){
    struct Params {SDK::ESlateVisibility value=SDK::ESlateVisibility::Collapsed;} params;
    if(!WidgetCall(widget,"GetVisibility",&params))return false;
    return params.value==SDK::ESlateVisibility::Visible||params.value==SDK::ESlateVisibility::SelfHitTestInvisible||params.value==SDK::ESlateVisibility::HitTestInvisible;
}
inline float Opacity(SDK::UWidget* widget){
    struct Params {float value=1.f;} params;
    WidgetCall(widget,"GetRenderOpacity",&params);
    return params.value;
}
inline void ObserveHome(SDK::UWorld* world){

    if(!session.Authenticated()||Active(world))return;
    auto* menu=MainMenu(world);
    auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);
    auto* hud=pc&&pc->MyHUD&&pc->MyHUD->IsA(SDK::AMM_HUD_New_C::StaticClass())?static_cast<SDK::AMM_HUD_New_C*>(pc->MyHUD):nullptr;
    if(!menu||!hud||!menu->Intro||!menu->StartMenu)return;
    if(!Visible(menu->StartMenu)||Opacity(menu->StartMenu)<0.95f)return;
    if(Visible(menu->Intro)&&Opacity(menu->Intro)>0.01f)return;
    home.menuState=menu->MenuState;home.hudState=hud->MenuState;home.ready=true;
}
inline bool OpenHome(SDK::UWorld* world,SDK::UMainMenu_C* menu,SDK::UPSO_GameInstance_C* gi){
    auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);
    auto* hud=pc&&pc->MyHUD&&pc->MyHUD->IsA(SDK::AMM_HUD_New_C::StaticClass())?static_cast<SDK::AMM_HUD_New_C*>(pc->MyHUD):nullptr;
    auto* screen=menu?menu->StartMenu:nullptr;
    if(!hud||!menu||!screen||menu->Intro!=view.intro)return false;
    auto* fade=screen->Class->GetFunction("MainMenuStartScreen_C","PlayStartMenuFadeIn");
    auto* uiOnly=hud->Class->GetFunction("MM_HUD_New_C","Set_UIOnly");
    auto* character=screen->MM_Character;
    auto* camera=character&&character->Class?character->Class->GetFunction("MM_Character_C","EnterMainMenuView"):nullptr;
    if(!fade||!uiOnly||!camera||(fade->FunctionFlags&0x40u)||(uiOnly->FunctionFlags&0x40u)||(camera->FunctionFlags&0x40u))return false;
    if(!view.intro->Class->GetFunction("Widget","SetVisibility")||
       !screen->Class->GetFunction("Widget","SetVisibility")||
       !screen->Class->GetFunction("Widget","SetRenderOpacity"))return false;
    screen->MainMenu=menu;screen->PSO_GameInstance=gi;menu->MM_HUD_New=hud;
    if(home.ready){menu->MenuState=home.menuState;hud->MenuState=home.hudState;}
    view.intro->IntroFinished=true;
    struct Visibility {SDK::ESlateVisibility value;} hidden{SDK::ESlateVisibility::Collapsed},shown{SDK::ESlateVisibility::SelfHitTestInvisible};
    WidgetCall(view.intro,"SetVisibility",&hidden);
    WidgetCall(screen,"SetVisibility",&shown);
    character->ProcessEvent(camera,nullptr);
    screen->ProcessEvent(fade,nullptr);
    struct Alpha {float value=1.f;} alpha;
    WidgetCall(screen,"SetRenderOpacity",&alpha);
    hud->ProcessEvent(uiOnly,nullptr);
    struct Focus {SDK::APlayerController* player;} focus{pc};
    WidgetCall(screen,"SetUserFocus",&focus);
    return true;
}
inline bool Start(SDK::UIntro_C* intro,SDK::UWorld* world){
    auto* gi=Instance(world);if(!gi||!Menu(world)||!hookReady||!intro)return false;
    ObserveIdentity(gi);
    if(!SameSession(gi)||!session.CanReturn(Key(world)))return false;
    if((static_cast<unsigned>(intro->Flags)&(0x10u|0x20u))||!intro->IsA(SDK::UIntro_C::StaticClass()))return false;
    auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);
    if(!pc||OwningPlayer(intro)!=pc)return false;
    auto* menu=MainMenu(world);
    if(menu&&menu->Intro!=intro)return false;
    if(!intro->Class->GetFunction("Intro_C","ExitIntro"))return false;
    if(!session.Begin(Key(world)))return false;
    if(view.intro!=intro||view.index!=intro->Index||!(view.world==Key(world)))view={intro,intro->Index,Key(world),GetTickCount64(),false};
    Status("RETURN_UI_PENDING_NO_LOGIN_POST");return true;
}
inline void ApplyAccountHeader(SDK::UVaRestRequestJSON* request, const std::string& url) {
    const auto path = url.substr(0, url.find('?'));
    const bool roomAdmission = path == "https://ohiohook.cc/relay-test/PSO-CreateGameSession" ||
        path == "https://ohiohook.cc/relay-test/PSO-JoinGameSession";
    if (roomAdmission || path == "https://ohiohook.cc/relay-test/PSO-RequestServerList") {

        if (auto* fields = request->GetRequestObject())
            fields->SetStringField(SDK::FString(L"region"), SDK::FString(L"2"));
    }
    if (path == "https://ohiohook.cc/relay-test/PSO-CreateGameSession") {
        if (auto* fields = request->GetRequestObject()) {
            if (christmasLobbySelected)
                fields->SetStringField(SDK::FString(L"level"), SDK::FString(L"0"));
            fields->SetStringField(SDK::FString(L"christmas"), SDK::FString(christmasLobbySelected ? L"1" : L"0"));
        }
    }
    if (path != LoginURL && !roomAdmission) return;
    wchar_t token[171]{};
    const auto count = GetEnvironmentVariableW(L"PSO_STEAM_ACCOUNT_SESSION", token, ARRAYSIZE(token));
    if (count > 18 && count < ARRAYSIZE(token) && token[17] == L'.' &&
        std::wstring_view(token, 17).find_first_not_of(L"0123456789") == std::wstring_view::npos &&
        std::wstring_view(token, count).find_first_not_of(L"0123456789abcdef.") == std::wstring_view::npos) {
        if (roomAdmission) {

            if (auto* fields = request->GetRequestObject()) {
                const std::wstring accountId(token, 17);
                fields->SetStringField(SDK::FString(L"steamid"), SDK::FString(accountId.c_str()));
                Status("ROOM_REQUEST_ACCOUNT_ID_SET");
            }
        }
        request->SetHeader(SDK::FString(L"X-PSO-Account-Session"), SDK::FString(token));
        const auto& device = PsoAntiCheat::Device();
        if (!device.empty()) {
            const std::wstring wide(device.begin(), device.end());
            request->SetHeader(SDK::FString(L"X-PSO-Device"), SDK::FString(wide.c_str()));
        }
        const auto& hardware = PsoAntiCheat::Hardware();
        if (!hardware.empty()) {
            const std::wstring wide(hardware.begin(), hardware.end());
            request->SetHeader(SDK::FString(L"X-PSO-Hardware"), SDK::FString(wide.c_str()));
        }
    }
    SecureZeroMemory(token, sizeof(token));
}

inline void AttachAccountSession(const SDK::UObject* object, SDK::UFunction* fn, void* params) {
    if (!fn || !object->IsA(SDK::UVaRestRequestJSON::StaticClass())) return;
    const auto name = fn->GetName();
    if (name != "ExecuteProcessRequest" && name != "ProcessURL") return;
    auto* request = static_cast<SDK::UVaRestRequestJSON*>(const_cast<SDK::UObject*>(object));
    if (name == "ProcessURL" && !params) return;
    ApplyAccountHeader(request, name == "ProcessURL"
        ? static_cast<const SDK::FString*>(params)->ToString() : request->GetUrl().ToString());
}

inline SDK::UFunction::FNativeFuncPtr originalExecuteRequest = nullptr;
inline void ExecuteRequestWithAccount(void* context, void* stack, void* result) {
    auto* request = static_cast<SDK::UVaRestRequestJSON*>(context);
    if (request) {
        const auto url = request->GetUrl().ToString();
        if (url.substr(0,url.find('?')) == LoginURL) return;
        ApplyAccountHeader(request, url);
    }
    originalExecuteRequest(context, stack, result);
}

inline SDK::UFunction::FNativeFuncPtr setRequestURL = nullptr;
inline void ProcessURLWithAccount(void* context, void* stack, void* result) {

    setRequestURL(context, stack, result);
    auto* request = static_cast<SDK::UVaRestRequestJSON*>(context);
    request->ExecuteProcessRequest();
}

inline void InstallAccountRequestThunk() {
    auto* type = SDK::UVaRestRequestJSON::StaticClass();
    if (!type) return;
    if (!originalExecuteRequest) {
        auto* execute = type->GetFunction("VaRestRequestJSON", "ExecuteProcessRequest");
        if (!execute || !execute->ExecFunction) return;
        originalExecuteRequest = execute->ExecFunction;
        execute->ExecFunction = &ExecuteRequestWithAccount;
    }
    if (setRequestURL) return;
    auto* set = type->GetFunction("VaRestRequestJSON", "SetURL");
    auto* process = type->GetFunction("VaRestRequestJSON", "ProcessURL");
    if (!set || !set->ExecFunction || !process || !process->ExecFunction) return;
    setRequestURL = set->ExecFunction;
    process->ExecFunction = &ProcessURLWithAccount;
}
inline void Guard(const SDK::UObject* object,SDK::UFunction* fn,void* params){
    Event original=nullptr;
    {std::lock_guard<std::mutex> lock(hookMutex);for(const auto& h:hooks)if(h.table==object->VTable){original=h.original;break;}}
    if(!original)return;
    AttachAccountSession(object, fn, params);
    if (lobbyRulesetOverride && lobbyRulesetOverride(original, object, fn, params)) return;
    if (const auto overrideEvent = eventOverride.load();
        overrideEvent && overrideEvent(original, object, fn, params)) return;
    if (const auto filter = inputFilter.load(); filter && filter(object, fn)) return;
    if(!bypassGuard&&namesReady&&fn&&GetCurrentThreadId()==gameThread){
        auto* world=SDK::UWorld::GetWorld();
        if(fn->Name==constructName&&object->Class&&object->Class->GetName()=="Intro_C"){
            if(Start(static_cast<SDK::UIntro_C*>(const_cast<SDK::UObject*>(object)),world))return;
        }else if(fn->Name==loginName&&params&&object==Instance(world)){

            struct LoginParams {SDK::UIntro_C* intro;int type;unsigned char padding[4];};static_assert(sizeof(LoginParams)==16);
            auto* p=static_cast<LoginParams*>(params);
            if (p->type>=0 && p->type<=2 && Menu(world)) {
                Start(p->intro,world);
                return;
            }
        }else if(fn->Name==tickName&&object==view.intro&&Live(view.intro,view.index)&&Active(world)){

            return;
        }
    }
    original(object,fn,params);
}
inline bool Install(SDK::UObject* object){
    if(!object||!object->VTable)return false;
    auto** table=static_cast<void**>(object->VTable);std::lock_guard<std::mutex> lock(hookMutex);
    for(const auto& h:hooks)if(h.table==table)return table[SDK::Offsets::ProcessEventIdx]==reinterpret_cast<void*>(&Guard);
    if(hooks.size()>=8)return false;
    auto** slot=&table[SDK::Offsets::ProcessEventIdx];
    if(!*slot||*slot==reinterpret_cast<void*>(&Guard))return false;
    DWORD protection=0;if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&protection))return false;
    hooks.push_back({table,reinterpret_cast<Event>(*slot)});
    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot),reinterpret_cast<void*>(&Guard));
    DWORD unused=0;VirtualProtect(slot,sizeof(void*),protection,&unused);return true;
}
inline void Fallback(){
    session.Fallback();Status("NATIVE_UI_FALLBACK");
    auto* intro=view.intro;const int index=view.index;view={};
    if(!Live(intro,index))return;
    auto* fn=intro->Class->GetFunction("Intro_C","Construct");if(!fn)return;
    struct Bypass {bool previous;Bypass():previous(bypassGuard){bypassGuard=true;}~Bypass(){bypassGuard=previous;}} bypass;
    intro->ProcessEvent(fn,nullptr);
}
inline void FastTick(){
    if(!view.intro||view.exited)return;
    auto* world=SDK::UWorld::GetWorld();if(!Active(world)||!(view.world==Key(world))||!Live(view.intro,view.index)){view={};return;}
    auto* menu=MainMenu(world);auto* gi=Instance(world);
    if(!menu||menu->Intro!=view.intro||!menu->StartMenu||!menu->StartMenu->MM_Character){if(GetTickCount64()-view.since>3000)Fallback();return;}
    auto* fn=view.intro->Class->GetFunction("Intro_C","ExitIntro");
    if(!fn||(fn->FunctionFlags&0x40u)){Fallback();return;}

    view.intro->MainMenu=menu;view.intro->PSO_GameInstance=gi;
    view.exited=true;view.intro->ProcessEvent(fn,nullptr);
    if(!OpenHome(world,menu,gi)){Fallback();return;}
    Status("RETURNED_TO_HOME_MENU_NO_LOGIN_POST");
}
inline void SetLoginString(SDK::UPSO_GameInstance_C* gi,const wchar_t* property,const std::wstring& text) {
    SDK::UKismetSystemLibrary::SetStringPropertyByName(gi,
        SDK::UKismetStringLibrary::Conv_StringToName(SDK::FString(property)),SDK::FString(text.c_str()));
}

inline std::wstring SteamDisplayName() {
    using PsoRankedInvite::Steam;
    const auto userApi = Steam<void*(*)()>("SteamAPI_SteamUser_v021");
    const auto friendsApi = Steam<void*(*)()>("SteamAPI_SteamFriends_v017");
    const auto loggedOn = Steam<bool(*)(void*)>("SteamAPI_ISteamUser_BLoggedOn");
    const auto personaName = Steam<const char*(*)(void*)>("SteamAPI_ISteamFriends_GetPersonaName");
    auto* user = userApi ? userApi() : nullptr;
    if (!user || !loggedOn || !loggedOn(user)) return {};
    auto* friends = friendsApi ? friendsApi() : nullptr;
    const auto* name = friends && personaName ? personaName(friends) : nullptr;
    if (!name || !*name || std::string_view(name) == "[unknown]") return {};
    const int length = MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,nullptr,0);
    if (length <= 1 || length > 256) return {};
    std::wstring wide(length,L'\0');
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,name,-1,wide.data(),length)) return {};
    wide.pop_back();
    return wide;
}

inline std::wstring PlayerDisplayName(const std::string& id) {
    auto name = SteamDisplayName();
    if (name.empty()) {
        const auto suffix = id.substr(11);
        name = L"Guest " + std::wstring(suffix.begin(),suffix.end());
    }
    return name;
}

inline void RefreshPlayerDisplayName(SDK::UWorld* world,SDK::UPSO_GameInstance_C* gi) {
    static ULONGLONG nextCheck = 0;
    const auto now = GetTickCount64();
    if (now < nextCheck) return;
    nextCheck = now + 1000;

    const auto id = gi->SteamID.ToString();
    if (!PsoGuestLogin::IsGuest(id)) return;
    auto* menu = MainMenu(world);
    auto* label = menu && menu->StartMenu ? menu->StartMenu->PlayerName : nullptr;
    auto* setText = label && label->Class ? label->Class->GetFunction("TextBlock","SetText") : nullptr;
    if (!setText) return;
    const auto name = PlayerDisplayName(id);
    if (gi->PlayerName.ToWString() != name) SetLoginString(gi,L"PlayerName",name);
    static const SDK::UTextBlock* previousLabel = nullptr;
    static int previousIndex = -1;
    static std::wstring previousName;
    if (label == previousLabel && label->Index == previousIndex && name == previousName) return;
    previousLabel = label;
    previousIndex = label->Index;
    previousName = name;
    SDK::Params::TextBlock_SetText params{SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(name.c_str()))};
    label->ProcessEvent(setText,&params);
}

inline void LoginMessage(SDK::UIntro_C* intro,const wchar_t* title,const std::string& message) {
    const int length = MultiByteToWideChar(CP_UTF8,0,message.data(),static_cast<int>(message.size()),nullptr,0);
    std::wstring detail(length,L'\0');
    if (length) MultiByteToWideChar(CP_UTF8,0,message.data(),static_cast<int>(message.size()),detail.data(),length);
    auto* popup = intro->Class->GetFunction("Intro_C","OpenLoginFailScreen");
    if (!popup) return;
    SDK::Params::Intro_C_OpenLoginFailScreen params{
        SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(title)),
        SDK::UKismetTextLibrary::Conv_StringToText(SDK::FString(detail.c_str())),
        SDK::ESlateVisibility::Visible,SDK::ESlateVisibility::Collapsed};
    intro->ProcessEvent(popup,&params);
}

struct LoginResult {
    PsoNet::HttpReply reply;
    std::string expectedSteamId;
    std::wstring verifiedToken;
};

inline LoginResult RequestLogin(std::string steamId,std::wstring persona) {
    auto token = PsoSteamLogin::Restore(steamId);
    if (token.empty()) return {PsoGuestLogin::Request(),{},{}};

    const int length = WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,persona.data(),
        static_cast<int>(persona.size()),nullptr,0,nullptr,nullptr);
    std::string name(length,'\0');
    if (length) WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,persona.data(),
        static_cast<int>(persona.size()),name.data(),length,nullptr,nullptr);
    const auto body = "{\"steamid\":" + PsoNet::JsonQuote(steamId) +
        ",\"steamname\":" + PsoNet::JsonQuote(name) + "}";
    auto reply = PsoNet::PostJson(L"/PSO-Login1-6",body, L"X-PSO-Account-Session: " + token + L"\r\n" + PsoGuestLogin::DeviceHeaders());
    std::unordered_map<std::string,std::string> fields;
    if (reply.status == 403 && PsoNet::LoginJsonReader(reply.body).Read(fields) &&
        fields["error"] == "verified_steam_session_required") return {PsoGuestLogin::Request(),{},{}};
    return {std::move(reply),std::move(steamId),std::move(token)};
}

inline void GameLogin(SDK::UWorld* world,SDK::UPSO_GameInstance_C* gi) {
    static std::future<LoginResult> pending;
    static LoginResult result;
    auto& login = result.reply;
    static ULONGLONG retryAt = 0;
    static PsoLocalMenuPolicy::World oldWorld;
    static bool banned = false;
    if (banned && oldWorld == Key(world)) return;
    if (!(oldWorld == Key(world))) {
        oldWorld = Key(world);
        banned = false;
    }
    auto* menu = MainMenu(world);
    auto* intro = menu ? menu->Intro : nullptr;
    if (!intro || !menu->StartMenu || !menu->StartMenu->MM_Character) return;
    if (login.status != 200 && !pending.valid() && GetTickCount64() >= retryAt) {
        pending = std::async(std::launch::async,RequestLogin,PsoSteamLogin::LocalSteamId(),SteamDisplayName());
        return;
    }
    if (pending.valid()) {
        if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        result = pending.get();
    }
    if (login.body.empty() && !login.status && GetTickCount64() < retryAt) return;

    std::unordered_map<std::string,std::string> fields;
    const bool response = login.status == 200 && PsoNet::LoginJsonReader(login.body).Read(fields);
    if (response && !fields["BanReason"].empty()) {
        LoginMessage(intro,L"Your account has been banned from Pro Soccer Online",fields["BanReason"]);
        login = {};
        banned = true;
        return;
    }
    const auto& id = fields["SK"];
    const auto& token = fields["session"];
    const bool verified = !result.expectedSteamId.empty() && id == result.expectedSteamId &&
        id == PsoSteamLogin::LocalSteamId() && !fields["GSI_SK"].empty() &&
        PsoSteamLogin::Activate(result.verifiedToken,id);
    const bool guest = PsoGuestLogin::IsGuest(id) && fields["GSI_SK"] == "local-user-" + id &&
        token.size() >= 150 && token.size() < 171 && token.starts_with(id + ".") &&
        token.find_first_not_of("0123456789abcdef.") == std::string::npos;
    if (!response || (!verified && !guest) || fields["CurrentVersion"] != gi->CurrentVersion.ToString()) {
        LoginMessage(intro,L"Could not connect to Pro Soccer Online","Retrying automatically...");
        login = {};
        retryAt = GetTickCount64() + 5000;
        return;
    }

    const auto wideToken = verified ? result.verifiedToken : std::wstring(token.begin(),token.end());
    if (!SetEnvironmentVariableW(L"PSO_STEAM_ACCOUNT_SESSION",wideToken.c_str())) return;
    const auto& userId = fields["GSI_SK"];
    SetLoginString(gi,L"SteamID",std::wstring(id.begin(),id.end()));
    SetLoginString(gi,L"UserId",std::wstring(userId.begin(),userId.end()));
    auto name = verified ? SteamDisplayName() : PlayerDisplayName(id);
    if (verified && name.empty()) {
        const auto& fallback = fields["SteamName"];
        const int length = MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,fallback.data(),static_cast<int>(fallback.size()),nullptr,0);
        if (length > 0) {
            name.resize(length);
            MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,fallback.data(),static_cast<int>(fallback.size()),name.data(),length);
        }
    }
    SetLoginString(gi,L"PlayerName",name);
    if (gi->SteamID.ToString() != id || gi->UserId.ToString() != fields["GSI_SK"]) return;

    if (view.intro != intro || view.index != intro->Index || !(view.world == Key(world))) {
        auto* exit = intro->Class->GetFunction("Intro_C","ExitIntro");
        if (!exit || (exit->FunctionFlags & 0x40u)) return;
        view = {intro,intro->Index,Key(world),GetTickCount64(),true};
        intro->MainMenu = menu;
        intro->PSO_GameInstance = gi;
        intro->ProcessEvent(exit,nullptr);
    }
    if (!OpenHome(world,menu,gi)) return;
    view = {};
    ObserveIdentity(gi);
    session.AcceptedLogin();
    login = {};
    Status(verified ? "STEAM_LOGIN_CONFIRMED" : "GUEST_LOGIN_CONFIRMED");
}

inline void Tick(){
    InstallAccountRequestThunk();
    static bool accountHookReady = false;
    if (!accountHookReady) accountHookReady = Install(SDK::UVaRestRequestJSON::GetDefaultObj());
    if(!gameThread)gameThread=GetCurrentThreadId();
    if(GetCurrentThreadId()!=gameThread)return;
    auto* world=SDK::UWorld::GetWorld();auto* gi=Instance(world);if(!gi)return;
    ObserveIdentity(gi);
    if(Menu(world)){
        auto* type=SDK::UIntro_C::StaticClass();auto* construct=type?type->GetFunction("Intro_C","Construct"):nullptr;
        auto* tick=type?type->GetFunction("Intro_C","Tick"):nullptr;auto* login=gi->Class->GetFunction("PSO_GameInstance_C","Login");
        if(construct&&tick&&login){constructName=construct->Name;tickName=tick->Name;loginName=login->Name;namesReady=true;
            hookReady=Install(SDK::UIntro_C::GetDefaultObj())&&Install(gi);
        }
        PsoRelay::Diagnostic("LocalMenuHook",hookReady?"READY":"NOT_READY_NATIVE_FLOW");
        if (!SameSession(gi) && hookReady && accountHookReady && !gi->CurrentVersion.ToString().empty()) GameLogin(world,gi);
        if (SameSession(gi)) RefreshPlayerDisplayName(world,gi);
        ObserveHome(world);FastTick();
    }else{
        view={};
        const auto level=SDK::UGameplayStatics::GetCurrentLevelName(world,true).ToString();
        auto* pc=SDK::UGameplayStatics::GetPlayerController(world,0);auto* base=pc?pc->PlayerState:nullptr;
        if(PsoNet::IsMatchMap(level)&&world->NetDriver&&world->NetDriver->ServerConnection&&base&&base->IsA(SDK::AMP_PlayerState_C::StaticClass())){
            auto* player=static_cast<SDK::AMP_PlayerState_C*>(base);
            if(player->PlayerInitialized&&player->SteamID.ToString()==gi->SteamID.ToString()&&SameSession(gi)){
                session.JoinedMatch();Status("MATCH_CONFIRMED_RETURN_ARMED");
            }
        }
    }
}
}

