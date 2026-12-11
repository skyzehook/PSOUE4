#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <initializer_list>

namespace PsoStaminaPolicy {
inline constexpr std::size_t ScriptSize = 52644;
inline constexpr std::size_t Entry = 48179;
inline constexpr std::size_t Drain = 48372;
inline constexpr std::size_t Regen = 48568;
inline constexpr float OldDrain = 0.088f;
inline constexpr float OldRegen = 0.055f;
inline constexpr float NewDrain = OldDrain * 0.95f;
inline constexpr float NewRegen = OldRegen * 1.05f;

inline std::uint64_t Pointer(const unsigned char* script, std::size_t offset) {
    std::uint64_t value = 0;
    std::memcpy(&value, script + offset, sizeof(value));
    return value;
}
inline float Number(const unsigned char* script, std::size_t offset) {
    float value = 0;
    std::memcpy(&value, script + offset, sizeof(value));
    return value;
}
inline bool EntryMatches(const unsigned char* s, std::size_t size) {
    if (!s || size != 18 || s[0] != 0x46 || s[9] != 0x1d || s[14] != 0x16 ||
        s[15] != 0x04 || s[16] != 0x0b || s[17] != 0x53) return false;
    std::uint32_t entry = 0;
    std::memcpy(&entry, s + 10, sizeof(entry));
    return entry == Entry;
}

struct Bindings {
    std::uint64_t stamina;
    std::uint64_t deltaSeconds;
    std::uint64_t multiply;
    std::uint64_t subtract;
    std::uint64_t add;
    std::uint64_t clamp;
};

inline bool Same(const unsigned char* s, std::size_t a, std::size_t b) {
    return Pointer(s, a) != 0 && Pointer(s, a) == Pointer(s, b);
}

inline int State(const unsigned char* s, std::size_t size, const Bindings& b) {
    if (!s || size != ScriptSize || s[size-1] != 0x53 || !b.stamina ||
        !b.deltaSeconds || !b.multiply || !b.subtract || !b.add || !b.clamp) return 0;

    static constexpr std::size_t addresses[] = { 48185,48196,48205,48214,48226,48235,48244,48256,48265,48274,48283,48298,48307,48316,48325,48336,48345,48354,48363,48378,48387,48396,48405,48414,48424,48433,48442,48451,48471,48480,48489,48503,48512,48521,48532,48541,48550,48559,48574,48583,48592,48601,48610,48620,48629,48638,48647,48667,48676,48685 };
    std::uint32_t hash = 2166136261u;
    for (std::size_t i = Entry; i < 48694; ++i) {
        bool skip = (i >= Drain && i < Drain + 4) || (i >= Regen && i < Regen + 4);
        for (auto a : addresses) if (i >= a && i < a + 8) { skip = true; break; }
        if (!skip) hash = (hash ^ s[i]) * 16777619u;
    }
    if (hash != 3815751230u) return 0;
    if (Pointer(s,48325) != b.deltaSeconds || Pointer(s,48521) != b.deltaSeconds ||
        Pointer(s,48354) != b.multiply || Pointer(s,48550) != b.multiply ||
        Pointer(s,48396) != b.subtract || Pointer(s,48592) != b.add ||
        Pointer(s,48442) != b.clamp || Pointer(s,48638) != b.clamp) return 0;
    for (auto offset : {48405u,48471u,48480u,48601u,48667u,48676u})
        if (Pointer(s,offset) != b.stamina) return 0;

    static constexpr std::size_t chains[][3] = {
        {48307,48316,48363}, {48336,48345,48414}, {48378,48387,48451},
        {48424,48433,48489}, {48503,48512,48559}, {48532,48541,48610},
        {48574,48583,48647}, {48620,48629,48685}
    };
    for (const auto& c : chains) if (!Same(s,c[0],c[1]) || !Same(s,c[0],c[2])) return 0;
    const float drain = Number(s, Drain), regen = Number(s, Regen);
    if (drain == OldDrain && regen == OldRegen) return 1;
    if (drain == NewDrain && regen == NewRegen) return 2;
    return 0;
}

inline bool Apply(unsigned char* s, std::size_t size, const Bindings& b) {
    const int state = State(s, size, b);
    if (!state) return false;
    if (state == 2) return true;
    std::memcpy(s + Drain, &NewDrain, sizeof(NewDrain));
    std::memcpy(s + Regen, &NewRegen, sizeof(NewRegen));
    return State(s, size, b) == 2;
}
}
