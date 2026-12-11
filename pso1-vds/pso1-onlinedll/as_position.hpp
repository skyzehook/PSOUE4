#pragma once
#include <cstdint>
namespace PsoAS {

    inline int Next(int current, int nativeMaximum) {
        if (nativeMaximum < 1 || nativeMaximum > 32 || current < 0 ||
            current > nativeMaximum || current >= 32) return -1;
        return current + 1;
    }
    enum class DelayPhase { WaitingRoom, WaitingRemote, Settling, Due, Done };
    class DelayGate {
        int world = -1, peer = -1, size = -1;
        std::uintptr_t pointer = 0;
        std::uint64_t since = 0;
        bool armed = false, done = false;
    public:
        DelayPhase Update(std::uint64_t now, int worldIndex, std::uintptr_t worldPointer,
            int readyPeer, int teamSize, bool roomWasPublished) {
            if (world != worldIndex || pointer != worldPointer) {
                world = worldIndex; pointer = worldPointer;
                armed = done = false; peer = size = -1;
            }
            if (done) return DelayPhase::Done;
            if (!roomWasPublished) { armed = false; return DelayPhase::WaitingRoom; }
            if (readyPeer < 0) { armed = false; return DelayPhase::WaitingRemote; }
            if (!armed || peer != readyPeer || size != teamSize || now < since) {
                peer = readyPeer; size = teamSize; since = now; armed = true;
            }
            if (now - since < 5000) return DelayPhase::Settling;
            done = true;
            return DelayPhase::Due;
        }
    };
}
