#pragma once
#include "lobby_registry.hpp"
#include "relay_native.hpp"
#include <filesystem>
#include <fstream>
#include <ctime>
#include <charconv>
#ifndef _WIN32
#include <arpa/inet.h>
#endif
namespace PsoSecurity {
using Fields=std::unordered_map<std::string,std::string>;
inline std::string Json(const Fields& f){std::string s="{";for(const auto& [k,v]:f){if(s.size()>1)s+=',';s+=PsoLobby::JsonQuote(k)+":"+PsoLobby::JsonQuote(v);}return s+"}";}
inline bool Hex64(const std::string& s){return s.size()==64&&s.find_first_not_of("0123456789abcdef")==std::string::npos;}
inline bool Ip(const std::string& s){if(s.empty()||s.size()>45)return false;
#ifdef _WIN32
 IN6_ADDR a6{};IN_ADDR a4{};return InetPtonA(AF_INET,s.c_str(),&a4)==1||InetPtonA(AF_INET6,s.c_str(),&a6)==1;
#else
 in6_addr a6{};in_addr a4{};return inet_pton(AF_INET,s.c_str(),&a4)==1||inet_pton(AF_INET6,s.c_str(),&a6)==1;
#endif
}
class Store {
 std::filesystem::path root;PsoRelay::Key master;
 static long long Now(){return static_cast<long long>(std::time(nullptr));}
 static Fields Read(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);if(!f)return {};std::string s(131073,'\0');f.read(s.data(),s.size());s.resize(static_cast<size_t>(f.gcount()));Fields out;if(s.size()>131072||!PsoLobby::LoginJsonReader(s).Read(out))return {};return out;}
 void Write(const std::filesystem::path& p,const Fields& fields,bool durable=true){auto temp=p;temp+=".backend-tmp";{std::ofstream f(temp,std::ios::trunc|std::ios::binary);f<<Json(fields);if(!f)throw std::runtime_error("security write failed");}
#ifdef _WIN32
 const DWORD flags=MOVEFILE_REPLACE_EXISTING|(durable?MOVEFILE_WRITE_THROUGH:0);
 if(!MoveFileExW(temp.c_str(),p.c_str(),flags))throw std::runtime_error("security atomic replace failed");
#else
 std::filesystem::rename(temp,p);
#endif
 }
 bool Active(const std::string& name){auto f=Read(root/"bans"/(name+".json"));if(f.empty())return false;try{return f["expires"]=="0"||std::stoll(f["expires"])>Now();}catch(...){return false;}}
public:
 static constexpr const char* Owner="76561198988057990";
 explicit Store(std::filesystem::path dir="C:/PSO-Security"):root(std::move(dir)){
  for(const auto* d:{"proof","profiles","bans","rooms","anticheat","ranked-bans","ranked-departures"})std::filesystem::create_directories(root/d);
  auto path=root/"master.hex";std::ifstream f(path);std::string hex;
  if(f){f>>hex;if(!Hex64(hex))throw std::runtime_error("Invalid security master");master=PsoRelay::Unhex(hex);}
  else{PsoRelay::Random(master.data(),master.size());std::ofstream o(path);o<<PsoRelay::Hex(master);if(!o)throw std::runtime_error("Cannot save security master");}
 }
 std::string Digest(const std::string& s)const{return PsoRelay::Hex(PsoRelay::Hmac(master.data(),master.size(),PsoRelay::Bytes(s.begin(),s.end())));}
 Fields RankedBan(const std::string& id) const {
  if(!PsoLobby::ValidClaimedSteamId(id))return {};
  auto record=Read(root/"ranked-bans"/(id+".json"));
  if(record.empty()||record["steamid"]!=id||record["reason"].empty()||record["reason"].size()>160)return {};
  const auto& expires=record["expires"];
  long long until=0;
  const auto parsed=std::from_chars(expires.data(),expires.data()+expires.size(),until);
  if(parsed.ec!=std::errc{}||parsed.ptr!=expires.data()+expires.size()||until<=Now())return {};
  return {{"state","banned"},{"reason",record["reason"]},{"expires",expires}};
 }
 bool RankedDeparture(const std::string& room,const std::string& id,const std::string& name,long long leftAt) {
  if(!room.starts_with("radmin-")||!PsoLobby::ValidKey(room.substr(7))||
     !PsoLobby::ValidClaimedSteamId(id)||name.size()>128||leftAt<=0||leftAt>Now()+30)return false;
  const auto path=root/"ranked-departures"/(room+"-"+id+".json");
  try {
   Write(path,{{"room",room},{"steamid",id},{"name",name},{"leftat",std::to_string(leftAt)}});
   return true;
  } catch(const std::exception&) {
   return false;
  }
 }
 bool Banned(const std::string& id){auto p=Read(root/"profiles"/(id+".json"));
  return Active("s-"+id)||(!p["ip"].empty()&&Active("i-"+Digest(p["ip"])))||(!p["device"].empty()&&Active("d-"+Digest(p["device"])))||
    (Hex64(p["hardware"])&&Active("d-"+Digest("hardware:"+p["hardware"])));}
 std::string Reason(const std::string& id){
  if(!PsoLobby::ValidClaimedSteamId(id))return {};
  auto p=Read(root/"profiles"/(id+".json"));
  std::vector<std::string> keys={"s-"+id};
  if(!p["ip"].empty())keys.push_back("i-"+Digest(p["ip"]));
  if(!p["device"].empty())keys.push_back("d-"+Digest(p["device"]));
  if(Hex64(p["hardware"]))keys.push_back("d-"+Digest("hardware:"+p["hardware"]));
  for(const auto& key:keys)if(Active(key)){
   auto record=Read(root/"bans"/(key+".json"));
   return record["reason"].empty()?"Access banned by server moderation":record["reason"].substr(0,512);
  }
  return {};
 }
 static std::string LoginBanBody(const std::string& id,const std::string& reason){
  return Json({{"CurrentVersion","Beta1.6.4"},{"SK",id},{"GSI_SK","local-user-"+id},
    {"BanReason",reason},{"MuteReason",""},{"CustomName",""},{"SteamName",""}});
 }
 bool Observe(const std::string& id,const std::string& ip,const std::string& device={},const std::string& hardware={}){
  if(!PsoLobby::ValidClaimedSteamId(id)||!Ip(ip))return false;
  auto profile=Read(root/"profiles"/(id+".json"));
  profile["steamid"]=id;
  profile["ip"]=ip;
  profile["seen"]=std::to_string(Now());
  const bool previouslyBanned=Banned(id);
  if(!previouslyBanned) {
   if(Hex64(hardware))profile["hardware"]=hardware;
   if(Hex64(device))profile["device"]=device;
  }
  Write(root/"profiles"/(id+".json"),profile);
  return !Banned(id);
 }
 void AntiCheatAlert(const std::string& id, const std::string& kind, const std::string& value) {
  const auto path = root/"anticheat"/(id+"-"+kind+".json");
  const auto previous = Read(path);
  const auto now = Now();
  if (auto it=previous.find("seen"); it!=previous.end()) {
   try { if (now - std::stoll(it->second) < 55) return; } catch (...) {}
  }
  Write(path,{{"steamid",id},{"kind",kind},{"value",value},{"seen",std::to_string(now)}});
 }
 void Snapshot(const std::string& room,const std::string& snapshot,const std::string& password){
  auto path=root/"rooms"/(room+".json");if(snapshot.empty()){std::error_code ec;std::filesystem::remove(path,ec);return;}
  Fields f;if(!PsoLobby::LoginJsonReader(snapshot).Read(f))return;
  f["expires"]=std::to_string(Now()+45);
  std::array<unsigned char,12> nonce{};PsoRelay::Random(nonce.data(),nonce.size());PsoRelay::Cipher cipher(master);PsoRelay::Bytes out;
  if(!cipher.Crypt(true,PsoRelay::Bytes(room.begin(),room.end()),nonce,PsoRelay::Bytes(password.begin(),password.end()),out))throw std::runtime_error("Password encryption failed");
  auto hex=[](const auto& bytes){static const char* h="0123456789abcdef";std::string s;for(auto c:bytes){s+=h[c>>4];s+=h[c&15];}return s;};
  f["nonce"]=hex(nonce);f["cipher"]=hex(out);Write(path,f,false);
 }
 std::string BannedInRoster(const std::string& snapshot){Fields f;if(!PsoLobby::LoginJsonReader(snapshot).Read(f))return {};std::string roster=f["roster"];size_t pos=0;
  while(pos<roster.size()){auto end=roster.find(',',pos);auto id=roster.substr(pos,end==std::string::npos?end:end-pos);if(PsoLobby::ValidClaimedSteamId(id)&&Banned(id))return id;if(end==std::string::npos)break;pos=end+1;}return {};
 }
};
}
