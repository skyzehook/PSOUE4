#pragma once
#include <string>
#include <unordered_map>
#include <cstdint>
#include <cmath>
namespace PsoRewardPolicy {
using Fields=std::unordered_map<std::string,std::string>;
inline constexpr const char* Owner="76561198988057990";
inline constexpr int HairStyle=1000;
inline constexpr std::size_t PageSize=16, MaxRecords=512;
struct Record {
    bool hair=false;
    bool dogHat=false;
    bool santaHat=false, urbanGlasses=false;
    std::string title, titleMode="fixed", titleColor="#40FF40", joinMode="fixed", joinColor="#40FF40";
};
inline bool SteamId(const std::string& id) {
    if(id.size()!=17 || id.rfind("7656119",0)!=0)return false;
    for(char c:id)if(c<'0'||c>'9')return false;
    return true;
}
inline bool Hex(const std::string& x) {
    if(x.size()!=7||x[0]!='#')return false;
    for(std::size_t i=1;i<x.size();++i)if(!((x[i]>='0'&&x[i]<='9')||(x[i]>='a'&&x[i]<='f')||(x[i]>='A'&&x[i]<='F')))return false;
    return true;
}
inline bool Mode(const std::string& x){return x=="fixed"||x=="rgb";}
inline bool Title(const std::string& s) {
    if(s.size()>128)return false;
    std::size_t count=0;
    for(std::size_t i=0;i<s.size();) {
        auto a=static_cast<unsigned char>(s[i++]);std::uint32_t cp=a;int n=0;
        if(a>=0xC2&&a<=0xDF){cp=a&31;n=1;}
        else if(a>=0xE0&&a<=0xEF){cp=a&15;n=2;}
        else if(a>=0xF0&&a<=0xF4){cp=a&7;n=3;}
        else if(a>=0x80)return false;
        for(int j=0;j<n;++j){if(i==s.size())return false;auto b=static_cast<unsigned char>(s[i++]);if((b&0xC0)!=0x80)return false;cp=(cp<<6)|(b&63);}
        if((n==1&&cp<128)||(n==2&&cp<0x800)||(n==3&&cp<0x10000)||cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF))return false;

        if(cp<32||(cp>=127&&cp<=159)||cp=='<'||cp=='>'||cp==0x2028||cp==0x2029||
           (cp>=0x202A&&cp<=0x202E)||(cp>=0x2066&&cp<=0x2069)||cp==0x200E||cp==0x200F||cp==0x61C)return false;
        if(++count>48)return false;
    }
    return true;
}
inline Record Default(const std::string& id) {
    Record r;if(id==Owner){r.hair=true;r.title="Developer";r.titleMode=r.joinMode="rgb";}return r;
}
inline std::string Field(const Fields& f,const char* k){auto it=f.find(k);return it==f.end()?std::string{}:it->second;}
inline bool Decode(const std::string& id,const Fields& f,Record& r) {
    if(!SteamId(id)||Field(f,"steamid")!=id)return false;
    const auto hair=Field(f,"hair");
    for (const auto* key : {"santaHat", "urbanGlasses"}) {
        const auto flag = f.find(key);
        if (flag != f.end() && flag->second != "0" && flag->second != "1") return false;
    }
    const auto dogHat=f.find("dogHat");
    if(dogHat!=f.end()&&dogHat->second!="0"&&dogHat->second!="1")return false;
    Record next;next.hair=hair=="1";next.title=Field(f,"title");next.titleMode=Field(f,"titleMode");next.titleColor=Field(f,"titleColor");
    next.joinMode=Field(f,"joinMode");next.joinColor=Field(f,"joinColor");
    if((hair!="0"&&hair!="1")||!Title(next.title)||!Mode(next.titleMode)||!Mode(next.joinMode)||!Hex(next.titleColor)||!Hex(next.joinColor))return false;
    next.dogHat=dogHat!=f.end()&&dogHat->second=="1";
    next.santaHat=Field(f,"santaHat")=="1";
    next.urbanGlasses=Field(f,"urbanGlasses")=="1";
    r=next;return true;
}
struct Color {float r,g,b;};
inline float Linear(float x){return x<=0.04045f?x/12.92f:std::pow((x+0.055f)/1.055f,2.4f);}
inline Color Fixed(const std::string& hex) {
    if(!Hex(hex))return {1,1,1};
    auto nib=[](char c){return c<='9'?c-'0':(c>='a'?c-'a'+10:c-'A'+10);};
    return {Linear((nib(hex[1])*16+nib(hex[2]))/255.f),Linear((nib(hex[3])*16+nib(hex[4]))/255.f),Linear((nib(hex[5])*16+nib(hex[6]))/255.f)};
}
inline std::string DisplayId(const std::string& id,const Record& r){return r.title.empty()?"local-user-"+id:r.title;}
}
