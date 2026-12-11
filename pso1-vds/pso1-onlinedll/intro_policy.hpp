#pragma once
#include <cstdint>
namespace PsoIntro {
    inline bool Eligible(bool runtimeObject, bool sameGameInstance, bool menuBacklink, bool owningPlayer) {
        return runtimeObject && sameGameInstance && menuBacklink && owningPlayer;
    }
    enum class Action { Wait, DispatchLogin, Exhausted };
    inline Action Decide(int attempts, std::uint64_t previous, std::uint64_t now) {
        if (attempts >= 2) return Action::Exhausted;
        if (attempts && (now < previous || now - previous < 15000)) return Action::Wait;
        return Action::DispatchLogin;
    }
}
