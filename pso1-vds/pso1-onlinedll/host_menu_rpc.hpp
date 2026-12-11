#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <cstddef>

namespace PsoHostMenu {
    using ScriptName = std::array<std::uint32_t, 3>;

    inline int State(const unsigned char* s, std::size_t size,
        const ScriptName& oldName, const ScriptName& newName) {
        if (!s || size != 1060 || s[1059] != 0x53 || oldName == newName ||
            !oldName[0] || !newName[0] || s[439] != 0x19 || s[440] != 0x01 ||
            s[461] != 0x1b || s[474] != 0x16 || s[475] != 0x06 ||
            s[480] != 0x19 || s[502] != 0x1b || s[515] != 0x16) return 0;
        std::uint32_t skip = 0, jump = 0;
        std::memcpy(&skip, s + 449, 4);
        std::memcpy(&jump, s + 476, 4);
        if (skip != 14 || jump != 1057) return 0;
        if (std::memcmp(s + 462, oldName.data(), 12) == 0) return 1;
        if (std::memcmp(s + 462, newName.data(), 12) == 0) return 2;
        return 0;
    }
    inline bool Apply(unsigned char* s, std::size_t size,
        const ScriptName& oldName, const ScriptName& newName) {
        const int state = State(s, size, oldName, newName);
        if (!state) return false;
        if (state == 1) std::memcpy(s + 462, newName.data(), 12);
        return State(s, size, oldName, newName) == 2;
    }
}
