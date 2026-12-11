#pragma once

namespace PsoMaskAppearance {
inline constexpr int None = 0;
inline constexpr int Clown = 1;
inline constexpr int Phantom = 2;
inline constexpr int DogHat = 3;

inline constexpr int Base = 4096;
inline constexpr int Stride = 1024;
static_assert(Base > Stride && Base + DogHat * Stride < 32767);

inline constexpr bool ValidHair(int hair) {
    return (hair >= 0 && hair <= 6) || (hair >= 1000 && hair <= 1009 && hair != 1005);
}

inline constexpr int ChainBase = Base + DogHat * Stride;
inline constexpr int ChainMaskCount = DogHat + 1;
inline constexpr int MaxChain = 2;
static_assert(ChainBase + MaxChain * ChainMaskCount * Stride < 32767);

inline constexpr int SantaHat = 1;
inline constexpr int UrbanGlasses = 2;
inline constexpr int HeadMask = SantaHat | UrbanGlasses;
inline constexpr int HeadBase = 16384;
inline constexpr int HairCount = 16;
inline constexpr int WardrobeCount = (MaxChain + 1) * ChainMaskCount;
inline constexpr int HeadEnd = HeadBase + HeadMask * WardrobeCount * HairCount;
static_assert(HeadBase >= ChainBase + MaxChain * ChainMaskCount * Stride && HeadEnd < 32767);

inline constexpr int Head(int style) {
    return style >= HeadBase && style < HeadEnd
        ? (style - HeadBase) / (WardrobeCount * HairCount) + 1 : None;
}

inline constexpr int Chain(int style) {
    if (Head(style)) return ((style - HeadBase) / HairCount / ChainMaskCount) % (MaxChain + 1);
    if (style < ChainBase || style >= ChainBase + MaxChain * ChainMaskCount * Stride) return None;
    const int value = style - ChainBase;
    return ValidHair(value % Stride) ? value / (ChainMaskCount * Stride) + 1 : None;
}

inline constexpr int Mask(int style) {
    if (Head(style)) return ((style - HeadBase) / HairCount) % ChainMaskCount;
    if (Chain(style)) return ((style - ChainBase) / Stride) % ChainMaskCount;
    if (style < Base || style >= Base + DogHat * Stride) return None;
    const int value = style - Base;
    return ValidHair(value % Stride) ? value / Stride + 1 : None;
}

inline constexpr int Hair(int style) {
    if (Head(style)) {
        const int index = (style - HeadBase) % HairCount;
        return index <= 6 ? index : 1000 + (index - 7) + (index >= 12 ? 1 : 0);
    }
    return Mask(style) || Chain(style) ? (style - Base) % Stride : style;
}

inline constexpr int Encode(int hair, int mask, int chain = None, int head = None) {
    if (head >= SantaHat && head <= HeadMask && mask >= None && mask <= DogHat &&
        chain >= None && chain <= MaxChain && ValidHair(hair)) {
        const int index = hair <= 6 ? hair : 7 + (hair - 1000) - (hair > 1005 ? 1 : 0);
        return HeadBase + ((((head - 1) * (MaxChain + 1) + chain) * ChainMaskCount + mask) * HairCount) + index;
    }
    if (chain >= 1 && chain <= MaxChain && mask >= None && mask <= DogHat && ValidHair(hair))
        return ChainBase + ((chain - 1) * ChainMaskCount + mask) * Stride + hair;
    return mask >= Clown && mask <= DogHat && ValidHair(hair)
        ? Base + (mask - 1) * Stride + hair : hair;
}
static_assert([] {
    for (int code = HeadBase; code < HeadEnd; ++code)
        if (!ValidHair(Hair(code)) || Encode(Hair(code), Mask(code), Chain(code), Head(code)) != code) return false;
    return true;
}());
}
