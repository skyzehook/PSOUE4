#pragma once
#include <string>
#include <cctype>
#include <initializer_list>

namespace PsoDeveloper {
inline constexpr const char* SteamId = "76561198988057990";
inline bool IsDeveloper(const std::string& id) { return id == SteamId; }
inline std::string DisplayId(const std::string& id) {
    return IsDeveloper(id) ? "Developer" : "local-user-" + id;
}
inline std::string Label(std::string name) {

    std::string plain;
    bool tag = false;
    for (char c : name) {
        if (c == '<') { tag = true; continue; }
        if (c == '>') { tag = false; continue; }
        if (!tag && static_cast<unsigned char>(c) >= 32) plain += c;
    }
    const std::string old = std::string("local-user-") + SteamId;
    for (const std::string& marker : {old,std::string("[Developer]"),std::string("(Developer)")}) {
        std::size_t pos;
        while ((pos = plain.find(marker)) != std::string::npos) plain.erase(pos,marker.size());
    }
    auto trim = [&] {
        while (!plain.empty() && (std::isspace(static_cast<unsigned char>(plain.back())) || plain.back()=='(' || plain.back()==')')) plain.pop_back();
        while (!plain.empty() && (std::isspace(static_cast<unsigned char>(plain.front())) || plain.front()=='(' || plain.front()==')')) plain.erase(0,1);
    };
    trim();

    if (plain.size() >= 9 && plain.compare(plain.size()-9,9,"Developer")==0) {
        plain.erase(plain.size()-9);trim();
    }
    if (plain.empty()) plain = "Player";
    return "[Developer] " + plain;
}
}
