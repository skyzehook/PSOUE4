#pragma once
#include <string>
#include <cctype>
namespace PsoCommunityPolicy {
inline constexpr const wchar_t* OfficialUrl=L"https://discord.gg/4WGr9RkkyP";
inline constexpr const wchar_t* LeagueUrl=L"https://discord.gg/zVGbnRRHrH";
inline constexpr const wchar_t* OfficialLabel=L"Official Discord";
inline constexpr const wchar_t* LeagueLabel=L"PSO Official League";
struct Anchors { float minX,minY,maxX,maxY; };
inline Anchors AlignVertical(const Anchors& left,Anchors right) {
    right.minY=left.minY;right.maxY=left.maxY;return right;
}
inline bool ClickEvent(const std::string& name) {
    return name.rfind("BndEvt__",0)==0 && name.find("Discord")!=std::string::npos &&
        name.find("_Back_")==std::string::npos &&
        (name.find("OnButtonPressedEvent")!=std::string::npos ||
         name.find("OnButtonClickedEvent")!=std::string::npos);
}
inline bool Disclaimer(std::string value) {
    for(char& c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value.find("disclaimer:")!=std::string::npos ||
        value.find("these leagues are fully community run")!=std::string::npos ||
        value.find("there is no official connection/affiliation")!=std::string::npos;
}
}
