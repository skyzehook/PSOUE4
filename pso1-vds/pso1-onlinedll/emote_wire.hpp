#pragma once

namespace PsoEmoteWire {
inline constexpr int Base = 130000;
inline constexpr int Tokens = 1024;
inline constexpr int OrangeBase = Base + Tokens * 4;
inline constexpr int ScenarioBase = OrangeBase + Tokens;
inline constexpr int BreakneckBase = ScenarioBase + Tokens;

inline constexpr int Encode(int token, int kind) {
    if (kind == 6) return BreakneckBase + token;
    if (kind == 5) return ScenarioBase + token;
    return kind == 4 ? OrangeBase + token : Base + token * 4 + kind;
}

inline constexpr int Kind(int value) {
    if (value >= BreakneckBase && value < BreakneckBase + Tokens) return 6;
    if (value >= ScenarioBase && value < BreakneckBase) return 5;
    if (value >= OrangeBase && value < ScenarioBase) return 4;
    if (value <= Base || value >= OrangeBase) return 0;
    return (value - Base) % 4;
}

inline constexpr unsigned Lifetime(int kind) {
    return kind == 1 ? 5500u : kind == 2 ? 5100u : kind == 3 ? 18300u : kind == 4 ? 6600u : 0u;
}
}
