#pragma once
#include <string>
#include <cctype>
namespace PsoDeveloperChat {
inline std::string Plain(const std::string& input) {
    bool tag=false;std::string out;
    for(char c:input){
        if(c=='<'){tag=true;continue;}
        if(c=='>'){tag=false;continue;}
        if(!tag)out+=c;
    }
    return out;
}
inline std::string Compact(const std::string& input) {
    std::string out;
    for(unsigned char c:Plain(input))if(!std::isspace(c))out+=static_cast<char>(c);
    return out;
}
inline bool IsDeveloperMessage(const std::string& message,const std::string& name) {
    const auto n=Compact(name),m=Compact(message);
    if(n.empty())return false;
    const std::string a=n+"(Developer)", b="[Developer]"+n;
    return m.compare(0,a.size(),a)==0 || m.compare(0,b.size(),b)==0;
}
inline bool IsDeveloperName(const std::string& text,const std::string& name) {
    const auto n=Compact(name),t=Compact(text);
    return !n.empty() && (t==n || t=="[Developer]"+n || t==n+"(Developer)");
}
}
